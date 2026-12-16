#include "app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "font7x13.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// clang-format off: JavaScript body; localStorage writes synchronously, so the walk survives a tab closing at once
EM_JS(void, keep_save, (const char *path), {
    try {
        localStorage.setItem("prowalk.save", FS.readFile(UTF8ToString(path), {encoding : "utf8"}));
    } catch (e) {
        console.warn("could not keep the walk", e);
    }
})
// clang-format on
#endif

#include "png_write.h"

#ifdef __EMSCRIPTEN__
// clang-format off: JavaScript body; the page's live region reads the cards aloud, which a canvas can't
EM_JS(void, speak, (const char *text), {
    const el = document.getElementById("spoken");
    if (el) el.textContent = UTF8ToString(text);
})
// clang-format on
#endif

enum { BEGIN_FADE = 30 };
enum { FADE_FRAMES = 45, HINT_FRAMES = 12 * 60, MAX_WORK = 1 << 16 };

const Color app_letterbox = {0x2e, 0x26, 0x32, 0xff};

static const char *const hint[] = {
    "WASD walk   shift hurry   space wander",
    "E sit, row, invite   L look up at the sky",
    "click go   hold steer   < > turn   ? help",
    "T time  N weather  H info  F full",
    "M sound   J next song",
};

// a finger has no keys: the touch card says so, and its rows below the first are buttons
static const char *const touch_hint[] = {
    "tap to go   hold to steer",
    "tap the dog, a bench or a boat",
    "sit, then look up   ? more",
};

enum { T_WANDER = 1, T_TIME, T_WEATHER, T_SOUND, T_MUSIC, T_MOTION, T_INFO, T_FULL, T_ROWS };
enum {
    TOUCH_ROW = 28,
    BUTTON = 30,
    UI_MARGIN = 6,
    PILL_W = 8 * FONT_ADVANCE + 8,
    COMPASS = 28
}; // touch rows and the ? button are bigger than text, for thumbs

struct App {
    Game *g;
    GameRenderer *r, *rw; // rw is the wide view, made at whatever size the window needs
    double *work;         // per-frame update+draw seconds, for the smoke-test report
    double upd;
    SoundSynth *synth;
    Image *prev; // the last game frame at the old zoom, kept for the dissolve
    Image *ui;   // the cards, drawn at the normal view's scale
    Image *cursor;
    Image *last; // the game image shown last frame, for the dissolve
    time_t wall; // the clock at the last tick: a long gap is time away (a hidden tab, a sleeping laptop)
    double frame_sum, frame_max; // this window's tick-plus-draw times, in seconds
    const Image *tex[TEX_COUNT];
    int frames, max_frames;
    int nwork;
    int prev_k;
    int fade;
    int fit_k;
    int base_k;
    int hint_t;
    int frame_n;
    int begin_t; // frames left of the card fading out
    int ui_k;
    int ndraws;
    Point prev_at;
    Point fit, fit_size; // where the frame sits in the window, and its scale, from the last draw
    Point last_cursor;
    Point ui_at;     // where the card layer sits in the window, and its scale, from the last draw
    int inset[4];    // top, right, bottom, left in screen pixels: the notch and the home bar
    int ui_inset[4]; // the same in card-layer pixels, from the last draw
    AppDraw draws[TEX_COUNT];
    bool hud;
    bool wide;
    bool touch;
    bool cursor_hidden, fullscreen_toggle;
    bool help;       // the controls card, held open by ? until ? again
    bool touch_seen; // a finger has been used: the touch card and the ? button replace the keyboard card
    bool first_touch;
    bool finger; // a finger is down right now; touch above means the pointer was last a finger
    bool fs_supported, fs_on;
    bool calm_asked, motion_full; // the system asks for less motion; the player chose the full turn anyway
    bool fill;                    // the view takes the screen's shape (phones) instead of the fixed 480x270
    bool begin_wait, begin_down, begin_wander; // the opening card is up; a pointer is down on it; wandering on hold
    bool mouse_was, mouse_ui;                  // the button was down last tick; this click landed on the look button
    bool ui_press; // this touch landed on the ? button or the card, so the walker doesn't go there
    bool dirty[TEX_COUNT];
    char version[48];
    char frame_text[48]; // the last full window, for the info card
    char sound_text[48]; // how long the sound took to start, for a bug report from a phone with no console
    char act_text[64];
    char spoken[192]; // what the cards say, for a screen reader
    char row_text[T_ROWS][32];
    char shot[1024];
    char save_path[1024];
};

App *app_new(Game *g, SoundSynth *synth, int max_frames, const char *shot, const char *save_path, bool resumed) {
    App *a = xcalloc(1, sizeof *a);
    a->g = g;
    a->r = game_NewRenderer(APP_W, APP_H);
    a->max_frames = max_frames;
    g->AutoLook = max_frames == 0; // smoke runs and shots stay comparable: the idle walker never looks up in them
    a->synth = synth;
    snprintf(a->shot, sizeof a->shot, "%s", shot ? shot : "");
    snprintf(a->save_path, sizeof a->save_path, "%s", save_path ? save_path : "");
    a->hint_t = resumed ? 5 * 60 : HINT_FRAMES; // a fresh walk; a resumed one gets a short reminder
    a->ui = image_new(rect(0, 0, APP_W, APP_H));
    a->cursor = game_CursorImage();
    if (max_frames > 0) {
        a->work = xcalloc((size_t)max_frames + 1, sizeof(double));
    }
    a->tex[TEX_CURSOR] = a->cursor;
    a->dirty[TEX_CURSOR] = true;
    return a;
}

void app_free(App *a) {
    if (!a) {
        return;
    }
    game_Renderer_free(a->r);
    game_Renderer_free(a->rw);
    image_free(a->prev);
    image_free(a->ui);
    image_free(a->cursor);
    free(a->work);
    free(a);
}

// A failed save is reported but never stops the game.
void app_save(App *a) {
    if (a->save_path[0] == 0) {
        return;
    }
    GameSave s = game_Game_Snapshot(a->g);
    s.At = (int64_t)time(NULL);
    if (!game_WriteSave(a->save_path, s)) {
        fprintf(stderr, "could not save the walk to %s\n", a->save_path);
    }
#ifdef __EMSCRIPTEN__
    keep_save(a->save_path);
#endif
}

