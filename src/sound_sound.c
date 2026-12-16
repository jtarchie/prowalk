#include "sound.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { vStep, vDrop, vBird, vCall };

static const double dt = 1.0 / sound_Rate;

static double synth_rand(SoundSynth *s) {
    s->rng ^= s->rng << 13;
    s->rng ^= s->rng >> 7;
    s->rng ^= s->rng << 17;
    return (double)(s->rng >> 11) / (double)(1ULL << 53);
}

static double noise(SoundSynth *s) { return synth_rand(s) * 2 - 1; }

// osc is a sine by turns, not radians: the wrap keeps hours of play out of libm's slow big-argument path
static double osc(double turns) { return (double)sinf((float)(2 * M_PI * (turns - floor(turns)))); }

// rich is a sine with falling overtones: h near 1 is a reedy throat, near 0 a pure tone
static double rich(double turns, double h) {
    return osc(turns) + h * osc(2 * turns) + h * h * osc(3 * turns) + h * h * h * osc(4 * turns);
}

const char *const sound_GainNames[sound_GCount] = {
    "wind",       "rain",      "drops",     "birds",       "owl",    "crickets",  "falls",      "fire",
    "music",      "chorus",    "reverb",    "bark",        "huff",   "caw",       "snort",      "quack",
    "yip",        "croak",     "creak",     "knock",       "rustle", "board",     "ashore",     "swell",
    "step grass", "step path", "step sand", "step splash", "oar",    "step snow", "step plank", "step stone",
};

SoundSynth *sound_New(uint64_t seed) {
    SoundSynth *s = xcalloc(1, sizeof *s);
    for (int i = 0; i < sound_GCount; i++) {
        s->Gain[i] = 1;
    }
    s->mu = mutex_new();
    uint64_t z = seed * 0x9E3779B97F4A7C15ULL; // seed | 1 alone gave neighbouring seeds the same music
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    s->rng = (z ^ (z >> 31)) | 1;
    s->lead = 4;                                  // the melody starts mid-scale with room to wander either way
    s->playBars = 60 + (int)(synth_rand(s) * 30); // a walk opens with music
    s->Song = -1;
    s->drng = s->rng ^ 0xD1B54A32D192ED03ULL;
    for (int i = 0; i < 3; i++) {
        s->crickets[i].f = 3200 + synth_rand(s) * 600;
        s->crickets[i].base = 0.7 + synth_rand(s) * 0.6;
        s->crickets[i].period = s->crickets[i].base;
        s->crickets[i].off = synth_rand(s) * 2;
        s->crickets[i].ph = fmod(s->crickets[i].off, s->crickets[i].base);
    }
    return s;
}

void sound_Synth_free(SoundSynth *s) {
    if (!s) {
        return;
    }
    vec_free(&s->queued);
    vec_free(&s->calls);
    vec_free(&s->voices);
    mutex_free(s->mu);
    free(s);
}

// own is a bird's private dice: xorshift, as the synth's, but seeded by where it lives.
static double own(uint64_t *r) {
    *r ^= *r << 13;
    *r ^= *r >> 7;
    *r ^= *r << 17;
    return (double)(*r >> 11) / (double)(1ULL << 53);
}

// Resident picks one of three song shapes from the bird's place, so the chorus has a few distinct voices that stay put.
soundVoice sound_Resident(uint64_t place, int who) {
    uint64_t z = (place + (uint64_t)who + 1) * 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    uint64_t r = (z ^ (z >> 31)) | 1;
    double f = 2000 + own(&r) * 2200;
    soundVoice v = {.kind = vBird, .f0 = f, .gain = sound_GBirds};
    v.amp = 0.03 + 0.04 * own(&r);
    v.pan = own(&r); // it sings from its own tree
    v.song = (uint8_t)(own(&r) * 3);
    switch (v.song) {
    case 0: // chip-chip-chip: quick falling notes
        v.dur = 0.025 + own(&r) * 0.02;
        v.f1 = f * 0.6;
        v.notes = 3 + (int)(own(&r) * 6);
        v.gap = 0.04 + own(&r) * 0.05;
        break;
    case 1: // trill: one long warble
        v.dur = 0.4 + own(&r) * 0.5;
        v.f1 = f * (0.85 + own(&r) * 0.3);
        v.notes = 1;
        v.vib = 20 + own(&r) * 15;
        v.vd = 0.08 + own(&r) * 0.07;
        break;
    default: // whistle: a few slow sliding notes
        v.f0 = f * 0.6;
        v.dur = 0.12 + own(&r) * 0.15;
        v.f1 = v.f0 * (0.8 + own(&r) * 0.5);
        v.notes = 2 + (int)(own(&r) * 2);
        v.gap = 0.08 + own(&r) * 0.1;
        v.vib = 6;
        v.vd = 0.02;
        break;
    }
    v.own = r;
    return v;
}

static double boolF(bool b) { return b ? 1 : 0; }

void sound_Synth_Set(SoundSynth *s, SoundParams p) {
    mutex_lock(s->mu);
    s->want = p;
    mutex_unlock(s->mu);
}

void sound_Synth_Step(SoundSynth *s, SoundGround g) {
    mutex_lock(s->mu);
    vec_push(&s->queued, g);
    mutex_unlock(s->mu);
}

void sound_Synth_Call(SoundSynth *s, SoundCall c) {
    mutex_lock(s->mu);
    vec_push(&s->calls, c);
    mutex_unlock(s->mu);
}

