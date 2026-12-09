// Headless twin of `prowalk -frames N -shot f.png`: same app code, no window, so shots compare in CI and scripts.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "app.h"

static bool parse_u64(const char *s, uint64_t *out) {
    char *end;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno != 0 || end == s || end[0] != 0) {
        return false;
    }
    out[0] = v;
    return true;
}

int main(int argc, char **argv) {
    if (argc != 4) {
        fputs("usage: shot SEED FRAMES OUT.png\n", stderr);
        return 2;
    }
    uint64_t seed, nframes;
    if (!parse_u64(argv[1], &seed) || !parse_u64(argv[2], &nframes) || nframes == 0 || nframes > 1000000) {
        fputs("shot: SEED and FRAMES must be positive integers\n", stderr);
        return 2;
    }
    int frames = (int)nframes;
    Game *g = game_New(seed);
    SoundSynth *synth = sound_New(seed);
    App *a = app_new(g, synth, frames, argv[3], NULL, false);
    game_Game_Warm(g, APP_W * 2, APP_H * 2);
    // the Go build's default window is 3x at device scale 2, so draw for that screen
    AppInput in = {.cx = -100000, .cy = -100000}; // no mouse over the window, as in an unattended Go run
    while (app_update(a, &in)) {
        app_draw(a, APP_W * 6, APP_H * 6);
    }
    app_free(a);
    return 0;
}
