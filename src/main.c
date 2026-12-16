// Command prowalk is an endless, calm walk through procedurally generated land; this file is the raylib window.
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#define Color RlColor // raylib and core both name a Color and an Image
#define Image RlImage
#include "raylib.h"
#include "rlgl.h"
#undef Color
#undef Image

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef __EMSCRIPTEN_PTHREADS__
#include <emscripten/webaudio.h>
#endif

#ifndef PROWALK_VERSION
#define PROWALK_VERSION "dev"
#endif

static App *app;
static SoundSynth *synth;
static Texture2D tex[TEX_COUNT];
static double acc, last_time;
static int ticks, draws_counted;
static double stat_since, tps, fps;
static bool done;

static void audio_cb(void *buf, unsigned int frames) { sound_Synth_ReadF32(synth, buf, (int)frames); }

static AudioStream stream;

static void stream_start(void) {
    InitAudioDevice();
    SetAudioStreamBufferSizeDefault(4096); // ~100 ms at 44.1 kHz, like the Go build's buffer
    stream = LoadAudioStream(sound_Rate, 32, 2);
    SetAudioStreamCallback(stream, audio_cb);
    PlayAudioStream(stream);
}

#ifdef __EMSCRIPTEN_PTHREADS__
// raylib's web audio runs the synth on the page's thread, where a slow frame is a dropout; a worklet has its own thread
enum { worklet_block = 128 };
static _Alignas(16) uint8_t worklet_stack[128 * 1024];

static bool worklet_process(int nin, const AudioSampleFrame *in, int nout, AudioSampleFrame *out, int np,
                            const AudioParamFrame *params, void *user) {
    (void)nin, (void)in, (void)np, (void)params, (void)user;
    if (nout < 1 || out[0].numberOfChannels < 2) {
        return true;
    }
    int n = out[0].samplesPerChannel;
    for (int at = 0; at < n; at += worklet_block) {
        float lr[2 * worklet_block];
        int m = n - at < worklet_block ? n - at : worklet_block;
        sound_Synth_ReadF32(synth, lr, m);
        for (int i = 0; i < m; i++) { // the worklet wants each channel in its own run
            out[0].data[at + i] = lr[2 * i];
            out[0].data[n + at + i] = lr[2 * i + 1];
        }
    }
    return true;
}

static EMSCRIPTEN_WEBAUDIO_T worklet_ctx, worklet_node;

// worklet_connect plays the synth through a fresh node; a node whose code threw is silent for good, so it is replaced
static void worklet_connect(void) {
    if (worklet_node) {
        emscripten_destroy_web_audio_node(worklet_node);
    }
    int channels[1] = {2};
    EmscriptenAudioWorkletNodeCreateOptions o = {
        .numberOfInputs = 0, .numberOfOutputs = 1, .outputChannelCounts = channels};
    worklet_node = emscripten_create_wasm_audio_worklet_node(worklet_ctx, "prowalk", &o, worklet_process, NULL);
    emscripten_audio_node_connect(worklet_node, worklet_ctx, 0, 0);
}

static void worklet_processor_ready(EMSCRIPTEN_WEBAUDIO_T ctx, bool ok, void *user) {
    (void)user;
    if (!ok) {
        stream_start();
        return;
    }
    worklet_ctx = ctx;
    worklet_connect();
}

static void worklet_thread_ready(EMSCRIPTEN_WEBAUDIO_T ctx, bool ok, void *user) {
    (void)user;
    if (!ok) {
        stream_start(); // an old browser still gets sound, from the page's thread
        return;
    }
    WebAudioWorkletProcessorCreateOptions o = {.name = "prowalk"};
    emscripten_create_wasm_audio_worklet_processor_async(ctx, &o, worklet_processor_ready, NULL);
}