// Go looks this up in a map literal, so an unknown ground gets the zero duration.
static double step_dur(SoundGround g) {
    switch (g) {
    case sound_Grass:
        return 0.07;
    case sound_Path:
        return 0.09;
    case sound_Sand:
        return 0.08;
    case sound_Splash:
        return 0.22;
    case sound_Oar:
        return 0.45;
    case sound_Crunch:
        return 0.13;
    case sound_Plank:
        return 0.18;
    case sound_Stone:
        return 0.06;
    default:
        return 0;
    }
}

static void voice_push(SoundSynth *s, soundVoice v) { vec_push(&s->voices, v); }

enum { nPad, nKeys, nLead, nBass, nSax, nKick, nBrush, nRide, nRim };

// 80 bpm, chosen so a full-pace footstep (18 px at 48 px/s) lands once per eighth
static const double eighthS = 0.375;

// soundSong drums are eighth-note bit patterns; every song keeps the footstep's 80 bpm, so only feel changes
typedef struct {
    int chords[6][5];
    int nChords;
    bool turnaround; // chords go round in order, as a jazz tune does, instead of by dice
    int scale[9];
    uint8_t lead; // nLead (electric piano) or nSax
    int leadUp;   // semitones the melody sits above the scale as written
    uint8_t kick, brush, ride, rim;
    uint8_t bass;    // 0 roots as lofi plays them, 1 a walking bass on the beats, 2 bossa root and fifth
    double swing;    // seconds the off-beats land late
    double leadOdds; // the chance of a melody note on any eighth
} soundSong;

const char *const sound_SongNames[sound_NSongs] = {"lofi", "jazz", "ballad", "bossa"};

static const soundSong songs[sound_NSongs] = {
    [sound_Lofi] = {.chords = {{45, 60, 64, 67, 71},  // Am9, all inside A minor so no change of chord jars
                               {41, 57, 60, 64, 67},  // Fmaj9
                               {38, 53, 57, 60, 64},  // Dm9
                               {48, 55, 59, 60, 64},  // Cmaj7
                               {40, 55, 59, 62, 64},  // Em7
                               {43, 57, 59, 62, 67}}, // Gadd9
                    .nChords = 6,
                    .scale = {57, 60, 62, 64, 67, 69, 72, 74, 76},
                    .lead = nLead,
                    .leadUp = 12,
                    .swing = 0.05,
                    .leadOdds = 0.28},
    [sound_Jazz] = {.chords = {{43, 58, 62, 65, 69},  // Gm9: a ii V I vi in F, smooth-jazz voicings
                               {36, 52, 58, 62, 69},  // C13
                               {41, 57, 60, 64, 67},  // Fmaj9
                               {38, 53, 57, 60, 64}}, // Dm9
                    .nChords = 4,
                    .turnaround = true,
                    .scale = {60, 62, 65, 67, 69, 72, 74, 77, 79},
                    .lead = nSax,
                    .kick = 0x21,
                    .brush = 0x44,
                    .ride = 0xDD, // ding, ding-a ding, ding-a
                    .bass = 1,
                    .swing = 0.08,
                    .leadOdds = 0.3},
    [sound_Ballad] = {.chords = {{39, 55, 58, 62, 65},  // Ebmaj9: a slow sax ballad
                                 {36, 51, 55, 58, 62},  // Cm9
                                 {44, 55, 60, 63, 67},  // Abmaj7
                                 {46, 56, 60, 63, 65}}, // Bb7sus
                      .nChords = 4,
                      .turnaround = true,
                      .scale = {55, 58, 60, 63, 65, 67, 70, 72, 75},
                      .lead = nSax,
                      .kick = 0x01,
                      .brush = 0x44,
                      .ride = 0x11,
                      .swing = 0.06,
                      .leadOdds = 0.22},
    [sound_Bossa] = {.chords = {{38, 54, 57, 61, 64},  // Dmaj9, straight eighths
                                {47, 57, 62, 66, 69},  // Bm7
                                {40, 55, 59, 62, 66},  // Em9
                                {45, 55, 61, 66, 71}}, // A13
                     .nChords = 4,
                     .turnaround = true,
                     .scale = {62, 64, 66, 69, 71, 74, 76, 78, 81},
                     .lead = nLead,
                     .kick = 0x99,
                     .rim = 0x49,  // the clave's three over the bar
                     .ride = 0xFF, // a shaker
                     .bass = 2,
                     .leadOdds = 0.26},
};

static void note_play(SoundSynth *s, uint8_t kind, int midi, double amp, double pan) {
    // how fast each instrument dies away, per second; a sax holds its breath until it is cut
    static const double fade[] = {1.6, 2.2, 3.2, 1.3, 0.4, 9, 6, 13, 45};
    for (int i = 0; i < sound_Notes; i++) {
        if (!s->notes[i].live) {
            s->notes[i] = (soundNote){.kind = kind,
                                      .live = true,
                                      .f = 440 * pow(2, (midi - 69) / 12.0),
                                      .amp = amp,
                                      .pan = pan,
                                      .dec = 1,
                                      .k = exp(-fade[kind] * dt)};
            return;
        }
    }
}

static void release_all(SoundSynth *s) {
    for (int i = 0; i < sound_Notes; i++) {
        s->notes[i].released = true;
    }
}

// cut lets go of every note of one kind at once: one sax breathes at a time, and a walking bass moves on.
static void cut(SoundSynth *s, uint8_t kind) {
    for (int i = 0; i < sound_Notes; i++) {
        if (s->notes[i].kind == kind) {
            s->notes[i].cut = true;
        }
    }
}