static bool pressed2(const AppInput *in, AppKey k1, AppKey k2) { return in->down[k1] || in->down[k2]; }

static int cmp_double(const void *x, const void *y) {
    double a = ((const double *)x)[0], b = ((const double *)y)[0];
    return (a > b) - (a < b);
}

// sound_cycle steps the sound through on, the world without music, and off.
// ponytail: unsynchronised bools read by the audio thread; a missed toggle frame is harmless
static void sound_cycle(App *a) {
    SoundSynth *s = a->synth;
    if (s->Muted) {
        s->Muted = s->MusicOff = false;
    } else if (s->MusicOff) {
        s->Muted = true;
    } else {
        s->MusicOff = true;
    }
}

static const char *sound_word(const App *a) { return a->synth->Muted ? "off" : a->synth->MusicOff ? "no music" : "on"; }

// song_cycle steps the music through each song alone, then back to all of them in turn.
static void song_cycle(App *a) {
    int n = a->synth->Song + 1;
    a->synth->Song = n >= sound_NSongs ? -1 : n;
}

static const char *song_word(const App *a) {
    int n = a->synth->Song;
    return n >= 0 && n < sound_NSongs ? sound_SongNames[n] : "all songs";
}

// touch_rows are the touch card's lines, each saying what it is now, and acts which of T_* a tap on each one does.
// touch_rows names the touch card's rows and their values (row 0 is the note on how to steer, with no value).
static int touch_rows(App *a, const char *rows[T_ROWS], const char *vals[T_ROWS], int acts[T_ROWS]) {
    const char *on_off[2] = {"off", "on"};
    int n = 0;
    rows[n] = "tap to go   hold to steer";
    vals[n] = "";
    acts[n++] = 0;
    for (int t = T_WANDER; t < T_ROWS; t++) {
        char *b = a->row_text[t];
        size_t cap = sizeof a->row_text[t];
        switch (t) {
        case T_WANDER:
            rows[n] = "wander";
            snprintf(b, cap, "%s", on_off[a->g->Wandering]);
            break;
        case T_TIME:
            rows[n] = "time";
            snprintf(b, cap, "%.0fx", a->g->Sky->Speed);
            break;
        case T_WEATHER:
            rows[n] = "weather";
            snprintf(b, cap, "%s", game_weathers[a->g->Sky->Target].Name);
            break;
        case T_SOUND:
            rows[n] = "sound";
            snprintf(b, cap, "%s", sound_word(a));
            break;
        case T_MUSIC:
            rows[n] = "music";
            snprintf(b, cap, "%s", song_word(a));
            break;
        case T_MOTION:
            if (!a->calm_asked) {
                continue; // only a player whose system asks for less motion has anything to choose
            }
            rows[n] = "motion";
            snprintf(b, cap, "%s", a->motion_full ? "full" : "calm");
            break;
        case T_INFO:
            rows[n] = "info";
            snprintf(b, cap, "%s", on_off[a->hud]);
            break;
        case T_FULL:
            if (!a->fs_supported) {
                continue; // iPhones have no full screen for pages; a row that does nothing is worse than none
            }
            rows[n] = "full screen";
            snprintf(b, cap, "%s", on_off[a->fs_on]);
            break;
        default:
            break;
        }
        vals[n] = b;
        acts[n++] = t;
    }
    return n;
}

static int card_w(const char *const *lines, int n) {
    int w = 0;
    for (int i = 0; i < n; i++) {
        w = imax(w, (int)strlen(lines[i]) * FONT_ADVANCE);
    }
    return w + 12;
}

enum { IN_TOP, IN_RIGHT, IN_BOTTOM, IN_LEFT };

// help_button is the ? box: bottom right, where a thumb rests, clear of the home bar.
static Rect help_button(const App *a) {
    int x1 = rect_dx(a->ui->rect) - UI_MARGIN - a->ui_inset[IN_RIGHT];
    int y1 = rect_dy(a->ui->rect) - 8 - a->ui_inset[IN_BOTTOM];
    return rect(x1 - BUTTON, y1 - BUTTON, x1, y1);
}

// turn_button is one of the two view-turning boxes, low on the left where the other thumb rests: -1 is <, +1 is >.
// They sit a row up, clear of the action button, which is centred and on an upright phone reaches this far left.
static const char *const turn_pad = "    "; // the width of a turn button: four characters' worth

static Rect turn_button(const App *a, int dir) {
    int w = card_w(&turn_pad, 1);
    int x0 = UI_MARGIN + a->ui_inset[IN_LEFT] + (dir > 0 ? w + 4 : 0);
    int y1 = rect_dy(a->ui->rect) - 8 - a->ui_inset[IN_BOTTOM] - BUTTON - 6;
    return rect(x0, y1 - BUTTON, x0 + w, y1);
}

// touch_card is where the touch card of n rows sits: opening upward from the ? button. Row 0 is the steering note;
// the rest are a name and room for the widest value.
static Rect touch_card(const App *a, const char *const *rows, int n) {
    Rect b = help_button(a);
    int w = imax(card_w(rows, 1), card_w(rows + 1, n - 1) + PILL_W + 8), h = n * TOUCH_ROW + 6;
    int room = rect_dy(a->ui->rect) - 2 * UI_MARGIN - a->ui_inset[IN_TOP] - a->ui_inset[IN_BOTTOM];
    if (h > room) { // a phone on its side with every row showing: rows close up rather than run off the top
        h = n * imax(22, (room - 6) / n) + 6;
    }
    if (b.min.y - 4 - h < UI_MARGIN + a->ui_inset[IN_TOP]) { // too short a screen (sideways): beside the button
        return rect(b.min.x - 4 - w, b.max.y - h, b.min.x - 4, b.max.y);
    }
    return rect(b.max.x - w, b.min.y - 4 - h, b.max.x, b.min.y - 4);
}

