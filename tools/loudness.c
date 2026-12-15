// Plays each layer of the soundscape alone and prints how loud it is, so the mix can be balanced by numbers first.
#include <math.h>
#include <stdio.h>

#include "sound.h"

enum { win = 441 }; // 10 ms

// sparse sounds (an owl, a footstep) would read as near silence averaged over the run, so only windows that sound count
static void solo(int gain, SoundParams p, double secs, int g, int call, double *active, double *peak) {
    SoundSynth *s = sound_New(5);
    for (int i = 0; i < sound_GCount; i++) {
        s->Gain[i] = i == gain;
    }
    s->MusicOff = gain != sound_GMusic;
    s->cur = p;
    sound_Synth_Set(s, p);
    float buf[2 * win];
    double sum = 0, pk = 0;
    long n = 0;
    for (int w = 0; w < (int)(secs * 100); w++) {
        if (g >= 0 && w % 37 == 0) {
            sound_Synth_Step(s, (SoundGround)g);
        }
        if (call >= 0 && w % 200 == 0) {
            sound_Synth_Call(s, (SoundCall){(uint8_t)call, 0.5, 1}); // at its nearest: the loudest it can be
        }
        sound_Synth_ReadF32(s, buf, win);
        double e = 0;
        for (int i = 0; i < 2 * win; i++) {
            e += (double)buf[i] * (double)buf[i];
            pk = fmax(pk, fabs((double)buf[i]));
        }
        if (e / (2 * win) > 1e-6) {
            sum += e;
            n += 2 * win;
        }
    }
    active[0] = n ? 10 * log10(sum / (double)n) : -(double)INFINITY;
    peak[0] = 20 * log10(fmax(pk, 1e-9));
    sound_Synth_free(s);
}

// wet renders the same footsteps and calls in the woods and in the open; with one seed the difference is the echo alone
static void woodsEcho(double secs, double *active, double *peak) {
    SoundSynth *s[2] = {sound_New(5), sound_New(5)};
    for (int k = 0; k < 2; k++) {
        s[k]->MusicOff = true;
        s[k]->cur = (SoundParams){.Wood = k};
        sound_Synth_Set(s[k], s[k]->cur);
    }
    float buf[2][2 * win];
    double sum = 0, pk = 0;
    long n = 0;
    for (int w = 0; w < (int)(secs * 100); w++) {
        for (int k = 0; k < 2; k++) {
            if (w % 37 == 0) {
                sound_Synth_Step(s[k], sound_Path);
            }
            if (w % 200 == 0) {
                sound_Synth_Call(s[k], (SoundCall){sound_Snort, 0.5, 1});
            }
            sound_Synth_ReadF32(s[k], buf[k], win);
        }
        double e = 0;
        for (int i = 0; i < 2 * win; i++) {
            double d = (double)buf[1][i] - (double)buf[0][i];
            e += d * d;
            pk = fmax(pk, fabs(d));
        }
        if (e / (2 * win) > 1e-6) {
            sum += e;
            n += 2 * win;
        }
    }
    active[0] = n ? 10 * log10(sum / (double)n) : -(double)INFINITY;
    peak[0] = 20 * log10(fmax(pk, 1e-9));
    sound_Synth_free(s[0]);
    sound_Synth_free(s[1]);
}

int main(void) {
    SoundParams day = {.Wind = 0.3}, night = {.Night = 1}, wet = {.Rain = 0.6}, near = {.Falls = 1, .Fire = 1};
    struct {
        int gain;
        SoundParams p;
        double secs;
    } layers[] = {
        {sound_GWind, day, 10},   {sound_GRain, wet, 10},           {sound_GDrops, wet, 30},  {sound_GBirds, {0}, 60},
        {sound_GOwl, night, 240}, {sound_GCrickets, night, 10},     {sound_GFalls, near, 10}, {sound_GFire, near, 60},
        {sound_GMusic, {0}, 60},  {sound_GChorus, {.Dawn = 1}, 60},
    };
    printf("%-12s %9s %9s   (dBFS; loudness while it sounds)\n", "layer", "loudness", "peak");
    for (size_t i = 0; i < sizeof layers / sizeof layers[0]; i++) {
        double a, pk;
        solo(layers[i].gain, layers[i].p, layers[i].secs, -1, -1, &a, &pk);
        printf("%-12s %9.1f %9.1f\n", sound_GainNames[layers[i].gain], a, pk);
    }
    for (int g = 0; g <= sound_Stone; g++) {
        double a, pk;
        solo(sound_GStep + g, (SoundParams){0}, 10, g, -1, &a, &pk);
        printf("%-12s %9.1f %9.1f\n", sound_GainNames[sound_GStep + g], a, pk);
    }
    double ea, ep;
    woodsEcho(20, &ea, &ep);
    printf("%-12s %9.1f %9.1f   (steps and snorts, woods minus open)\n", sound_GainNames[sound_GReverb], ea, ep);
    for (int k = sound_Bark; k < sound_NCalls; k++) {
        double a, pk;
        solo(sound_GCall + k - sound_Bark, (SoundParams){0}, 10, -1, k, &a, &pk);
        printf("%-12s %9.1f %9.1f\n", sound_GainNames[sound_GCall + k - sound_Bark], a, pk);
    }
    return 0;
}