static void worklet_start(void) {
    EmscriptenWebAudioCreateAttributes a = {.latencyHint = "playback", .sampleRate = sound_Rate};
    EMSCRIPTEN_WEBAUDIO_T ctx = emscripten_create_audio_context(&a);
    emscripten_start_wasm_audio_worklet_thread_async(ctx, worklet_stack, sizeof worklet_stack, worklet_thread_ready,
                                                     NULL);
}
#endif

static const int keymap[PK_COUNT] = {
    [PK_LEFT] = KEY_LEFT,
    [PK_RIGHT] = KEY_RIGHT,
    [PK_UP] = KEY_UP,
    [PK_DOWN] = KEY_DOWN,
    [PK_A] = KEY_A,
    [PK_D] = KEY_D,
    [PK_W] = KEY_W,
    [PK_S] = KEY_S,
    [PK_SHIFT_L] = KEY_LEFT_SHIFT,
    [PK_SHIFT_R] = KEY_RIGHT_SHIFT,
    [PK_SPACE] = KEY_SPACE,
    [PK_T] = KEY_T,
    [PK_N] = KEY_N,
    [PK_E] = KEY_E,
    [PK_M] = KEY_M,
    [PK_H] = KEY_H,
    [PK_F] = KEY_F,
    [PK_SLASH] = KEY_SLASH,
    [PK_COMMA] = KEY_COMMA,
    [PK_PERIOD] = KEY_PERIOD,
    [PK_L] = KEY_L,
    [PK_J] = KEY_J,
};

#ifdef __EMSCRIPTEN__
// clang-format off: these bodies are JavaScript, and the canvas tracks the page in device pixels so scaling stays crisp
// each state is logged once, so a walk gone silent leaves its cause in the console
EM_JS(int, audio_kick, (void), {
    let running = 0;
    for (const c of (window.__audioContexts || [])) {
        if (c.state === "running") running = 1;
        if (c.__logged !== c.state) console.warn("prowalk: sound stopped, audio is " + c.state);
        c.__logged = c.state;
        if (c.state === "suspended" || c.state === "interrupted") c.resume().catch(() => {});
    }
    return running;
})
EM_JS(void, audio_ok, (void), { for (const c of (window.__audioContexts || [])) c.__logged = undefined; })
EM_JS(double, since_tap, (void), { return window.__tapAt ? performance.now() - window.__tapAt : -1; })
EM_JS(double, tap_to_running, (void), { return window.__runAt ? window.__runAt - window.__tapAt : -1; })
EM_JS(double, output_latency, (void), {
    const c = (window.__audioContexts || [])[0];
    return c ? ((c.baseLatency || 0) + (c.outputLatency || 0)) * 1000 : 0;
})
EM_JS(int, page_w, (void), { return Math.round(window.innerWidth * (window.devicePixelRatio || 1)); })
EM_JS(int, page_h, (void), { return Math.round(window.innerHeight * (window.devicePixelRatio || 1)); })
EM_JS(int, fullscreen_supported, (void), { return (document.fullscreenEnabled || document.webkitFullscreenEnabled) ? 1 : 0; })
EM_JS(int, fullscreen_on, (void), { return (document.fullscreenElement || document.webkitFullscreenElement) ? 1 : 0; })
EM_JS(void, keep_awake, (int on), {
    if (!navigator.wakeLock || !!Module.wakeWant === !!on) return;
    Module.wakeWant = !!on;
    const ask = () => {
        if (Module.wakeWant && !Module.wake && document.visibilityState === "visible")
            navigator.wakeLock.request("screen").then((l) => {
                Module.wake = l;
                l.addEventListener("release", () => { Module.wake = null; });
                if (!Module.wakeWant) l.release();
            }).catch(() => {});
    };
    if (!Module.wakeSeen) {
        Module.wakeSeen = true;
        document.addEventListener("visibilitychange", ask); // the browser drops the lock when the tab hides
    }
    if (on) ask();
    else if (Module.wake) Module.wake.release();
})
// a kept query stays live, and parsing a new one every frame was a percent of the frame
EM_JS(int, coarse_pointer, (void), { return (Module.mqCoarse = Module.mqCoarse || matchMedia("(pointer: coarse)")).matches ? 1 : 0; })
EM_JS(int, reduced_motion, (void), {
    return (Module.mqCalm = Module.mqCalm || matchMedia("(prefers-reduced-motion: reduce)")).matches ? 1 : 0;
})
EM_JS(int, motion_kept, (void), {
    try { return localStorage.getItem("prowalk.motion") === "full" ? 1 : 0; } catch (e) { return 0; }
})
EM_JS(void, motion_keep, (int full), {
    try { localStorage.setItem("prowalk.motion", full ? "full" : "calm"); } catch (e) {}
})
EM_JS(int, song_kept, (void), {
    try { var n = parseInt(localStorage.getItem("prowalk.song"), 10); return isNaN(n) ? -1 : n; } catch (e) { return -1; }
})
EM_JS(void, song_keep, (int n), {
    try { localStorage.setItem("prowalk.song", String(n)); } catch (e) {}
})
EM_JS(int, safe_inset, (int side), {
    // the notch and home bar, in device pixels: read from a probe the page pads with env(safe-area-inset-*)
    var p = document.getElementById("safe");
    if (!p) return 0;
    var cs = getComputedStyle(p);
    var v = [cs.paddingTop, cs.paddingRight, cs.paddingBottom, cs.paddingLeft][side];
    return Math.round((parseFloat(v) || 0) * (window.devicePixelRatio || 1));
})
EM_JS(void, fit_canvas_css, (void), {
    var c = Module.canvas;
    c.style.width = window.innerWidth + 'px';
    c.style.height = window.innerHeight + 'px';
})
// clang-format on