// touch_act_at is the T_* of the open touch card's row under a card-layer pixel: 0 for its first line, -1 off it.
static int touch_act_at(App *a, int ux, int uy) {
    if (!a->help || !a->touch_seen) {
        return -1;
    }
    const char *rows[T_ROWS], *vals[T_ROWS];
    int acts[T_ROWS];
    int n = touch_rows(a, rows, vals, acts);
    Rect c = touch_card(a, rows, n);
    int row = (uy - c.min.y - 3) / ((rect_dy(c) - 6) / n);
    if (!pt_in(pt(ux, uy), c) || row < 0 || row >= n) {
        return -1;
    }
    return acts[row];
}

bool app_fullscreen_at(App *a, int x, int y) {
    return a->ui_k > 0 && touch_act_at(a, (x - a->ui_at.x) / a->ui_k, (y - a->ui_at.y) / a->ui_k) == T_FULL;
}

static const char *const look_up = "  look up  ", *const look_down = "  look down  ";

// touch_action is the bottom card as a button, for fingers that have no E key: its label and place, or NULL when none.
static const char *touch_action(App *a, Rect *at) {
    if (!a->touch_seen || game_Game_Note(a->g)[0]) {
        return NULL;
    }
    const char *p = game_Game_Prompt(a->g);
    if (strncmp(p, "E  ", 3) == 0) {
        p += 3;
    } else if (strncmp(p, "click  ", 7) == 0) {
        p += 7;
    } else if (a->g->Player.Sitting) {
        p = "stand up";
    }
    if (p[0] == 0) {
        return NULL;
    }
    snprintf(a->act_text, sizeof a->act_text, "  %s  ", p);
    const char *label = a->act_text;
    int w = card_w(&label, 1), h = BUTTON;
    int x = (rect_dx(a->ui->rect) - w) / 2, y1 = rect_dy(a->ui->rect) - 8 - a->ui_inset[IN_BOTTOM];
    if (game_Game_Look(a->g) == 1) {
        x += (card_w(&look_up, 1) + 4) / 2; // the pair is centred: look up, then this
    }
    at[0] = rect(x, y1 - h, x + w, y1);
    return label;
}

// look_button is the button that tilts the view to the sky and back, for fingers and for a mouse with no L key.
static const char *look_button(App *a, Rect *at) {
    int st = game_Game_Look(a->g);
    if (st == 0 || a->begin_wait || (st == 1 && game_Game_Note(a->g)[0])) {
        return NULL; // looking down never hides behind a note: it is the only way back a finger can see
    }
    const char *label = st == 2 ? look_down : look_up;
    int y1 = rect_dy(a->ui->rect) - 8 - a->ui_inset[IN_BOTTOM], h = BUTTON;
    Rect act;
    if (st == 1 && !a->touch_seen) {
        label = game_Game_Prompt(a->g); // a mouse clicks the line that says what L does; it is drawn as the prompt
        h = 20;
    }
    int w = card_w(&label, 1), x = (rect_dx(a->ui->rect) - w) / 2;
    if (st == 1 && touch_action(a, &act)) {
        x = act.min.x - 4 - w;
    } else if (st == 2) {
        x = imax(x, turn_button(a, 1).max.x + 4); // on the bottom row, under the sky, and never on a turn button
    }
    at[0] = rect(x, y1 - h, x + w, y1);
    return label;
}

// touch_ui acts on a finger landing on the ? button or a row of the open touch card; true means it did.
static bool touch_ui(App *a, int x, int y, GameInput *gi) {
    if (a->ui_k == 0) {
        return false;
    }
    int ux = (x - a->ui_at.x) / a->ui_k, uy = (y - a->ui_at.y) / a->ui_k;
    if (pt_in(pt(ux, uy), help_button(a))) {
        a->help = !a->help;
        a->hint_t = 0;
        return true;
    }
    for (int dir = -1; dir <= 1 && !a->help; dir += 2) { // under the open card, the card answers
        if (pt_in(pt(ux, uy), turn_button(a, dir))) {
            gi->Turn = dir;
            return true;
        }
    }
    Rect at;
    if (look_button(a, &at) && pt_in(pt(ux, uy), at)) {
        gi->Look = true;
        return true;
    }
    if (touch_action(a, &at) && pt_in(pt(ux, uy), at)) {
        gi->Sit = true;
        return true;
    }
    if (!a->help) {
        return false;
    }
    int act = touch_act_at(a, ux, uy);
    if (act < 0) {
        a->help = false; // a tap anywhere else puts the card away, and is spent doing so
        return true;
    }
    switch (act) {
    case T_WANDER:
        gi->ToggleWander = true;
        break;
    case T_TIME:
        gi->CycleTime = true;
        break;
    case T_WEATHER:
        gi->NextWeather = true;
        break;
    case T_SOUND:
        sound_cycle(a);
        break;
    case T_MUSIC:
        song_cycle(a);
        break;
    case T_MOTION:
        app_set_motion_full(a, !a->motion_full);
        break;
    case T_INFO:
        a->hud = !a->hud;
        break;
    case T_FULL:
        a->fullscreen_toggle = true;
        break;
    default:
        break;
    }
    return true; // the first row only explains, but a tap on it still belongs to the card
}

// pointer reads the mouse, or the first touch, in frame pixels; outside the frame it is absent.
static void pointer(App *a, const AppInput *in, GameInput *gi) {
    gi->HurryFar = true; // before any early return: a tapped goal keeps hurrying after the finger lifts
    a->cursor_hidden = false;
    if (a->fit_k == 0) {
        return;
    }
    int x = in->cx, y = in->cy;
    bool down = in->mouse_down;
    bool moved = x != a->last_cursor.x || y != a->last_cursor.y;
    a->last_cursor = pt(x, y);
    bool start = in->touch && !a->finger, lift = !in->touch && a->finger;
    a->finger = in->touch;
    if (lift) {
        a->ui_press = false;
        if (a->first_touch && !a->help) {
            a->hint_t = 5 * 60; // the card just switched to touch wording; once the finger lifts, give it a moment
        }
        a->first_touch = false;
    }
    if (in->touch) {
        x = in->tx;
        y = in->ty;
        down = true;
        if (start) {
            a->ui_press = touch_ui(a, x, y, gi);
            a->first_touch = a->first_touch || !a->touch_seen;
        }
        a->touch = true;
        a->touch_seen = true;
    } else if (a->touch && !moved) {
        return; // a finger lifted: no hover, and no cursor left behind where it was
    } else {
        a->touch = false;
    }
    Rect lk;
    if (!in->touch && down && !a->mouse_was && a->ui_k > 0 && look_button(a, &lk) &&
        pt_in(pt((x - a->ui_at.x) / a->ui_k, (y - a->ui_at.y) / a->ui_k), lk)) {
        gi->Look = true;
        a->mouse_ui = true; // the click is the button's: the walker doesn't set off for the ground under it
    }
    a->mouse_ui = a->mouse_ui && down && !in->touch;
    a->mouse_was = down && !in->touch;
    if (a->ui_press || a->mouse_ui) {
        return;
    }
    gi->Follow = !a->touch;
    int px = (x - a->fit.x) / a->fit_k, py = (y - a->fit.y) / a->fit_k;
    if (x < a->fit.x || y < a->fit.y || px >= a->fit_size.x || py >= a->fit_size.y) {
        return; // over the letterbox
    }
    a->cursor_hidden = true; // the game draws its own pixel cursor
    gi->Pointer = true;
    gi->PX = px;
    gi->PY = py;
    gi->Down = down;
}