// music_eighth rolls dice for every choice, so no tune comes round again; songs follow with no rest between
static void music_eighth(SoundSynth *s, int n) {
    int inBar = n % 8;
    bool fresh = false;
    if (inBar == 0) {
        int want = s->Song;
        bool chosen = want >= 0 && want < sound_NSongs && want != s->song; // the player picked another: go now
        if (--s->playBars <= 0 || chosen) {
            s->song = chosen ? want : want >= 0 && want < sound_NSongs ? want : (s->song + 1) % sound_NSongs;
            s->playBars = 50 + (int)(synth_rand(s) * 40); // about three minutes of each
            s->chord = 0;
            release_all(s);
            cut(s, nSax);
            fresh = true; // a new song starts on its first chord
        }
    }
    const soundSong *sg = &songs[s->song];
    const SoundParams *c = &s->cur;
    double busy = (1 - 0.5 * c->Night) * (1 - 0.4 * c->Rain) * (1 - 0.4 * c->Cold); // dark, wet and cold thin it
    if (inBar == 0 && n % 16 != 0 && !fresh && sg->bass == 0) {
        note_play(s, nBass, sg->chords[s->chord][0], 0.12, 0.5); // the chord holds two bars; its root comes round
    }
    if (inBar == 0 && (n % 16 == 0 || fresh)) {
        release_all(s);
        int next = s->chord;
        if (sg->turnaround) {
            next = fresh ? 0 : (s->chord + 1) % sg->nChords;
        } else {
            while (next == s->chord) {
                next = synth_rand(s) < 0.35 ? (int)(synth_rand(s) * 2) : (int)(synth_rand(s) * 6); // lean home
            }
        }
        s->chord = next;
        for (int i = 1; i < 5; i++) {
            note_play(s, nPad, sg->chords[next][i], 0.05, 0.3 + 0.1 * i);
        }
        if (sg->bass == 0) {
            note_play(s, nBass, sg->chords[next][0], 0.16, 0.5);
        }
    }
    const int *ch = sg->chords[s->chord];
    switch (sg->bass) {
    case 0:
        if (inBar == 5 && synth_rand(s) < 0.4) {
            note_play(s, nBass, ch[0], 0.10, 0.5);
        }
        break;
    case 1: // a walk: the root, chord tones, then a step into the next chord's root
        if (inBar % 2 == 0) {
            int at = ch[0];
            if (inBar == 6 && n % 16 >= 8) {
                at = sg->chords[(s->chord + 1) % sg->nChords][0] + (synth_rand(s) < 0.5 ? 1 : -1);
            } else if (inBar != 0) {
                at = ch[1 + (int)(synth_rand(s) * 4)] - 12;
                while (at > ch[0] + 12) {
                    at -= 12;
                }
            }
            cut(s, nBass);
            note_play(s, nBass, at, 0.13, 0.5);
        }
        break;
    default: // bossa: root and fifth, the fifth pushed early
        if (inBar == 0 || inBar == 3 || inBar == 4 || inBar == 7) {
            cut(s, nBass);
            note_play(s, nBass, ch[0] + (inBar == 3 || inBar == 7 ? 7 : 0), 0.13, 0.5);
        }
        break;
    }
    double drums = (1 - 0.5 * c->Night) * (1 - 0.3 * c->Rain); // softer brushes in the dark and the wet
    uint8_t bit = (uint8_t)(1u << inBar);
    if (sg->kick & bit) {
        note_play(s, nKick, 0, 0.11 * drums, 0.5);
    }
    if (sg->brush & bit) {
        note_play(s, nBrush, 0, 0.05 * drums, 0.42);
    }
    if (sg->ride & bit) {
        note_play(s, nRide, 0, (inBar % 2 ? 0.012 : 0.018) * drums, 0.62);
    }
    if (sg->rim & bit) {
        note_play(s, nRim, 0, 0.025 * drums, 0.45);
    }
    if (inBar % 2 == 0 && synth_rand(s) < 0.55 * busy) {
        note_play(s, nKeys, ch[1 + (int)(synth_rand(s) * 4)], 0.07, 0.35);
        if (synth_rand(s) < 0.3) {
            note_play(s, nKeys, ch[1 + (int)(synth_rand(s) * 4)] + 12, 0.04, 0.6);
        }
    }
    if (sg->lead == nSax) {
        if (synth_rand(s) < 0.25) {
            cut(s, nSax); // a breath: the sax rests a moment
        }
        if (synth_rand(s) < sg->leadOdds * busy * (1 - 0.6 * c->Night)) { // fewer phrases at night, but some
            int at = s->lead + (int)(synth_rand(s) * 5) - 2;
            s->lead = at < 0 ? 0 : at > 8 ? 8 : at;
            cut(s, nSax);
            note_play(s, nSax, sg->scale[s->lead], 0.035, 0.6);
        }
    } else if (synth_rand(s) <
               sg->leadOdds * busy * (1 - c->Night)) { // a wandering melody, mostly rests; none at night
        int at = s->lead + (int)(synth_rand(s) * 5) - 2;
        s->lead = at < 0 ? 0 : at > 8 ? 8 : at;
        // high and thin over snow, low among trees
        int octave = c->Cold > 0.5 ? sg->leadUp + 12 : c->Wood > 0.5 ? sg->leadUp - 12 : sg->leadUp;
        note_play(s, nLead, sg->scale[s->lead] + octave, 0.045, 0.65);
    }
}