// a browser that stops asking for sound while nobody taps would leave the walk silent for good, so look each second
// sound_start notes how long after the first tap the synth was first asked for sound, which a phone shows in its info
// card
static void sound_start(void) {
    static bool noted, armed;
    static uint32_t at;
    double ms = since_tap();
    if (noted || ms < 0) {
        return;
    }
    if (!armed) {
        armed = true;
        at = synth->Reads;
        return;
    }
    if (synth->Reads == at) {
        return;
    }
    noted = true;
    char note[48];
    snprintf(note, sizeof note, "sound %.0f run %.0f out %.0f ms", ms, tap_to_running(), output_latency());
    app_set_sound_note(app, note);
    printf("prowalk: %s\n", note);
}

static void audio_watch(double t) {
    static double at, rebuilt;
    static uint32_t seen;
    static int quiet;
    if (t - at < 1) {
        return;
    }
    at = t;
    uint32_t n = synth->Reads;
    quiet = n == seen ? quiet + 1 : 0;
    seen = n;
    if (quiet == 0) {
        audio_ok();
        return;
    }
    bool running = audio_kick() != 0;
#ifdef __EMSCRIPTEN_PTHREADS__
    if (running && quiet >= 2 && worklet_ctx && t - rebuilt > 5) {
        rebuilt = t; // running yet silent: the worklet's code threw, and its node never plays again
        worklet_connect();
    }
#else
    (void)running, (void)rebuilt;
#endif
}
#endif

static double input_scale(void) {
#ifdef __EMSCRIPTEN__
    return 1; // raylib's web backend already reports mouse and touch in canvas (device) pixels
#else
    return (double)GetRenderWidth() / (double)(GetScreenWidth() ? GetScreenWidth() : 1);
#endif
}

// latched per draw frame, cleared by the tick that reads them: a tickless frame on a 120 Hz display can't drop a tap
static bool latched[PK_COUNT];
static bool latched_any;