// begin_gate holds the game's input until one tap or key: a browser plays no sound before a finger has lifted, so a
// first touch that was a long press to walk would be a silent walk. The tap itself goes nowhere else.
static void begin_gate(App *a, const AppInput *in) {
    bool down = in->touch || in->mouse_down, key = in->any_key;
    for (int i = 0; i < PK_COUNT; i++) {
        key = key || in->pressed[i];
    }
    if (in->touch) {
        a->touch = a->touch_seen = true; // the swallowed tap still says this is a finger: touch cards from the start
    }
    a->last_cursor = pt(in->cx, in->cy); // or the lift would read as a mouse moving, and draw its arrow
    // behind the card the walker waits where the save left it, and a wandering walk sets off again on the tap
    a->begin_wander = a->begin_wander || a->g->Wandering;
    a->g->Wandering = false;
    a->g->idle = 0;
    if (key || (a->begin_down && !down)) {
        a->g->Wandering = a->begin_wander;
        a->begin_wait = false;
        a->begin_t = BEGIN_FADE;
    }
    a->begin_down = down;
}

// key_note says what a toggle key just did: on the keyboard nothing else shows it (the touch menu shows its rows).
static void key_note(App *a, const AppInput *in) {
    char s[32];
    const GameSky *sky = a->g->Sky;
    if (in->pressed[PK_T]) {
        if (sky->Speed == 1) {
            snprintf(s, sizeof s, "time  normal");
        } else {
            snprintf(s, sizeof s, "time  %.0fx", sky->Speed);
        }
    } else if (in->pressed[PK_N]) {
        snprintf(s, sizeof s, "weather  %s", game_weathers[sky->Target].Name);
    } else if (in->pressed[PK_M]) {
        snprintf(s, sizeof s, "sound  %s", sound_word(a));
    } else if (in->pressed[PK_J]) {
        snprintf(s, sizeof s, "music  %s", song_word(a));
    } else if (in->pressed[PK_SPACE]) {
        snprintf(s, sizeof s, "%s", a->g->Wandering ? "wandering" : "walking");
    } else {
        return;
    }
    game_Game_say(a->g, s);
}

static void read_input(App *a, const AppInput *in, GameInput *gi) {
    if (pressed2(in, PK_LEFT, PK_A)) {
        gi->DX--;
    }
    if (pressed2(in, PK_RIGHT, PK_D)) {
        gi->DX++;
    }
    if (pressed2(in, PK_UP, PK_W)) {
        gi->DY--;
    }
    if (pressed2(in, PK_DOWN, PK_S)) {
        gi->DY++;
    }
    gi->Run = pressed2(in, PK_SHIFT_L, PK_SHIFT_R);
    gi->ToggleWander = in->pressed[PK_SPACE];
    gi->CycleTime = in->pressed[PK_T];
    gi->NextWeather = in->pressed[PK_N];
    gi->Sit = in->pressed[PK_E];
    gi->Look = in->pressed[PK_L];
    if (in->pressed[PK_M]) {
        sound_cycle(a);
    }
    if (in->pressed[PK_J]) {
        song_cycle(a);
    }
    if (in->pressed[PK_H]) {
        a->hud = !a->hud;
    }
    if (in->pressed[PK_F]) {
        a->fullscreen_toggle = true;
    }
    gi->Turn = in->pressed[PK_PERIOD] - in->pressed[PK_COMMA];
    if (in->pressed[PK_SLASH]) {
        a->help = !a->help;
        a->hint_t = 0; // the startup card shouldn't reappear when help closes
    }
    pointer(a, in, gi);
    if (a->hint_t > 0) {
        a->hint_t--;
        if (a->frames > 60 && (gi->DX != 0 || gi->DY != 0 || gi->Sit || gi->Look || gi->ToggleWander || gi->Down)) {
            a->hint_t = imin(a->hint_t, 60); // got it: fade out
        }
    }
}

