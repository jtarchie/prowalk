#include "sound.h"
#include "test.h"

// rms renders a few seconds and reports loudness and peak, so layers stay balanced and never clip.
static void rms(SoundSynth *s, double secs, double *ro, double *pko) {
    int n = (int)(secs * sound_Rate) * 8;
    uint8_t *buf = xmalloc((size_t)n);
    sound_Synth_Read(s, buf, n);
    double sum = 0, peak = 0;
    for (int i = 0; i < n; i += 4) {
        uint32_t b =
            (uint32_t)buf[i] | (uint32_t)buf[i + 1] << 8 | (uint32_t)buf[i + 2] << 16 | (uint32_t)buf[i + 3] << 24;
        float f;
        memcpy(&f, &b, sizeof f);
        double v = (double)f;
        sum += v * v;
        peak = fmax(peak, fabs(v));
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
    s->cur = (SoundParams){.Wind = 0.15};
    double quiet, r, pk;
    rms(s, 0.3, &r, &quiet);
    const SoundGround grounds[] = {sound_Grass, sound_Path, sound_Sand, sound_Splash, sound_Crunch};
    for (size_t i = 0; i < sizeof grounds / sizeof grounds[0]; i++) {
        sound_Synth_Step(s, grounds[i]);
        rms(s, 0.3, &r, &pk);
        fprintf(stderr, "  step %d rms %.3f peak %.3f\n", grounds[i], r, pk);
        // a step should poke just above the bed, not dominate it
        CHECK(pk >= quiet * 1.05 && pk <= quiet * 3, "footstep %d peak %.3f against bed %.3f", grounds[i], pk, quiet);
    }
    sound_Synth_free(s);
}

static void test_oar_audible(void) {
    SoundSynth *s = sound_New(3);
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

// Replays one case of go/sound/golden_test.go and compares every float32 sample, reporting how far any drift goes.
static void golden_case(const char *name, uint64_t seed, const Op *ops, int nops) {
    char path[64];
    snprintf(path, sizeof path, "sound/%s.f32", name);
    FILE *f = golden_open(path);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *want = xmalloc((size_t)size);
    CHECK(fread(want, 1, (size_t)size, f) == (size_t)size, "%s: short read", name);
    fclose(f);

    uint8_t *got = xmalloc((size_t)size + 8);
    long off = 0;
    SoundSynth *s = sound_New(seed);
    for (int i = 0; i < nops; i++) {
        switch (ops[i].op) {
        case 's':
            sound_Synth_Set(s, ops[i].p);
            break;
        case 't':
            sound_Synth_Step(s, ops[i].g);
            break;
        case 'm':
            s->Muted = ops[i].mute;
            break;
        default: {
            uint8_t *buf = xmalloc((size_t)ops[i].bytes);
            int n = sound_Synth_Read(s, buf, ops[i].bytes);
            if (off + n <= size) {
                memcpy(got + off, buf, (size_t)n);
            }
            off += n;
            free(buf);
            break;
        }
        }
    }
    sound_Synth_free(s);
    CHECK(off == size, "%s: %ld bytes, golden has %ld", name, off, size);
    long diff = 0;
    double maxd = 0;
    for (long i = 0; i + 4 <= size && i + 4 <= off; i += 4) {
        float a, b;
        memcpy(&a, got + i, 4);
        memcpy(&b, want + i, 4);
        // an unknown ground makes 0/0 in both; Go's exp keeps the NaN's sign bit and libm's doesn't, so NaN matches NaN
        if (memcmp(got + i, want + i, 4) != 0 && !(isnan(a) && isnan(b))) {
            diff++;
            maxd = fmax(maxd, fabs((double)a - (double)b));
        }
    }
    fprintf(stderr, "  %-6s %ld samples, %ld differ, max diff %g\n", name, size / 4, diff, maxd);
    // inaudible float drift is fine (optimisation levels fuse differently); 1e-6 is ~120 dB below full scale
    CHECK(maxd <= 1e-6, "%s: %ld samples differ, max %g", name, diff, maxd);
    free(want);
    free(got);
}

static void test_golden(void) {
    const Op calm[] = {SET(.Wind = 0.1), SECS(20)};
    const Op rain[] = {SET(.Wind = 0.3, .Rain = 1), SECS(4)};
    const Op wind[] = {SET(.Wind = 1), SECS(3)};
    const Op night[] = {SET(.Night = 1, .Fire = 0.8), SECS(45)};
    const Op water[] = {SET(.Wind = 0.2, .Water = 1, .WaterPan = -0.5, .Falls = 0.7, .FallsPan = 0.6, .Snow = 0.5),
                        SECS(4)};
    Op steps[1 + 7 * 3 + 4];
    int n = 0;
    steps[n++] = SET(.Wind = 0.15);
    const SoundGround gs[] = {sound_Grass, sound_Path, sound_Sand, sound_Splash, sound_Oar, sound_Crunch, 9};
    for (int i = 0; i < 7; i++) {
        steps[n++] = STEP(gs[i]);
        steps[n++] = (Op){.op = 'r', .bytes = 1001};
        steps[n++] = SECS(0.4);
    }
    steps[n++] = STEP(sound_Grass);
    steps[n++] = STEP(sound_Path);
    steps[n++] = STEP(sound_Crunch);
    steps[n++] = SECS(0.5);
    const Op muted[] = {SET(.Wind = 0.5, .Rain = 0.5), MUTE(true), STEP(sound_Splash), SECS(1), MUTE(false), SECS(1)};
    const Op change[] = {SET(.Wind = 0.1), SECS(2),         SET(.Night = 0.7, .Rain = 0.6, .Snow = 0.4),
                         SECS(3),          STEP(sound_Oar), SECS(1)};
#define CASE(nm, seed, ops) golden_case(nm, seed, ops, (int)(sizeof ops / sizeof ops[0]))
    CASE("calm", 1, calm);
    CASE("rain", 2, rain);
    CASE("wind", 7, wind);
    CASE("night", 3, night);
    CASE("water", 4, water);
    golden_case("steps", 5, steps, n);
    CASE("muted", 6, muted);
    CASE("change", 8, change);
#undef CASE
}

int main(void) {
    RUN(test_levels);
    RUN(test_oar_audible);
    RUN(test_read_f32_matches_read);
    RUN(test_golden);
    return TEST_END();
}