// music is quiet jazz and lofi under the ambience: pads, soft keys, a melody, a bass and light drums, on worn tape.
static void music(SoundSynth *s, double *lo, double *ro) {
    if (s->t > s->nextEighth + 1) {
        s->nextEighth = s->t; // back from "no music": start on the next beat, not every missed one in one clang
    }
    if (s->t >= s->nextEighth + (s->eighth % 2 ? songs[s->song].swing : 0)) { // off-beats land late: swing
        music_eighth(s, s->eighth++);
        s->nextEighth += eighthS * (1 + 0.15 * s->cur.Night); // 80 bpm by day, about 70 at night
    }
    double wob = 1 + 0.0025 * osc(0.37 * s->t) + 0.0008 * osc(2.9 * s->t); // tape wow and flutter
    static const double cutK = 0.9991;                                     // a cut note is gone in about 0.1 s
    double ml = 0, mr = 0;
    for (int i = 0; i < sound_Notes; i++) {
        soundNote *v = &s->notes[i];
        if (!v->live) {
            continue;
        }
        double x, env;
        switch (v->kind) {
        case nPad:
            v->ph += v->f * wob * dt;
            env = fmin2(1, v->t / 0.8) * v->dec;
            x = osc(v->ph) + 0.25 * osc(2 * v->ph) + 0.5 * osc(v->ph * 1.004);
            break;
        case nBass:
            v->ph += v->f * wob * dt;
            env = fmin2(1, v->t * 60) * v->dec;
            x = osc(v->ph) + 0.2 * osc(2 * v->ph);
            break;
        case nSax: { // a reed: overtones that open as it swells, vibrato that comes in late, and breath
            double vib = 1 + 0.006 * osc(5.2 * v->t) * fmin2(1, v->t / 0.5);
            v->ph += v->f * vib * wob * dt;
            env = fmin2(1, v->t / 0.07) * v->dec;
            x = 0.4 * rich(v->ph, 0.45 + 0.35 * env) + 0.08 * (own(&s->drng) * 2 - 1) * env;
            break;
        }
        case nKick: // a soft felt kick: a sine falling from 120 Hz
            v->ph += (48 + 70 * exp(-30 * v->t)) * dt;
            env = fmin2(1, v->t * 400) * v->dec;
            x = osc(v->ph);
            break;
        case nBrush: // a brush swept across the snare: dull noise that rises then fades
            v->ph += (own(&s->drng) * 2 - 1 - v->ph) * 0.12;
            env = fmin2(1, v->t / 0.025) * v->dec;
            x = 2.5 * v->ph;
            break;
        case nRide: { // a ride or shaker: the noise's fizz, with its low half taken away
            double nz = own(&s->drng) * 2 - 1;
            v->ph += (nz - v->ph) * 0.35;
            env = v->dec;
            x = nz - v->ph;
            break;
        }
        case nRim: // a rim click: a woody knock
            v->ph += 1700 * dt;
            env = v->dec;
            x = osc(v->ph) + 0.3 * (own(&s->drng) * 2 - 1);
            break;
        default:
            v->ph += v->f * wob * dt;
            env = fmin2(1, v->t * 250) * v->dec;
            x = osc(v->ph + 1.1 / (2 * M_PI) * env * osc(2 * v->ph)); // an electric-piano bell that mellows as it fades
            break;
        }
        if (v->cut) {
            v->dec *= cutK;
        } else if (v->kind != nPad || v->released) {
            v->dec *= v->k; // a pad holds until the next chord lets it go
        }
        v->t += dt;
        v->live = v->dec > 0.02; // a tail this faint is under the wind, and every live note costs a phone
        ml += x * env * v->amp * (1 - v->pan);
        mr += x * env * v->amp * v->pan;
    }
    s->mlpL += (ml - s->mlpL) * 0.25; // rolls off the top like worn tape
    s->mlpR += (mr - s->mlpR) * 0.25;
    // a light 16 Hz pulse, 12 to the beat: Woods et al. 2024 found it helps listeners with ADHD symptoms hold
    // attention; the music sits under the ambience, and softer still at night
    double g = 0.9 * (1 - 0.3 * s->cur.Night) * (1 - 0.125 * (1 - osc(16 * s->t + 0.25))) * s->Gain[sound_GMusic];
    lo[0] += s->mlpL * g;
    ro[0] += s->mlpR * g;
}

// call shapes one animal's voice: pitch, length and how many notes, each a little different from the last time.
static soundVoice call(SoundSynth *s, SoundCall c) {
    // f0, f1 (Hz), note length, gap (s), notes, loudness at its nearest
    static const struct {
        double f0, f1, dur, gap;
        int notes;
        double amp;
    } shape[sound_NCalls] = {
        [sound_Bark] = {470, 330, 0.11, 0.17, 2, 0.07},   [sound_Huff] = {0, 0, 0.2, 0.07, 2, 0.14},
        [sound_Caw] = {640, 540, 0.26, 0.2, 3, 0.03},     [sound_Snort] = {0, 0, 0.24, 0, 1, 0.16},
        [sound_Quack] = {330, 270, 0.13, 0.09, 3, 0.035}, [sound_Yip] = {900, 1450, 0.08, 0.12, 3, 0.025},
        [sound_Croak] = {175, 140, 0.42, 0, 1, 0.045},    [sound_Creak] = {26, 48, 0.38, 0, 1, 0.05},
        [sound_Knock] = {150, 120, 0.3, 0, 1, 0.12},      [sound_Rustle] = {0, 0, 0.45, 0, 1, 0.1},
        [sound_Board] = {92, 80, 0.7, 0, 1, 0.14},        [sound_Ashore] = {0, 0, 0.5, 0, 1, 0.12},
        [sound_Swell] = {660, 990, 2.4, 0, 1, 0.07},
    };
    double k = 0.9 + 0.2 * synth_rand(s);
    int notes = shape[c.Kind].notes;
    if (notes > 1) {
        notes += (int)(synth_rand(s) * 2) - 1; // a call of a few notes gives one more or less; a one-shot stays one
    }
    soundVoice v = {.kind = vCall,
                    .song = c.Kind,
                    .gain = (uint8_t)(sound_GCall + c.Kind - sound_Bark),
                    .f0 = shape[c.Kind].f0 * k,
                    .f1 = shape[c.Kind].f1 * k,
                    .dur = shape[c.Kind].dur,
                    .gap = shape[c.Kind].gap,
                    .notes = notes,
                    .amp = shape[c.Kind].amp * c.Near,
                    .pan = c.Pan};
    return v;
}