bool app_update(App *a, const AppInput *in) {
    if (in->closing) {
        return false; // main saves on the way out
    }
    if (a->frames % (60 * 60) == 0 && a->frames > 0) {
        app_save(a); // every minute too, in case of a crash
    }
    time_t wall = time(NULL);
    if (a->max_frames == 0 && a->wall > 0 && difftime(wall, a->wall) > 60) { // smoke runs stay comparable
        game_Sky_Away(a->g->Sky, difftime(wall, a->wall));
    }
    a->wall = wall;
    if (a->max_frames > 0 && a->frames >= a->max_frames) {
        int n = a->nwork;
        qsort(a->work, (size_t)n, sizeof(double), cmp_double);
        if (n > 0) {
            printf("tps %.1f fps %.1f  work p50 %.3fms p99 %.3fms max %.3fms  sync bakes %d\n", in->tps, in->fps,
                   a->work[n / 2] * 1e3, a->work[n * 99 / 100] * 1e3, a->work[n - 1] * 1e3, a->g->Chunks->SyncBakes);
        }
        return false;
    }
    a->frames++;
    GameInput gi = {0};
    bool keys = !a->begin_wait; // the key that lifts the title card only lifts it
    if (a->begin_wait) {
        begin_gate(a, in);
    } else {
        read_input(a, in, &gi);
    }
    a->begin_t -= a->begin_t > 0;
    double t0 = now_seconds();
    game_Game_Update(a->g, gi);
    if (keys) {
        key_note(a, in);
    }
    a->upd = now_seconds() - t0;
    if (a->g->Wide != a->wide && a->last != NULL) {
        a->wide = a->g->Wide;
        if (a->base_k >= 3 &&
            !a->g->Calm) { // below 3x the wide view isn't drawn, so there is nothing to dissolve between
            image_free(a->prev);
            a->prev = image_new(a->last->rect);
            memcpy(a->prev->pix, a->last->pix, (size_t)a->last->stride * (size_t)rect_dy(a->last->rect));
            a->prev_at = a->fit;
            a->prev_k = a->fit_k;
            a->fade = FADE_FRAMES;
            a->tex[TEX_PREV] = a->prev;
            a->dirty[TEX_PREV] = true;
        }
    }
    sound_Synth_Set(a->synth, game_Game_Audio(a->g));
    for (int i = 0; i < a->g->Steps.len; i++) {
        sound_Synth_Step(a->synth, a->g->Steps.data[i]);
    }
    for (int i = 0; i < a->g->Calls.len; i++) {
        sound_Synth_Call(a->synth, a->g->Calls.data[i]);
    }
    return true;
}

static uint8_t mul8(uint8_t c, float k) { return (uint8_t)lroundf((float)c * k); }

// Porter-Duff source-over of a premultiplied colour scaled by coverage, as Ebitengine blends.
static void over(Image *dst, int x, int y, Color src, uint8_t cov) {
    if (!pt_in(pt(x, y), dst->rect) || cov == 0) {
        return;
    }
    uint8_t *p = dst->pix + image_off(dst, x, y);
    float m = (float)cov / 255.0f;
    float sa = (float)src.a / 255.0f * m;
    const uint8_t s[4] = {src.r, src.g, src.b, src.a};
    for (int i = 0; i < 4; i++) {
        float v = (float)s[i] * m + (float)p[i] * (1 - sa);
        p[i] = (uint8_t)fminf(255.0f, lroundf(v) < 0 ? 0.0f : (float)lroundf(v));
    }
}

static Color premul(Color c, float alpha) {
    float a = (float)c.a / 255.0f * alpha;
    return (Color){mul8(c.r, a), mul8(c.g, a), mul8(c.b, a), mul8(255, a)};
}

static void text(Image *dst, const char *s, int x, int y, Color ink) {
    for (int i = 0; s[i]; i++) {
        int ch = (unsigned char)s[i];
        if (ch < FONT_FIRST || ch > FONT_LAST) {
            ch = '?';
        }
        for (int gy = 0; gy < FONT_HEIGHT; gy++) {
            for (int gx = 0; gx < FONT_WIDTH; gx++) {
                over(dst, x + i * FONT_ADVANCE + gx, y + gy, ink, font7x13[ch - FONT_FIRST][gy][gx]);
            }
        }
    }
}

enum { WORDMARK_W = 46, WORDMARK_H = 11 };
// the name as a pixel grid: # is a letter
static const char *const wordmark_rows[WORDMARK_H] = {
    "....................................##..##....", "....................................##..##....",
    "....................................##..##....", "#####..##.##..####..##....##..####..##..##..##",
    "##..##.#####.##..##.##....##.....##.##..##.##.", "##..##.###...##..##.##.##.##..#####.##..####..",
    "##..##.##....##..##.##.##.##.##..##.##..####..", "##..##.##....##..##.########.##..##.##..##.##.",
    "#####..##.....####...##..##...#####..##.##..##", "##............................................",
    "##............................................",
};

// wordmark draws the name at k screen pixels per grid pixel, over a plum shadow one grid pixel down and right.
static void wordmark(Image *dst, int x, int y, int k, float alpha) {
    const Color ink = premul((Color){0xfa, 0xec, 0xcc, 0xff}, alpha);
    const Color shade = premul((Color){0x2e, 0x26, 0x32, 0xff}, alpha);
    for (int pass = 0; pass < 2; pass++) { // every shadow first, so no letter is dimmed by its neighbour's
        for (int gy = 0; gy < WORDMARK_H; gy++) {
            for (int gx = 0; gx < WORDMARK_W; gx++) {
                char c = wordmark_rows[gy][gx];
                if (c == '.') {
                    continue;
                }
                Color col = pass == 0 ? shade : ink;
                int ox = x + gx * k + (pass == 0 ? k : 0), oy = y + gy * k + (pass == 0 ? k : 0);
                for (int d = 0; d < k * k; d++) {
                    over(dst, ox + d % k, oy + d / k, col, 255);
                }
            }
        }
    }
}

// card_dim is a soft plum panel of cream text, one line per row of row px, at (x, y); lines from dim on are faint.
static void card_dim(Image *dst, const char *const *lines, int n, int x, int y, int row, float alpha, int dim) {
    const Color ink = {0xfa, 0xec, 0xcc, 0xff};
    const Color panel = {0x2e, 0x26, 0x32, 0xc8};
    int w = card_w(lines, n), h = n * row + 6;
    Color bg = panel;
    bg.a = (uint8_t)((float)bg.a * alpha);
    bg = premul((Color){bg.r, bg.g, bg.b, 255}, (float)bg.a / 255.0f);
    // over() at full coverage in whole numbers: a float lroundf per channel per pixel cost about 1 ms a frame
    Rect cr = rect(imax(x, dst->rect.min.x), imax(y, dst->rect.min.y), imin(x + w, dst->rect.max.x),
                   imin(y + h, dst->rect.max.y));
    const int s[4] = {bg.r, bg.g, bg.b, bg.a}, keep = 255 - bg.a;
    for (int py = cr.min.y; py < cr.max.y; py++) {
        uint8_t *p = dst->pix + image_off(dst, cr.min.x, py);
        for (int px = cr.min.x; px < cr.max.x; px++, p += 4) {
            for (int i = 0; i < 4; i++) {
                p[i] = (uint8_t)imin(255, s[i] + (p[i] * keep * 2 + 255) / 510);
            }
        }
    }
    for (int i = 0; i < n; i++) {
        text(dst, lines[i], x + 6, y + 3 + i * row + (row - 14) / 2, premul(ink, i < dim ? alpha : 0.6f * alpha));
    }
}