static void latch_presses(void) {
    for (int k = 0; k < PK_COUNT; k++) {
        latched[k] = latched[k] || IsKeyPressed(keymap[k]);
    }
    // a tap shorter than a frame never shows as held, but it is still in raylib's queue of presses
    for (int key = GetKeyPressed(); key != 0; key = GetKeyPressed()) {
        latched_any = true;
        for (int k = 0; k < PK_COUNT; k++) {
            latched[k] = latched[k] || keymap[k] == key;
        }
    }
}

// raylib's web touches are in CSS pixels, unlike its mouse; natively both share the mouse's scale.
static double touch_scale(void) {
#ifdef __EMSCRIPTEN__
    return (double)GetRenderWidth() / (double)GetScreenWidth();
#else
    return input_scale();
#endif
}

static void read_input(AppInput *in) {
    memset(in, 0, sizeof *in);
    for (int k = 0; k < PK_COUNT; k++) {
        in->down[k] = IsKeyDown(keymap[k]);
        in->pressed[k] = latched[k];
        latched[k] = false;
    }
    in->any_key = latched_any;
    latched_any = false;
    double s = input_scale();
    Vector2 m = GetMousePosition();
    in->cx = (int)((double)m.x * s);
    in->cy = (int)((double)m.y * s);
    in->mouse_down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    if (GetTouchPointCount() > 0) {
        Vector2 t = GetTouchPosition(0);
        in->touch = true;
        in->tx = (int)((double)t.x * touch_scale());
        in->ty = (int)((double)t.y * touch_scale());
    }
#ifndef __EMSCRIPTEN__
    in->closing = WindowShouldClose();
#endif
    in->tps = tps;
    in->fps = fps;
}

