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
        {"calm day", {.Wind = 0.1}, 0.01, 0.12},
        {"windy", {.Wind = 1}, 0.05, 0.35},
        {"rain", {.Wind = 0.3, .Rain = 1}, 0.03, 0.35},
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

// test_music_never_rests: songs follow one another with sound in every bar, and each is reached in turn.
static void test_music_never_rests(void) {
    SoundSynth *s = sound_New(3);
    bool seen[sound_NSongs] = {0};
    int silent = 0;
    for (int bar = 0; bar < 60; bar++) {
        if (s->playBars > 3) {
            s->playBars = 3; // hurry the songs round
        }
        double r, pk;
        rms(s, 3, &r, &pk);
        int live = 0;
        for (int i = 0; i < sound_Notes; i++) {
            live += s->notes[i].live;
        }
        silent += live == 0;
        seen[s->song] = true;
        CHECK(pk <= 0.6, "song %s peaked %.3f", sound_SongNames[s->song], pk);
    }
    CHECK(silent == 0, "%d bars had no music", silent);
    for (int i = 0; i < sound_NSongs; i++) {
        CHECK(seen[i], "song %s never played", sound_SongNames[i]);
    }
    sound_Synth_free(s);
}

// test_songs_chosen: a song the player picks starts within a bar, stays, and is heard over the bed.
static void test_songs_chosen(void) {
    SoundSynth *bare = sound_New(3);
    bare->MusicOff = true;
    double rb, pkb;
    rms(bare, 20, &rb, &pkb);
    for (int k = 0; k < sound_NSongs; k++) {
        SoundSynth *s = sound_New(3);
        s->Song = k;
        s->playBars = 2;
        double r, pk;
        rms(s, 20, &r, &pk);
        fprintf(stderr, "  %-7s rms %.3f peak %.3f (bare %.3f)\n", sound_SongNames[k], r, pk, rb);
        CHECK(s->song == k && r >= rb * 1.3 && pk <= 0.6, "song %s: playing %d, rms %.3f", sound_SongNames[k], s->song,
              r);
        sound_Synth_free(s);
    }
    sound_Synth_free(bare);
}

// test_music_back_on: a minute of "no music" then music again comes in on a beat, not every missed beat at once
static void test_music_back_on(void) {
    SoundSynth *s = sound_New(3);
    double r, pk;
    rms(s, 2, &r, &pk);
    s->MusicOff = true;
    rms(s, 60, &r, &pk);
    s->MusicOff = false;
    rms(s, 0.05, &r, &pk);
    int live = 0;
    for (int i = 0; i < sound_Notes; i++) {
        live += s->notes[i].live;
    }
    CHECK(live < 12, "music back on should not sound every missed note at once: %d live", live);
    sound_Synth_free(s);
}

static void test_seeds_differ(void) {
    SoundSynth *a = sound_New(2), *b = sound_New(3);
    CHECK(a->rng != b->rng, "neighbouring seeds should not share their music");
    sound_Synth_free(a);
    sound_Synth_free(b);
}