static void card(Image *dst, const char *const *lines, int n, int x, int y, int row, float alpha) {
    card_dim(dst, lines, n, x, y, row, alpha, n);
}

// touch_menu draws the touch card: the steering note dimmed and ruled off, then each setting's name with its value as
// a cream pill against the right edge, so a long name never runs into its value.
static void touch_menu(Image *dst, Rect c, const char *const *rows, const char *const *vals, int n) {
    const Color bg = premul((Color){0x2e, 0x26, 0x32, 0xff}, 0xc8 / 255.0f); // as card's panel
    for (int y = c.min.y; y < c.max.y; y++) {
        for (int x = c.min.x; x < c.max.x; x++) {
            over(dst, x, y, bg, 255);
        }
    }
    const Color ink = {0xfa, 0xec, 0xcc, 0xff}, plum = {0x2e, 0x26, 0x32, 0xff};
    int pitch = (rect_dy(c) - 6) / n; // touch_card closes the rows up on a short screen
    for (int i = 0; i < n; i++) {
        int y = c.min.y + 3 + i * pitch, ty = y + (pitch - 14) / 2;
        if (i == 0) {
            text(dst, rows[0], c.min.x + 6, ty, premul(ink, 0.65f));
            for (int x = c.min.x + 4; x < c.max.x - 4; x++) {
                over(dst, x, y + pitch - 1, premul(ink, 0.3f), 255);
            }
            continue;
        }
        text(dst, rows[i], c.min.x + 6, ty, ink);
        int pw = (int)strlen(vals[i]) * FONT_ADVANCE + 8, px = c.max.x - 6 - pw;
        for (int py = ty - 2; py < ty + 16; py++) {
            for (int x = px; x < px + pw; x++) {
                over(dst, x, py, ink, 255);
            }
        }
        text(dst, vals[i], px + 4, ty, plum);
    }
}

// framed is a touch button's panel: nearly opaque, with a light rim, so it holds up over dark trees.
static void framed(Image *dst, Rect b, float alpha) {
    const Color panel = premul((Color){0x2e, 0x26, 0x32, 0xff}, 0.92f * alpha);
    const Color rim = premul((Color){0xfa, 0xec, 0xcc, 0xff}, 0.75f * alpha);
    for (int y = b.min.y; y < b.max.y; y++) {
        for (int x = b.min.x; x < b.max.x; x++) {
            bool edge = x == b.min.x || y == b.min.y || x == b.max.x - 1 || y == b.max.y - 1;
            over(dst, x, y, edge ? rim : panel, 255);
        }
    }
}

// chevron draws a < (dir -1) or > (dir +1) two pixels thick, centred on (cx, cy).
static void chevron(Image *dst, int cx, int cy, int dir, Color ink) {
    for (int dy = -5; dy <= 5; dy++) {
        int x = cx + dir * (3 - abs(dy));
        over(dst, x, cy + dy, ink, 255);
        over(dst, x - dir, cy + dy, ink, 255);
    }
}

// compass is a small box with an N toward north and a needle trailing away from it, for once the view has turned.
static void compass(Image *dst, Rect b, double nx, double ny) {
    framed(dst, b, 1);
    double cx = (b.min.x + b.max.x - 1) / 2.0, cy = (b.min.y + b.max.y - 1) / 2.0, r = rect_dx(b) / 2.0 - 3;
    const Color cream = {0xfa, 0xec, 0xcc, 0xff}, honey = {0xe0, 0xa0, 0x40, 0xff};
    for (int i = 0; i <= (int)(r * 4); i++) {
        double t = -i / 4.0;
        int x = (int)lround(cx + nx * t), y = (int)lround(cy + ny * t);
        over(dst, x, y, honey, 255);
        over(dst, x + (fabs(ny) >= fabs(nx)), y + (fabs(ny) < fabs(nx)), honey, 255); // two pixels across the needle
    }
    text(dst, "N", (int)lround(cx + nx * (r - 3)) - FONT_WIDTH / 2, (int)lround(cy + ny * (r - 3)) - 6, cream);
}

// app_card is a card of text rows; bottom centres it above the lower edge, otherwise it sits top-left.
void app_card(Image *dst, const char *const *lines, int n, int margin, bool bottom, float alpha) {
    int x = margin, y = margin;
    if (bottom) {
        x = (rect_dx(dst->rect) - card_w(lines, n)) / 2;
        y = rect_dy(dst->rect) - (n * 14 + 6) - margin;
    }
    card(dst, lines, n, x, y, 14, alpha);
}

// Splits on newlines into at most 16 lines that point into buf.
static int split_lines(const char *s, char *buf, size_t n, const char *lines[16]) {
    snprintf(buf, n, "%s", s);
    int count = 0;
    char *p = buf;
    while (count < 16) {
        lines[count++] = p;
        char *nl = strchr(p, '\n');
        if (!nl) {
            break;
        }
        nl[0] = 0;
        p = nl + 1;
    }
    return count;
}

Image *app_compose_shot(const Image *game, const Image *ui) {
    int w = rect_dx(ui->rect), h = rect_dy(ui->rect);
    Image *shot = image_new(rect(0, 0, w, h));
    memcpy(shot->pix, game->pix, (size_t)shot->stride * (size_t)h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            Color c = image_at(ui, x, y);
            over(shot, x, y, c, 255);
        }
    }
    return shot;
}

bool app_write_png(const Image *img, const char *path) {
    return png_write(path, rect_dx(img->rect), rect_dy(img->rect), img->pix, img->stride) != 0;
}

// speak_cards mirrors the cards into text for a screen reader; a wandering walk's passing prompts stay quiet.
static void speak_cards(App *a, const char *note, const char *prompt, const char *const *sign, int nsign) {
    char s[sizeof a->spoken] = "";
    if (a->begin_wait) {
        // the title: the page itself says what the game is
    } else if (note[0]) {
        snprintf(s, sizeof s, "%s", note);
    } else if (!a->g->Wandering) {
        snprintf(s, sizeof s, "%s", prompt);
        for (int i = 0; i < nsign; i++) {
            size_t n = strlen(s);
            snprintf(s + n, sizeof s - n, "%s%s", n ? ". " : "", sign[i]);
        }
    }
    if (strcmp(s, a->spoken) != 0) {
        memcpy(a->spoken, s, sizeof s);
#ifdef __EMSCRIPTEN__
        speak(s);
#endif
    }
}