// call_sample is one sample of a call's note; e runs 0..1 through it.
static double call_sample(SoundSynth *s, soundVoice *v, double e) {
    double n = noise(s), f = v->f0 + (v->f1 - v->f0) * e;
    v->phase += f * dt;
    switch (v->song) {
    case sound_Bark: // a soft woof: a reedy drop in pitch with breath in it
        v->lp += (n - v->lp) * 0.2;
        return (rich(v->phase, 0.6) * 0.6 + v->lp * 0.8) * fmin2(1, v->t * 300) * (1 - e) * (1 - e);
    case sound_Huff: // breath out through the nose, twice
        v->lp += (n - v->lp) * 0.09;
        return v->lp * 2 * osc(e / 2);
    case sound_Caw: // hoarse: a reedy tone roughened by noise
        return rich(v->phase, 0.85) * (0.6 + 0.4 * n) * osc(e / 2);
    case sound_Snort: // one sharp blast of air, low and quick to die
        v->lp += (n - v->lp) * 0.15;
        return v->lp * 2.5 * fmin2(1, v->t * 250) * (1 - e) * (1 - e) * (1 - e);
    case sound_Quack: // nasal: many overtones, pinched at both ends
        return rich(v->phase, 0.95) * osc(e / 2) * (0.85 + 0.15 * n);
    case sound_Yip: // a thin rising cry
        return (osc(v->phase) + 0.3 * osc(2 * v->phase)) * osc(e / 2);
    case sound_Croak: // a slow harsh rasp
        return rich(v->phase, 0.9) * (0.5 + 0.5 * n) * osc(e / 2);
    case sound_Creak: { // wood sliding on wood: a train of ticks that quickens as the slats take the weight
        double tick = 1 - (v->phase - floor(v->phase));
        return osc(v->t * 760) * tick * tick * tick * tick * osc(e / 2) * 1.5;
    }
    case sound_Knock: // a hollow trunk: a low ring under a dull tap
        v->lp += (n - v->lp) * 0.3;
        return ((osc(v->phase) + 0.5 * osc(v->phase * 2.3)) * 0.7 + v->lp * exp(-e * 25)) * exp(-e * 6);
    case sound_Rustle: // cloth and dry grass settling: soft crackle that fades
        v->lp += (n - v->lp) * 0.35;
        return (n - v->lp) * (synth_rand(s) < 0.2 ? 1.6 : 0.6) * osc(e / 2) * (1 - e);
    case sound_Board: // the hull takes a step: a deep thunk, then the water laps against it
        v->lp += (n - v->lp) * (0.03 + 0.05 * osc(e / 2));
        return osc(v->phase) * exp(-e * 12) + v->lp * 2.5 * osc(e / 2);
    case sound_Ashore: // the keel grates up the shingle
        v->lp += (n - v->lp) * 0.2;
        return (v->lp + (synth_rand(s) < 0.08 ? n * 0.6 : 0)) * fmin2(1, v->t * 40) * (1 - e) * 1.2;
    case sound_Swell: { // air opening out: a breath of noise that brightens and fades, and a quiet open fifth
        v->lp += (n - v->lp) * (0.01 + 0.06 * osc(e / 2));
        double env = osc(e / 2);
        return (v->lp * 2.2 + 0.25 * (osc(v->phase) + osc(v->phase * 1.5))) * env * env;
    }
    default:
        return 0;
    }
}

// reverb is the woods' echo: a mono send into three damped combs, spread across the two ears.
// ponytail: combs alone can flutter on a sharp click; add an allpass after them if a step rings metallic by ear
static void reverb(SoundSynth *s, double in, double *l, double *r) {
    static const int len[3] = {1117, 1361, 1559}; // 25 to 35 ms: trunks close round, not a hall
    double y[3];
    for (int k = 0; k < 3; k++) {
        y[k] = (double)s->rv[k][s->rvAt[k]];
        s->rvLP[k] += (y[k] - s->rvLP[k]) * 0.45; // leaves soak up the highs on every bounce
        double w = in + s->rvLP[k] * 0.72;
        s->rv[k][s->rvAt[k]] = fabs(w) < 1e-18 ? 0.0f : (float)w; // no denormals: a silent tail must cost nothing
        s->rvAt[k] = s->rvAt[k] + 1 == len[k] ? 0 : s->rvAt[k] + 1;
    }
    *l += (y[0] + 0.6 * y[2]) * 0.5;
    *r += (y[1] - 0.6 * y[2]) * 0.5;
}