// test_music_follows_the_world: night music is quieter and sparer; snow silences the crickets.
static void test_music_follows_the_world(void) {
    double m[2];
    for (int night = 0; night < 2; night++) {
        SoundSynth *s = sound_New(5), *bare = sound_New(5);
        bare->MusicOff = true;
        SoundParams p = {.Night = night};
        s->cur = bare->cur = p;
        sound_Synth_Set(s, p);
        sound_Synth_Set(bare, p);
        double r, pk, rb, pkb;
        rms(s, 30, &r, &pk);
        rms(bare, 30, &rb, &pkb);
        m[night] = sqrt(fmax(0, r * r - rb * rb)); // the music's own share of the loudness
        sound_Synth_free(s);
        sound_Synth_free(bare);
    }
    fprintf(stderr, "  music by day %.3f, at night %.3f\n", m[0], m[1]);
    CHECK(m[1] < m[0] * 0.8, "night music should be softer: %.3f against %.3f", m[1], m[0]);
    double c[2];
    for (int cold = 0; cold < 2; cold++) {
        SoundSynth *s = sound_New(5);
        s->MusicOff = true;
        SoundParams p = {.Night = 1, .Cold = cold};
        s->cur = p;
        sound_Synth_Set(s, p);
        double pk;
        rms(s, 20, &c[cold], &pk);
        sound_Synth_free(s);
    }
    CHECK(c[1] < c[0] * 0.8, "no crickets in the snow: %.3f against %.3f", c[1], c[0]);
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

// test_canyon_wren: by a canyon wall by day the wren's song joins the birds, softly; with no wall the sound is
// unchanged.
static void test_canyon_wren(void) {
    enum { N = 60 * sound_Rate };
    static float out[2][N * 2];
    for (int k = 0; k < 2; k++) {
        SoundSynth *s = sound_New(5);
        s->MusicOff = true;
        sound_Synth_Set(s, (SoundParams){.Wall = k});
        sound_Synth_ReadF32(s, out[k], N);
        sound_Synth_free(s);
    }
    double diff = 0, peak = 0;
    for (int i = 0; i < N * 2; i++) {
        diff = fmax(diff, fabs((double)out[1][i] - (double)out[0][i]));
        peak = fmax(peak, fabs((double)out[1][i]));
    }
    fprintf(stderr, "  wren adds up to %.3f, peak %.3f\n", diff, peak);
    CHECK(diff > 0.02 && peak <= 0.6, "a canyon wall should bring a soft wren song");
}

// solo renders one gain row alone for secs after queueing a call, and reports its rms and peak.
static void solo(int kind, int gain, double secs, double *r, double *pk) {
    SoundSynth *s = sound_New(3);
    for (int i = 0; i < sound_GCount; i++) {
        s->Gain[i] = i == gain;
    }
    s->MusicOff = true;
    sound_Synth_Call(s, (SoundCall){(uint8_t)kind, 0.5, 1});
    rms(s, secs, r, pk);
    sound_Synth_free(s);
}

// each call sounds, on its own gain row, softly: none may stand out over the bed like a hit
static void test_calls(void) {
    for (int k = sound_Bark; k < sound_NCalls; k++) {
        double r, pk;
        solo(k, sound_GCall + k - sound_Bark, 1.5, &r, &pk);
        fprintf(stderr, "  %-6s rms %.4f peak %.3f\n", sound_GainNames[sound_GCall + k - sound_Bark], r, pk);
        CHECK(r > 0.001 && pk <= 0.35, "%s: rms %.4f peak %.3f", sound_GainNames[sound_GCall + k - sound_Bark], r, pk);
        if (k >= sound_Snort && k != sound_Quack && k != sound_Yip) { // the one-shots: sit, boat, sky, snort, croak
            for (int i = 0; i < 20; i++) {
                SoundSynth *s = sound_New((uint64_t)i);
                sound_Synth_Call(s, (SoundCall){(uint8_t)k, 0.5, 1});
                float out[2];
                sound_Synth_ReadF32(s, out, 1);
                CHECK(s->voices.len == 1 && s->voices.data[0].notes == 1, "%s should sound once",
                      sound_GainNames[sound_GCall + k - sound_Bark]);
                sound_Synth_free(s);
            }
        }
    }
    double r, pk;
    solo(sound_NCalls, sound_GStep + sound_Stone, 0.5, &r, &pk);
    CHECK(r == 0, "an unknown call should be dropped, not played as a clack");
}

// hf renders birds alone for a minute and returns their loudness and how bright they are: the energy of the change
// between samples, which a lowpass takes away first.
static void hf(SoundParams p, double *loud, double *bright) {
    enum { N = 60 * sound_Rate };
    static float out[N * 2];
    SoundSynth *s = sound_New(5);
    for (int i = 0; i < sound_GCount; i++) {
        s->Gain[i] = i == sound_GBirds;
    }
    s->MusicOff = true;
    s->cur = p;
    sound_Synth_Set(s, p);
    sound_Synth_ReadF32(s, out, N);
    double e = 0, d = 0;
    for (int i = 2; i < N * 2; i++) {
        e += (double)out[i] * (double)out[i];
        d += ((double)out[i] - (double)out[i - 2]) * ((double)out[i] - (double)out[i - 2]);
    }
    *loud = e;
    *bright = d;
    sound_Synth_free(s);
}

// mist muffles the birds: their highs go first, and they are quieter but still there
static void test_fog_muffles(void) {
    double clear, fog, bc, bf;
    hf((SoundParams){0}, &clear, &bc);
    hf((SoundParams){.Fog = 1}, &fog, &bf);
    fprintf(stderr, "  fog: loudness %.2fx, high-frequency energy %.2fx\n", fog / clear, bf / bc);
    CHECK(fog < clear * 0.6 && fog > clear * 0.02 && bf < bc * 0.3,
          "fog should muffle, not silence: loud %.2fx bright %.2fx", fog / clear, bf / bc);
}

// in the woods a snort rings on a little after it ends; in the open it stops dead
static void test_woods_echo(void) {
    double tail[2];
    for (int w = 0; w < 2; w++) {
        SoundSynth *s = sound_New(3);
        for (int i = 0; i < sound_GCount; i++) {
            s->Gain[i] = i == sound_GCall + sound_Snort - sound_Bark || i == sound_GReverb;
        }
        s->MusicOff = true;
        s->cur = (SoundParams){.Wood = w};
        sound_Synth_Set(s, s->cur);
        sound_Synth_Call(s, (SoundCall){sound_Snort, 0.5, 1});
        double r, pk;
        rms(s, 0.3, &r, &pk); // the snort itself
        rms(s, 0.15, &tail[w], &pk);
        sound_Synth_free(s);
    }
    fprintf(stderr, "  tail in the open %.5f, in the woods %.5f\n", tail[0], tail[1]);
    CHECK(tail[0] == 0 && tail[1] > 0.0002 && tail[1] < 0.02, "woods echo: open %.5f woods %.5f", tail[0], tail[1]);
}

// a place keeps its birds: coming back to it brings the same songs, and the next place has others
static void test_birds_keep_their_songs(void) {
    int same = 0, differ = 0;
    for (int who = 0; who < 8; who++) {
        soundVoice a = sound_Resident(77, who), b = sound_Resident(77, who), c = sound_Resident(78, who);
        same += a.f0 == b.f0 && a.song == b.song && a.notes == b.notes && a.dur == b.dur && a.pan == b.pan;
        differ += a.f0 != c.f0;
    }
    CHECK(same == 8 && differ == 8, "same place %d of 8 alike, next place %d of 8 different", same, differ);
    // a whistler's later notes come from its own dice too, so a phrase repeats exactly
    double f[2][4];
    for (int k = 0; k < 2; k++) {
        SoundSynth *s = sound_New((uint64_t)k + 1); // different synth dice: only the bird's own may matter
        for (int who = 0;; who++) {
            soundVoice v = sound_Resident(5, who);
            if (v.song == 2 && v.notes >= 3) {
                vec_push(&s->voices, v);
                break;
            }
        }
        for (int n = 0; n < 3; n++) {
            while (s->voices.len > 0 && s->voices.data[0].t >= 0) {
                float out[2];
                sound_Synth_ReadF32(s, out, 1);
            }
            f[k][n] = s->voices.len > 0 ? s->voices.data[0].f0 : 0;
            while (s->voices.len > 0 && s->voices.data[0].t < 0) {
                float out[2];
                sound_Synth_ReadF32(s, out, 1);
            }
        }
        sound_Synth_free(s);
    }
    CHECK(f[0][1] > 0 && f[0][1] == f[1][1] && f[0][2] == f[1][2], "a whistler's phrase should repeat: %.0f %.0f",
          f[0][1], f[1][1]);
}

// the dawn chorus: birds before first light, and more of them than by day
static void test_dawn_chorus(void) {
    double e[3];
    const SoundParams ps[3] = {{.Night = 0.6}, {.Night = 0.6, .Dawn = 1}, {.Dawn = 0}};
    for (int k = 0; k < 3; k++) {
        SoundSynth *s = sound_New(5);
        for (int i = 0; i < sound_GCount; i++) {
            s->Gain[i] = i == sound_GBirds || i == sound_GChorus;
        }
        s->MusicOff = true;
        s->cur = ps[k];
        sound_Synth_Set(s, ps[k]);
        double pk;
        rms(s, 60, &e[k], &pk);
        CHECK(pk <= 0.6, "the chorus should not crowd toward clipping: peak %.3f", pk);
        sound_Synth_free(s);
    }
    fprintf(stderr, "  birds before dawn %.4f, dawn chorus %.4f, day %.4f\n", e[0], e[1], e[2]);
    CHECK(e[0] == 0 && e[1] > e[2] * 1.4, "chorus: pre-dawn %.4f, chorus %.4f, day %.4f", e[0], e[1], e[2]);
}

// ReadF32 must be the same stream as Read, so the raylib path inherits the byte-exact golden.
static void test_read_f32_matches_read(void) {
    SoundSynth *a = sound_New(11), *b = sound_New(11);
    SoundParams p = {.Wind = 0.4, .Rain = 0.5, .Fire = 0.5};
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
    RUN(test_music_never_rests);
    RUN(test_songs_chosen);
    RUN(test_music_back_on);
    RUN(test_seeds_differ);
    RUN(test_music_follows_the_world);
    RUN(test_oar_audible);
    RUN(test_canyon_wren);
    RUN(test_read_f32_matches_read);
    RUN(test_calls);
    RUN(test_fog_muffles);
    RUN(test_woods_echo);
    RUN(test_birds_keep_their_songs);
    RUN(test_dawn_chorus);
    return TEST_END();
}