const char *app_spoken(const App *a) { return a->spoken; }

void app_set_calm(App *a, bool calm) {
    a->calm_asked = calm;
    a->g->Calm = calm && !a->motion_full;
}

void app_set_motion_full(App *a, bool full) {
    a->motion_full = full;
    app_set_calm(a, a->calm_asked);
}

bool app_motion_full(const App *a) { return a->motion_full; }

void app_draw(App *a, int sw, int sh) {
    // the view takes the screen's shape at the whole-number scale that brings its short side nearest 270 game pixels
    // (closer on a touch screen, so the walker and its buttons are big enough for a thumb): every art pixel stays
    // square
    int k = imax(1, (int)lround((double)imin(sw, sh) / (a->fill ? APP_TOUCH : APP_H)));
    int vw = imax(1, sw / k), vh = imax(1, sh / k);
    if (rect_dx(a->r->Img->rect) != vw || rect_dy(a->r->Img->rect) != vh) {
        game_Renderer_free(a->r);
        a->r = game_NewRenderer(vw, vh);
        image_free(a->ui);
        a->ui = image_new(rect(0, 0, vw, vh));
        image_free(a->prev); // a dissolve from the old shape would land in the wrong place
        a->prev = NULL;
        a->fade = 0;
    }
    for (int i = 0; i < 4; i++) {
        a->ui_inset[i] = (a->inset[i] + k - 1) / k;
    }
    a->base_k = k;
    GameRenderer *r = a->r;
    // one step coarser scale shows more land: ~1.5x on a desktop, and the gentlest step there is (k-1) on a filled
    // phone screen, which already draws more pixels than the desktop's normal view. Below 3x it would cost too many.
    int kw = a->fill ? k - 1 : k * 2 / 3;
    bool shooting =
        a->shot[0] && a->frames == a->max_frames; // a shot is the normal view, so it lines up with the cards
    if (a->wide && k >= 3 && !shooting) {
        int ww = vw * k / kw, wh = vh * k / kw;
        if (a->rw == NULL || rect_dx(a->rw->Img->rect) != ww || rect_dy(a->rw->Img->rect) != wh) {
            game_Renderer_free(a->rw);
            a->rw = game_NewRenderer(ww, wh);
        }
        r = a->rw;
        k = kw;
    }
    double t0 = now_seconds();
    game_Game_Draw(a->g, r);
    double work = a->upd + now_seconds() - t0;
    if (a->max_frames > 0 && a->nwork <= a->max_frames) {
        a->work[a->nwork++] = work;
    }
    // two seconds at a time, so the card reads steadily and its worst is a recent worst
    a->frame_sum += work;
    a->frame_max = fmax(a->frame_max, work);
    if (++a->frame_n == 120) {
        snprintf(a->frame_text, sizeof a->frame_text, "frame %.1f ms  worst %.1f", a->frame_sum / 120 * 1e3,
                 a->frame_max * 1e3);
        a->frame_sum = a->frame_max = 0;
        a->frame_n = 0;
    }
    const Image *img = r->Img;
    a->last = r->Img;
    a->tex[TEX_GAME] = img;
    a->dirty[TEX_GAME] = true;

    // cards go on their own layer at the normal view's scale, so their text keeps its size when the view widens
    float begin = a->begin_wait ? 1 : (float)a->begin_t / (float)BEGIN_FADE;
    image_clear(a->ui, premul((Color){0x2e, 0x26, 0x32, 255}, 0.35f * begin)); // the world dimmed behind the card
    char buf[2048];
    const char *lines[16];
    int left = UI_MARGIN + a->ui_inset[IN_LEFT], top = UI_MARGIN + a->ui_inset[IN_TOP];
    int low = 8 + a->ui_inset[IN_BOTTOM];
    if (a->help && a->touch_seen) {
        const char *rows[T_ROWS], *vals[T_ROWS];
        int acts[T_ROWS];
        int n = touch_rows(a, rows, vals, acts);
        touch_menu(a->ui, touch_card(a, rows, n), rows, vals, n);
    }
    if (a->help && !a->touch_seen) {
        card(a->ui, hint, 5, left, top, 14, 1);
    } else if (a->hud) {
        int n = split_lines(game_Game_Status(a->g), buf, sizeof buf, lines);
        if (a->version[0] && n < 15) {
            lines[n++] = a->version;
            if (a->frame_text[0]) {
                lines[n++] = a->frame_text; // of the 16.7 ms a 60 fps frame has; how a phone is really doing
            }
            if (a->sound_text[0] && n < 16) {
                lines[n++] = a->sound_text;
            }
        }
        card_dim(a->ui, lines, n, left, top, 14, 1, imin(n, 3)); // the seed and what follows are for bug reports
    } else if (a->hint_t > 0 && !a->help && !a->begin_wait) {
        float alpha = fminf(1, (float)a->hint_t / 60);
        if (a->touch_seen) {
            card(a->ui, touch_hint, 3, left, top, 14, alpha);
        } else {
            card(a->ui, hint, 5, left, top, 14, alpha);
        }
    }
    if (begin > 0) {
        int uw = rect_dx(a->ui->rect), mk = a->fill ? 4 : 3;
        int y = rect_dy(a->ui->rect) * 18 / 100; // the top fifth: the walker, who stands in the middle, stays in view
        wordmark(a->ui, (uw - WORDMARK_W * mk) / 2, y, mk, begin);
        const char *tag = "an endless, calm walk";
        int ty = y + WORDMARK_H * mk + 6;
        card(a->ui, &tag, 1, (uw - card_w(&tag, 1)) / 2, ty, 14, begin); // on a card: readable over any trees
        const char *prompt = a->fill || a->touch_seen ? "tap to begin" : "click or press a key";
        card(a->ui, &prompt, 1, (uw - card_w(&prompt, 1)) / 2, rect_dy(a->ui->rect) * 74 / 100, 14, begin);
    }
    if (a->touch_seen) {
        const Color cream = {0xfa, 0xec, 0xcc, 0xff};
        Rect b = help_button(a);
        framed(a->ui, b, 1);
        text(a->ui, "?", b.min.x + (BUTTON - FONT_ADVANCE) / 2, b.min.y + (BUTTON - 14) / 2 + 1, cream);
        for (int dir = -1; dir <= 1 && !a->help; dir += 2) { // on a narrow screen the open card reaches over them
            Rect t = turn_button(a, dir);
            framed(a->ui, t, 1);
            chevron(a->ui, (t.min.x + t.max.x) / 2, (t.min.y + t.max.y) / 2, dir, cream);
        }
    }
    if (a->g->yaw != 0 && !a->begin_wait &&
        !(a->help && a->touch_seen)) { // facing north the land needs no compass; turned, it says which way is
        int x0 = UI_MARGIN + a->ui_inset[IN_LEFT], y1 = rect_dy(a->ui->rect) - 8 - a->ui_inset[IN_BOTTOM];
        if (a->touch_seen) {
            y1 = turn_button(a, -1).min.y - 4; // above the turn buttons
        }
        double nx, ny;
        game_Game_North(a->g, &nx, &ny);
        compass(a->ui, rect(x0, y1 - COMPASS, x0 + COMPASS, y1), nx, ny);
    }
    const char *note = game_Game_Note(a->g);
    const char *prompt = game_Game_Prompt(a->g);
    Rect at;
    const char *action = touch_action(a, &at);
    Rect lat;
    const char *look = look_button(a, &lat);
    if (look && (a->touch_seen || game_Game_Look(a->g) == 2)) {
        card(a->ui, &look, 1, lat.min.x, lat.min.y, BUTTON - 6, 1);
    }
    bool said = look && game_Game_Look(a->g) == 2; // looking up, the button says all there is to say
    if (a->begin_wait) {
        // the title has the screen to itself; what E does here can wait for the first key
    } else if (note[0]) {
        app_card(a->ui, &note, 1, low + (look ? BUTTON + 4 : 0), true, 1);
    } else if (action && !said) {
        card(a->ui, &action, 1, at.min.x, at.min.y, BUTTON - 6, 1);
    } else if (prompt[0] && !said) {
        // still says what E would do here, without shouting at someone just watching
        app_card(a->ui, &prompt, 1, low, true, a->g->Wandering ? 0.55f : 1.0f);
    }
    const char *sign[2];
    int nsign = note[0] || a->begin_wait ? 0 : game_Game_Sign(a->g, sign);
    if (nsign > 0) {
        // above whatever E would do here, so a seat beside the post never hides what the post says
        int up = action ? BUTTON + 4 : prompt[0] ? 24 : 0;
        app_card(a->ui, sign, nsign, low + up, true, a->g->Wandering ? 0.55f : 1.0f);
    }
    speak_cards(a, note, said ? look : action ? action : prompt, sign, nsign);
    a->tex[TEX_UI] = a->ui;
    a->dirty[TEX_UI] = true;
    if (shooting) {
        Image *shot = app_compose_shot(img, a->ui);
        if (!app_write_png(shot, a->shot)) {
            fprintf(stderr, "could not write %s\n", a->shot);
        }
        image_free(shot);
    }

    int iw = rect_dx(img->rect), ih = rect_dy(img->rect);
    a->fit = pt((sw - iw * k) / 2, (sh - ih * k) / 2);
    a->fit_k = k;
    a->fit_size = pt(iw, ih);
    int bk = a->base_k;
    a->ndraws = 0;
    a->draws[a->ndraws++] = (AppDraw){TEX_GAME, a->fit.x, a->fit.y, k, 1};
    if (a->fade > 0 && a->prev) {
        a->draws[a->ndraws++] =
            (AppDraw){TEX_PREV, a->prev_at.x, a->prev_at.y, a->prev_k, (float)a->fade / (float)FADE_FRAMES};
        a->fade--;
    }
    a->ui_at = pt((sw - rect_dx(a->ui->rect) * bk) / 2, (sh - rect_dy(a->ui->rect) * bk) / 2);
    a->ui_k = bk;
    a->draws[a->ndraws++] = (AppDraw){TEX_UI, a->ui_at.x, a->ui_at.y, bk, 1};
    int cx, cy;
    if (game_Game_Cursor(a->g, &cx, &cy)) {
        // the cursor last of all, above the cards and the dissolve, at the normal view's pixel size
        a->draws[a->ndraws++] = (AppDraw){TEX_CURSOR, a->fit.x + cx * a->fit_k, a->fit.y + cy * a->fit_k, bk, 1};
    }
}