static void sample(SoundSynth *s, double *lo, double *ro) {
    SoundParams c = s->cur;
    double l = 0, r = 0;
    double fl = 0, fr = 0, send = 0; // far sounds, which mist dulls; what the woods echo
    bool far;

    // wind: low-passed noise whose brightness and loudness follow the wind in the world
    double gust = 1.0; // the game's Wind already carries the gusts you see in the grass
    double a = 0.004 + 0.02 * gust * c.Wind;
    s->wl += (noise(s) - s->wl) * a;
    s->wr += (noise(s) - s->wr) * a;
    s->wl2 += (s->wl - s->wl2) * a;
    double wamp = (0.3 + 1.6 * c.Wind * gust) * 2 * s->Gain[sound_GWind]; // the loudest layer
    l += s->wl2 * wamp;
    r += (s->wr * 0.6 + s->wl2 * 0.4) * wamp;

    // rain: bright hiss plus scattered drops
    if (c.Rain > 0.01) {
        double n = noise(s);
        s->rainLP += (n - s->rainLP) * 0.3;
        double h = (n - s->rainLP) * 0.07 * c.Rain * s->Gain[sound_GRain];
        l = l + h;
        r = r + h * 0.9;
        if (synth_rand(s) < c.Rain * 0.0015) {
            soundVoice v = {.kind = vDrop, .gain = sound_GDrops};
            v.dur = 0.004 + synth_rand(s) * 0.01;
            v.amp = 0.05 + 0.1 * synth_rand(s); // drops patter, never the sharpest thing in the mix
            v.pan = synth_rand(s);
            voice_push(s, v);
        }
    }

    // birds sing by day when it's dry
    if (c.Night < 0.4 && c.Rain < 0.3 && c.Snow < 0.3 && synth_rand(s) < (1 - c.Night) / (sound_Rate * 2.5)) {
        voice_push(s, sound_Resident(c.Place, (int)(synth_rand(s) * 4))); // four birds live about any one spot
    }
    // the dawn chorus: twice as many birds, singing three times as often, from before first light
    if (c.Dawn > 0.01 && c.Rain < 0.3 && c.Snow < 0.3 && synth_rand(s) < c.Dawn * 3 / (sound_Rate * 2.5)) {
        soundVoice v = sound_Resident(c.Place, (int)(synth_rand(s) * 8));
        v.gain = sound_GChorus;
        voice_push(s, v);
    }

    // a waterfall: a steady bright rush, louder as you near, from its side
    if (c.Falls > 0.01) {
        double n = noise(s);
        s->fallsLP += (n - s->fallsLP) * 0.35;
        double f = (s->fallsLP * 0.7 + (n - s->fallsLP) * 0.3) * 0.35 * c.Falls * s->Gain[sound_GFalls];
        fl += f * (1 - 0.7 * c.FallsPan);
        fr += f * (1 + 0.7 * c.FallsPan);
    }

    // a torch: soft pops and snaps, more of them the closer you stand
    if (c.Fire > 0.01 && synth_rand(s) < c.Fire * 0.0004) {
        soundVoice v = {.kind = vDrop, .gain = sound_GFire};
        v.dur = 0.002 + synth_rand(s) * 0.006;
        v.amp = 0.04 + 0.1 * synth_rand(s) * c.Fire;
        v.pan = synth_rand(s);
        voice_push(s, v);
    }

    // an owl now and then in the dark
    if (c.Night > 0.6 && c.Rain < 0.3 && synth_rand(s) < 1 / (sound_Rate * 30.0)) {
        soundVoice v = {.kind = vBird,
                        .gain = sound_GOwl,
                        .song = 3,
                        .dur = 0.38,
                        .f0 = 390,
                        .f1 = 340,
                        .gap = 0.22,
                        .vib = 5,
                        .vd = 0.01,
                        .amp = 0.05};
        v.notes = 2 + (int)(synth_rand(s) * 2);
        v.pan = synth_rand(s);
        if (c.Owl) {
            v.pan = c.OwlPan; // the owl on the tower in view
        }
        voice_push(s, v);
    }

    // a canyon wren: clear notes falling down the scale and slowing, then the wall gives a faint one back
    if (c.Wall > 0.2 && c.Night < 0.4 && c.Rain < 0.3 && synth_rand(s) < c.Wall / (sound_Rate * 12.0)) {
        soundVoice v = {.kind = vBird,
                        .gain = sound_GBirds,
                        .song = 4,
                        .dur = 0.07,
                        .f0 = 3600 + synth_rand(s) * 500,
                        .gap = 0.035,
                        .vib = 0,
                        .vd = 0,
                        .amp = 0.045};
        v.f1 = v.f0 * 0.96;
        v.notes = 8 + (int)(synth_rand(s) * 4);
        v.pan = 0.25 + synth_rand(s) * 0.5;
        voice_push(s, v);
        v.amp *= 0.3;
        v.pan = 1 - v.pan;
        v.t = -0.22; // the echo off the far wall
        voice_push(s, v);
    }

    if (!s->MusicOff) {
        music(s, &l, &r);
    }

    // crickets at night, but not in the snow: short trains of pulses on a high carrier
    if (c.Night > 0.05 && c.Cold < 0.9) {
        for (int i = 0; i < 3; i++) {
            soundCricket *kp = &s->crickets[i];
            kp->ph += dt;
            if (kp->ph >= kp->period) { // each chirp comes a little early or late, so three never fall into a loop
                kp->ph -= kp->period;
                kp->period = kp->base * (0.9 + 0.2 * synth_rand(s));
            }
            soundCricket k = *kp;
            double ph = k.ph;
            if (ph < 0.12) {
                double pulse = osc(fmod(ph * 30, 1) / 2);
                double v = osc(k.f * s->t) * pulse * pulse * 0.05 * c.Night * (1 - c.Rain) * (1 - c.Cold) *
                           s->Gain[sound_GCrickets];
                fl += v * (0.3 + k.off / 2);
                fr += v * (1.3 - k.off / 2);
            }
        }
    }

    int live = 0;
    for (int i = 0; i < s->voices.len; i++) {
        soundVoice v = s->voices.data[i];
        double x = 0.0;
        if (v.t >= 0) {
            double e = v.t / v.dur;
            switch (v.kind) {
            case vStep: {
                double env = exp(-e * 5) * fmin2(1, v.t * 800);
                double n = noise(s);
                switch (v.ground) {
                case sound_Grass:
                    v.lp += (n - v.lp) * v.f0 * 0.15;
                    x = v.lp * 0.7;
                    break;
                case sound_Path:
                    v.lp += (n - v.lp) * v.f0 * 0.5;
                    if (synth_rand(s) < 0.05) {
                        v.lp += noise(s) * 2; // grit
                    }
                    x = v.lp * 0.25;
                    break;
                case sound_Sand:
                    v.lp += (n - v.lp) * v.f0 * 0.35;
                    x = (n - v.lp) * 0.3;
                    break;
                case sound_Splash:
                    v.lp += (n - v.lp) * (0.4 - 0.35 * e);
                    x = v.lp * 0.4;
                    break;
                case sound_Crunch:
                    // packed snow: soft body with a crackle of tiny grains
                    v.lp += (n - v.lp) * v.f0 * 0.25;
                    if (synth_rand(s) < 0.15) {
                        v.lp += noise(s) * 0.8;
                    }
                    x = v.lp * 0.4;
                    break;
                case sound_Plank:
                    // a board knocked over a hollow: a low wooden ring under a dry tap
                    v.phase += (140 + 50 * v.f0) * dt;
                    v.lp += (n - v.lp) * v.f0 * 0.4;
                    x = (osc(v.phase) + 0.4 * osc(v.phase * 2.7)) * 0.3 + v.lp * 0.3 * exp(-e * 12);
                    break;
                case sound_Stone:
                    // a heel on dressed stone: bright, short, with no give
                    v.lp += (n - v.lp) * 0.3;
                    x = (n - v.lp) * 0.35 + osc(v.t * (820 + 160 * v.f0)) * 0.08;
                    break;
                case sound_Oar:
                    // a slow dip and pull: soft, low water swelling then fading
                    v.lp += (n - v.lp) * (0.08 + 0.1 * osc(e / 2));
                    x = v.lp * 0.35;
                    env = osc(e / 2);
                    break;
                default:
                    break;
                }
                x *= env * v.amp * (v.ground == sound_Oar ? 1.75 : 1.05); // feet sit under the music; an oar is no hit
                break;
            }
            case vDrop:
                x = noise(s) * v.amp * (1 - e);
                break;
            case vCall:
                x = call_sample(s, &v, e) * v.amp;
                break;
            case vBird: {
                double f = (v.f0 + (v.f1 - v.f0) * e * e) * (1 + v.vd * osc(v.vib * v.t));
                v.phase += f * dt;
                double env = osc(e / 2);
                if (v.song == 0) {
                    env = fmin2(1, e * 10) * (1 - e) * (1 - e); // chips snap on and die away
                }
                // a touch of second harmonic so it sounds like a throat, not a test tone
                x = (osc(v.phase) + 0.25 * osc(2 * v.phase)) * env * v.amp;
                break;
            }
            default:
                break;
            }
        }
        v.t += dt;
        if (v.t >= v.dur) {
            if ((v.kind != vBird && v.kind != vCall) || v.notes <= 1) {
                x *= s->Gain[v.gain];
                send += x;
                far = v.kind == vBird || (v.kind == vCall && v.song < sound_Creak);
                if (far) {
                    fl += x * (1 - v.pan);
                    fr += x * v.pan;
                } else {
                    l += x * (1 - v.pan);
                    r += x * v.pan;
                }
                continue;
            }
            v.notes--;
            v.t = -v.gap; // rest before the next note of the phrase
            if (v.kind == vBird && v.song == 4) {
                v.f0 *= 0.92; // each note lower, longer and further from the last
                v.f1 = v.f0 * 0.96;
                v.dur *= 1.06;
                v.t = -v.gap * 1.0;
                v.gap *= 1.12;
            }
            if (v.kind == vBird && v.song == 2) {
                double f0 = v.f1 * (0.9 + 0.25 * own(&v.own));
                v.f1 = v.f0;
                v.f0 = f0;
            }
        }
        x *= s->Gain[v.gain];
        send += x;
        far = v.kind == vBird || (v.kind == vCall && v.song < sound_Creak); // the walker's own sounds are never far
        if (far) {
            fl += x * (1 - v.pan);
            fr += x * v.pan;
        } else {
            l += x * (1 - v.pan);
            r += x * v.pan;
        }
        s->voices.data[live++] = v;
    }
    s->voices.len = live;
    if (c.Fog > 0.002) { // mist dulls and quietens what is far: a lowpass near 1.4 kHz at its thickest
        double fa = 1 - 0.8 * c.Fog, fg = 1 - 0.35 * c.Fog;
        s->fogL += (fl - s->fogL) * fa;
        s->fogR += (fr - s->fogR) * fa;
        fl = s->fogL * fg;
        fr = s->fogR * fg;
    } else {
        s->fogL = fl; // kept in step, so mist rolling in starts from here and not from a click
        s->fogR = fr;
    }
    l += fl;
    r += fr;
    if (c.Wood > 0.005 || s->rvLive > 0) {
        reverb(s, send * c.Wood * 0.4 * s->Gain[sound_GReverb], &l, &r);
        s->rvLive = c.Wood > 0.005 ? 3 * sound_Rate : s->rvLive - 1;
    }
    double hush = 1.6 * (1 - 0.3 * c.Snow); // loud enough for a phone's speaker; tanh in frame keeps it from clipping
    lo[0] = l * hush;
    ro[0] = r * hush;
}