static void upload(int i) {
    bool dirty;
    const Image *img = app_texture(app, i, &dirty);
    if (!img) {
        return;
    }
    int w = rect_dx(img->rect), h = rect_dy(img->rect);
    if (tex[i].id == 0 || tex[i].width != w || tex[i].height != h) {
        if (tex[i].id) {
            UnloadTexture(tex[i]);
        }
        RlImage rl = {
            .data = img->pix, .width = w, .height = h, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        tex[i] = LoadTextureFromImage(rl);
        SetTextureFilter(tex[i], TEXTURE_FILTER_POINT);
        SetTextureWrap(tex[i], TEXTURE_WRAP_CLAMP); // WebGL 1 only samples non-power-of-two textures when clamped
        return;
    }
    if (dirty) {
        UpdateTexture(tex[i], img->pix);
    }
}

static void frame(void) {
    if (done) {
        return;
    }
#ifdef __EMSCRIPTEN__
    // high-DPI raylib keeps the screen in CSS pixels, so comparing with it resized the canvas every frame
    static int fit_w, fit_h;
    int pw = page_w(), ph = page_h();
    if (pw != fit_w || ph != fit_h) {
        fit_w = pw;
        fit_h = ph;
        SetWindowSize(pw, ph);
        fit_canvas_css();
    }
#endif
    double t = GetTime();
    acc += t - last_time;
    last_time = t;
    if (acc > 0.25) {
        acc = 0.25; // a hidden tab or a hitch shouldn't fast-forward the walk
    }
    // the simulation runs at a fixed 60 Hz, like Ebitengine's TPS, whatever the display's refresh
    latch_presses();
    while (acc >= 1.0 / 60 || ticks == 0) {
        AppInput in;
        read_input(&in);
        if (!app_update(app, &in)) {
            done = true;
#ifdef __EMSCRIPTEN__
            app_save(app);
            emscripten_cancel_main_loop();
#endif
            return;
        }
        acc -= 1.0 / 60;
        if (acc < 0) {
            acc = 0;
        }
        ticks++;
        if (app_turning(app)) {
            acc = fmod(acc, 1.0 / 60); // a slow frame mid-turn drops its backlog, or it would skip through the turn
        }
        PollInputEvents(); // a second tick in one frame sees only presses that arrived since the first
        latch_presses();
    }
    if (t - stat_since >= 1) {
        tps = ticks / (t - stat_since);
        fps = draws_counted / (t - stat_since);
        ticks = 1;
        draws_counted = 0;
        stat_since = t;
    }
    draws_counted++;

    int sw = GetRenderWidth(), sh = GetRenderHeight();
#ifdef __EMSCRIPTEN__
    // a phone or tablet gets the screen's own shape; a desktop keeps the 480x270 picture
    // the insets cost a style read each; they change with the page's shape, and a phone may settle them a beat late
    static int inset[4], inset_w, inset_h, inset_age;
    if (fit_w != inset_w || fit_h != inset_h || ++inset_age >= 60) {
        inset_w = fit_w;
        inset_h = fit_h;
        inset_age = 0;
        for (int i = 0; i < 4; i++) {
            inset[i] = safe_inset(i);
        }
    }
    app_set_view(app, coarse_pointer() != 0, inset[0], inset[1], inset[2], inset[3]);
    static int motion = -1; // the menu's motion choice as the page last stored it
    if (motion < 0) {
        motion = motion_kept();
        app_set_motion_full(app, motion != 0);
    } else if (motion != (int)app_motion_full(app)) {
        motion = app_motion_full(app);
        motion_keep(motion);
    }
    static int song = -2; // the menu's song as the page last stored it; -1 is all of them
    if (song == -2) {
        song = song_kept();
        synth->Song = song >= -1 && song < sound_NSongs ? song : -1;
    } else if (song != synth->Song) {
        song = synth->Song;
        song_keep(song);
    }
    app_set_calm(app, reduced_motion() != 0);
    keep_awake(app_watching(app)); // nobody touches the screen through a sunset, and a phone would sleep
    audio_watch(t);
    sound_start();
#endif
    app_draw(app, sw, sh);
#ifdef __EMSCRIPTEN__
    app_set_fullscreen(app, fullscreen_supported() != 0, fullscreen_on() != 0); // the page's own handlers toggle it
#else
    // ponytail: the desktop never reads the system's reduce-motion setting; ask the OS (NSWorkspace on macOS) if wanted
    if (app_take_fullscreen_toggle(app)) {
        ToggleBorderlessWindowed();
    }
    app_set_fullscreen(app, true, IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE));
#endif
    if (app_cursor_hidden(app)) {
        HideCursor();
    } else {
        ShowCursor();
    }
    for (int i = 0; i < TEX_COUNT; i++) {
        upload(i);
    }
    BeginDrawing();
    ClearBackground((RlColor){app_letterbox.r, app_letterbox.g, app_letterbox.b, 255});
    // draw in device pixels, whatever scale raylib applied for high-DPI
    rlDrawRenderBatchActive();
    rlViewport(0, 0, sw, sh);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0, sw, sh, 0, 0, 1);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    const AppDraw *d;
    int n = app_draws(app, &d);
    for (int i = 0; i < n; i++) {
        Texture2D tx = tex[d[i].tex];
        unsigned char a = (unsigned char)(d[i].alpha * 255.0f + 0.5f);
        DrawTextureEx(tx, (Vector2){(float)d[i].x, (float)d[i].y}, 0, (float)d[i].k, (RlColor){a, a, a, a});
    }
    EndBlendMode();
    EndDrawing();
}

#ifdef __EMSCRIPTEN__
// The page calls this when it is hidden or closed, since a tab can be killed without warning after that.
EMSCRIPTEN_KEEPALIVE int prowalk_fullscreen_at(int x, int y);
EMSCRIPTEN_KEEPALIVE int prowalk_fullscreen_at(int x, int y) {
    return app && app_fullscreen_at(app, (int)(x * touch_scale()), (int)(y * touch_scale())) ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE void prowalk_save(void);
EMSCRIPTEN_KEEPALIVE void prowalk_save(void) {
    if (app) {
        app_save(app);
    }
}
#endif

// Flags are a trust boundary: reject trailing junk and overflow rather than silently reading 0.
static uint64_t parse_u64(const char *s, uint64_t max) {
    char *end;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno != 0 || end == s || end[0] != 0 || v > max) {
        fprintf(stderr, "prowalk: bad number %s\n", s);
        exit(2);
    }
    return v;
}

