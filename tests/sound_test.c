#include "sound.h"
#include "test.h"

// wind is smooth and a footstep is gritty, so the sharpest jump between samples tells a step from the bed
static double edge;

// rms renders a few seconds and reports loudness and peak, so layers stay balanced and never clip.
static void rms(SoundSynth *s, double secs, double *ro, double *pko) {
    int n = (int)(secs * sound_Rate) * 8;
    uint8_t *buf = xmalloc((size_t)n);
    sound_Synth_Read(s, buf, n);
    double sum = 0, peak = 0, prev = 0;
    edge = 0;
    for (int i = 0; i < n; i += 4) {
        uint32_t b =
            (uint32_t)buf[i] | (uint32_t)buf[i + 1] << 8 | (uint32_t)buf[i + 2] << 16 | (uint32_t)buf[i + 3] << 24;
        float f;
        memcpy(&f, &b, sizeof f);
        double v = (double)f;
        sum += v * v;
        peak = fmax(peak, fabs(v));
        if (i % 8 == 0) {
            edge = i > 0 ? fmax(edge, fabs(v - prev)) : 0;
            prev = v;
        }
    }
    free(buf);
    ro[0] = sqrt(sum / (double)(n / 4));
    pko[0] = peak;
}

static void test_levels(void) {
    const struct {
        const char *name;
        SoundParams p;
        double lo, hi;
    } cases[] = {
        {"calm day", {.Wind = 0.1}, 0.01, 0.12},        {"windy", {.Wind = 1}, 0.05, 0.35},
        {"rain", {.Wind = 0.3, .Rain = 1}, 0.03, 0.35}, {"river", {.Wind = 0.1, .Water = 1}, 0.03, 0.3},
        {"night", {.Night = 1}, 0.005, 0.12},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        SoundSynth *s = sound_New(3);
        sound_Synth_Set(s, cases[i].p);
        s->cur = cases[i].p;
        double r, pk;
        rms(s, 4, &r, &pk);
        fprintf(stderr, "  %-9s rms %.3f peak %.3f\n", cases[i].name, r, pk);
        CHECK(r >= cases[i].lo && r <= cases[i].hi && pk <= 0.95, "%s out of range", cases[i].name);
        sound_Synth_free(s);
    }
    SoundSynth *s = sound_New(3);
    sound_Synth_Set(s, (SoundParams){.Wind = 0.15}); // a calm day, the quietest bed in play
    s->MusicOff = true;
    s->cur = (SoundParams){.Wind = 0.15};
    double quiet, r, pk;
    rms(s, 0.3, &r, &quiet);
    double smooth = edge;
    const SoundGround grounds[] = {sound_Grass,  sound_Path,  sound_Sand, sound_Splash,
                                   sound_Crunch, sound_Plank, sound_Stone};
    for (size_t i = 0; i < sizeof grounds / sizeof grounds[0]; i++) {
        sound_Synth_Step(s, grounds[i]);
        rms(s, 0.3, &r, &pk);
        fprintf(stderr, "  step %d rms %.3f peak %.3f grit %.1fx\n", grounds[i], r, pk, edge / smooth);
        // a step is heard as grit on the smooth bed (silent steps measure under 5x), never as a hit
        CHECK(edge >= smooth * 10 && pk <= quiet * 3, "footstep %d peak %.3f against bed %.3f", grounds[i], pk, quiet);
    }
    sound_Synth_free(s);
}

// music must be there under a calm day across many chord changes, and never push the mix toward clipping.
static void test_music_plays(void) {
    SoundSynth *with = sound_New(3), *bare = sound_New(3);
    bare->MusicOff = true;
    double rw, rb, pk, pkb;
    rms(with, 30, &rw, &pk);
    rms(bare, 30, &rb, &pkb);
    fprintf(stderr, "  music rms %.3f peak %.3f (bare %.3f)\n", rw, pk, rb);
    CHECK(rw >= rb * 1.5 && pk <= 0.6, "music should be audible over the bed and well short of clipping");
    sound_Synth_free(with);
    sound_Synth_free(bare);
}

static void test_oar_audible(void) {
    SoundSynth *s = sound_New(3);
    s->MusicOff = true;
    double quiet, r, pk;
    rms(s, 0.5, &quiet, &pk);
    sound_Synth_Step(s, sound_Oar);
    rms(s, 0.5, &r, &pk);
    fprintf(stderr, "  oar rms %.3f peak %.3f (quiet %.3f)\n", r, pk, quiet);
    CHECK(r >= quiet * 1.3 && pk <= 0.6, "oar stroke should be soft but audible");
    sound_Synth_free(s);
}

// ReadF32 must be the same stream as Read, so the raylib path inherits the byte-exact golden.
static void test_read_f32_matches_read(void) {
    SoundSynth *a = sound_New(11), *b = sound_New(11);
    SoundParams p = {.Wind = 0.4, .Rain = 0.5, .Water = 0.6, .Fire = 0.5};
    sound_Synth_Set(a, p);
    sound_Synth_Set(b, p);
    sound_Synth_Step(a, sound_Path);
    sound_Synth_Step(b, sound_Path);
    enum { N = 20000 };
    static uint8_t bytes[N * 8];
    static float fl[N * 2];
    CHECK(sound_Synth_Read(a, bytes, N * 8 + 5) == N * 8, "partial frames are not written");
    sound_Synth_ReadF32(b, fl, N);
    uint8_t want[N * 8];
    for (int i = 0; i < N * 2; i++) {
        uint32_t u;
        memcpy(&u, &fl[i], sizeof u);
        for (int j = 0; j < 4; j++) {
            want[i * 4 + j] = (uint8_t)(u >> (8 * j));
        }
    }
    CHECK(memcmp(bytes, want, sizeof want) == 0, "ReadF32 diverges from Read");
    sound_Synth_free(a);
    sound_Synth_free(b);
}

typedef struct {
    char op; // 's' set, 't' step, 'm' mute, 'r' read bytes
    SoundParams p;
    SoundGround g;
    bool mute;
    int bytes;
} Op;

#define SECS(s) ((Op){.op = 'r', .bytes = (int)((s) * sound_Rate) * 8})
#define SET(...) ((Op){.op = 's', .p = {__VA_ARGS__}})
#define STEP(gr) ((Op){.op = 't', .g = (gr)})
#define MUTE(m) ((Op){.op = 'm', .mute = (m)})

int main(void) {
    RUN(test_levels);
    RUN(test_music_plays);
    RUN(test_oar_audible);
    RUN(test_read_f32_matches_read);
    return TEST_END();
}