// begin drains queued steps into voices under the lock, the only state the game loop shares with the audio thread.
static void begin(SoundSynth *s, SoundParams *want, bool *muted) {
    mutex_lock(s->mu);
    want[0] = s->want;
    muted[0] = s->Muted;
    for (int i = 0; i < s->queued.len; i++) {
        SoundGround g = s->queued.data[i];
        // feet alternate left and right, and no two land quite alike, so steps read as walking rather than a metronome
        s->foot = -s->foot + boolF(s->foot == 0);
        soundVoice v = {.kind = vStep,
                        .ground = g,
                        .gain = (uint8_t)(sound_GStep + g),
                        .dur = step_dur(g),
                        .pan = 0.5 + 0.12 * s->foot};
        v.amp = 0.5 + 0.3 * synth_rand(s);
        v.f0 = 0.8 + 0.4 * synth_rand(s);
        voice_push(s, v);
    }
    vec_clear(&s->queued);
    for (int i = 0; i < s->calls.len; i++) {
        SoundCall c = s->calls.data[i];
        switch (c.Kind) {
        case sound_Whistle: // one shrill falling note, the marmot's whole alarm
            voice_push(s, (soundVoice){.kind = vBird,
                                       .gain = sound_GBirds,
                                       .dur = 0.32,
                                       .f0 = 2900,
                                       .f1 = 2300,
                                       .notes = 1,
                                       .song = 1,
                                       .vib = 9,
                                       .vd = 0.015,
                                       .amp = 0.11 * c.Near,
                                       .pan = c.Pan});
            break;
        case sound_Clack: // the crack, and its echo off the rock a moment later
            for (int k = 0; k < 2; k++) {
                voice_push(s, (soundVoice){.kind = vStep,
                                           .ground = sound_Stone,
                                           .gain = sound_GStep + sound_Stone,
                                           .dur = 0.09,
                                           .f0 = 0.55,
                                           .amp = (k ? 0.35 : 1.2) * c.Near,
                                           .pan = c.Pan,
                                           .t = k ? -0.22 : 0});
            }
            break;
        default:
            if (c.Kind < sound_NCalls) {
                voice_push(s, call(s, c));
            } // an unknown kind is dropped, not played as something else
            break;
        }
    }
    vec_clear(&s->calls);
    mutex_unlock(s->mu);
}