static void usage(void) {
    fputs("usage: prowalk [-seed N] [-new] [-frames N] [-shot file.png] [-version]\n", stderr);
    exit(2);
}

int main(int argc, char **argv) {
    uint64_t seed = 0;
    bool fresh = false;
    int frames = 0;
    const char *shot = NULL;
    for (int i = 1; i < argc; i++) {
        const char *f = argv[i];
        if (f[0] == '-' && f[1] == '-') {
            f++; // Go's flag package takes -x and --x alike
        }
        if (strcmp(f, "-version") == 0) {
            puts(PROWALK_VERSION);
            return 0;
        } else if (strcmp(f, "-new") == 0) {
            fresh = true;
        } else if (strcmp(f, "-seed") == 0 && i + 1 < argc) {
            seed = parse_u64(argv[++i], UINT64_MAX);
        } else if (strcmp(f, "-frames") == 0 && i + 1 < argc) {
            frames = (int)parse_u64(argv[++i], 1000000);
        } else if (strcmp(f, "-shot") == 0 && i + 1 < argc) {
            shot = argv[++i];
        } else {
            usage();
        }
    }
    // smoke tests never touch the save; an explicit seed or -new starts fresh, otherwise pick up where we left off
    char save_path[1024] = "";
    if (frames == 0 && !game_SavePath(save_path, sizeof save_path)) {
        fputs("no save location\n", stderr);
        save_path[0] = 0;
    }
    Game *g;
    bool resumed = false;
    GameSave s;
    bool saved = save_path[0] && game_ReadSave(save_path, &s);
    if (saved && !fresh && (seed == 0 || seed == s.Seed)) {
        g = game_Resume(s);
        if (s.At > 0) {
            game_Sky_Away(g->Sky, difftime(time(NULL), (time_t)s.At));
        }
        seed = s.Seed;
        resumed = true;
        printf("prowalk seed %llu, resuming at %.0f, %.0f\n", (unsigned long long)s.Seed, s.X, s.Y);
    } else if (saved && !fresh) {
        // trying another seed shouldn't cost the walk you were on: only -new replaces a save
        printf("prowalk seed %llu (not saved; your walk on seed %llu is kept, -new replaces it)\n",
               (unsigned long long)seed, (unsigned long long)s.Seed);
        save_path[0] = 0;
        g = game_New(seed);
    } else {
        if (seed == 0) {
            seed = (uint64_t)(time(NULL) % 1000000) + 1;
        }
        g = game_New(seed);
        printf("prowalk seed %llu\n", (unsigned long long)seed);
    }
    synth = sound_New(seed);
    app = app_new(g, synth, frames, shot, save_path, resumed);
    if (frames == 0) {
        app_set_version(app, PROWALK_VERSION); // not in smoke-test shots, which are compared with Go's
        app_set_begin(app); // the title; in a browser it also waits out the silence before a first gesture
    }
    game_Game_Warm(g, APP_W * 2, APP_H * 2); // bake the first view (wide enough for the zoomed-out one) first

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(APP_W * 3, APP_H * 3, "prowalk");
    SetExitKey(KEY_NULL); // Escape shouldn't end a walk
#ifdef __EMSCRIPTEN_PTHREADS__
    worklet_start();
#else
    stream_start();
#endif
    last_time = stat_since = GetTime();
#ifdef __EMSCRIPTEN__
    fit_canvas_css();
    emscripten_set_main_loop(frame, 0, true);
#else
    while (!done) {
        frame();
    }
    app_save(app);
    StopAudioStream(stream);
    UnloadAudioStream(stream);
    CloseAudioDevice();
    CloseWindow();
#endif
    return 0;
}