const Image *app_texture(App *a, int tex, bool *dirty) {
    dirty[0] = a->dirty[tex];
    a->dirty[tex] = false; // uploading is the one read that consumes the flag
    return a->tex[tex];
}

int app_draws(const App *a, const AppDraw **draws) {
    draws[0] = a->draws;
    return a->ndraws;
}

bool app_cursor_hidden(const App *a) { return a->cursor_hidden; }

bool app_turning(const App *a) { return a->g->spinT > 0; }

void app_set_sound_note(App *a, const char *note) { snprintf(a->sound_text, sizeof a->sound_text, "%s", note); }

void app_set_version(App *a, const char *version) { snprintf(a->version, sizeof a->version, "build %s", version); }

void app_set_begin(App *a) { a->begin_wait = true; }

bool app_watching(const App *a) { return !a->begin_wait && (a->g->Up || a->g->Wandering); }

void app_set_view(App *a, bool fill, int top, int right, int bottom, int left) {
    a->fill = fill;
    a->inset[IN_TOP] = top;
    a->inset[IN_RIGHT] = right;
    a->inset[IN_BOTTOM] = bottom;
    a->inset[IN_LEFT] = left;
}

void app_set_fullscreen(App *a, bool supported, bool on) {
    a->fs_supported = supported;
    a->fs_on = on;
}

bool app_take_fullscreen_toggle(App *a) {
    bool t = a->fullscreen_toggle;
    a->fullscreen_toggle = false;
    return t;
}