static void frame(SoundSynth *s, const SoundParams *want, bool muted, float *out) {
    // glide toward the game's values so weather changes swell instead of switching
    double k = 0.00005;
    s->cur.Wind += (want->Wind - s->cur.Wind) * k;
    s->cur.Rain += (want->Rain - s->cur.Rain) * k;
    s->cur.Night += (want->Night - s->cur.Night) * k;
    s->cur.Snow += (want->Snow - s->cur.Snow) * k;
    s->cur.Falls += (want->Falls - s->cur.Falls) * k;
    s->cur.FallsPan += (want->FallsPan - s->cur.FallsPan) * k;
    s->cur.Fire += (want->Fire - s->cur.Fire) * k;
    s->cur.Cold += (want->Cold - s->cur.Cold) * k;
    s->cur.Wood += (want->Wood - s->cur.Wood) * k;
    s->cur.Wall += (want->Wall - s->cur.Wall) * k;
    s->cur.Fog += (want->Fog - s->cur.Fog) * k;
    s->cur.Dawn += (want->Dawn - s->cur.Dawn) * k;
    s->cur.Place = want->Place; // a place, not a level: nothing to glide
    s->cur.Owl = want->Owl;
    s->cur.OwlPan = want->OwlPan;
    double l, r;
    sample(s, &l, &r);
    s->t += dt;
    if (muted) {
        l = 0;
        r = 0;
    }
    out[0] = (float)tanh(l);
    out[1] = (float)tanh(r);
}

static void put_f32le(uint8_t *p, float v) {
    uint32_t b;
    memcpy(&b, &v, sizeof b);
    p[0] = (uint8_t)b;
    p[1] = (uint8_t)(b >> 8);
    p[2] = (uint8_t)(b >> 16);
    p[3] = (uint8_t)(b >> 24);
}

int sound_Synth_Read(SoundSynth *s, uint8_t *buf, int len) {
    SoundParams want;
    bool muted;
    begin(s, &want, &muted);
    int n = len / 8;
    for (int i = 0; i < n; i++) {
        float lr[2];
        frame(s, &want, muted, lr);
        put_f32le(buf + (size_t)i * 8, lr[0]);
        put_f32le(buf + (size_t)i * 8 + 4, lr[1]);
    }
    return n * 8;
}

void sound_Synth_ReadF32(SoundSynth *s, float *out, int frames) {
    SoundParams want;
    bool muted;
    begin(s, &want, &muted);
    s->Reads++;
    for (int i = 0; i < frames; i++) {
        frame(s, &want, muted, out + (size_t)i * 2);
    }
}
