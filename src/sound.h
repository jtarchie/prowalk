// Package sound synthesises the soundscape from noise and sines: no audio assets, and it never repeats.
#ifndef PROWALK_SOUND_H
#define PROWALK_SOUND_H

#include "core.h"

#define sound_Rate 44100

// SoundParams is the state of the world as the ear cares about it; all values 0..1.
typedef struct {
    double Wind, Rain, Night;
    double Snow;            // falling snow: hushes everything a little
    double Falls, FallsPan; // a waterfall's nearness and side
    double Fire;            // a lit torch's nearness
    double Cold, Wood;      // how snowy, how wooded the land underfoot is: the music's voicing follows
    double Wall;            // a tall wall of dry rock close by: where a canyon wren sings
    double Fog;             // mist: what is far off comes muffled and fainter
    double Dawn;            // 0..1 through the hour or so round sunrise: the dawn chorus
    uint64_t Place;         // which patch of land: its birds sing their own songs, the same each time you pass
    bool Owl;               // an owl sits in view: the night's owl calls come from it
    double OwlPan;          // and where it sits across the stereo field
} SoundParams;

// SoundGround is what a footstep lands on.
typedef uint8_t SoundGround;
// SoundCall is one animal's sound: which, where across the stereo field (0 left .. 1 right), and how near (0..1).
typedef struct {
    uint8_t Kind;
    double Pan, Near;
} SoundCall;
enum {
    sound_Whistle, // a marmot's alarm
    sound_Clack,   // two rams' horns meeting
    sound_Bark,    // a dog that knows us, coming out to say hello
    sound_Huff,    // a dog glad to be asked along
    sound_Caw,     // a raven overhead
    sound_Snort,   // a deer that has seen us
    sound_Quack,   // a duck
    sound_Yip,     // a fox or coyote in the dark
    sound_Croak,   // a heron put up from the shallows
    sound_Creak,   // sitting down on a bench's slats
    sound_Knock,   // sitting down on a hollow log
    sound_Rustle,  // sitting down on the grass or a stone
    sound_Board,   // stepping into the rowboat
    sound_Ashore,  // stepping out of it onto the shore
    sound_Swell,   // looking up at the sky
    sound_NCalls,
};
enum {
    sound_Grass,
    sound_Path,
    sound_Sand,
    sound_Splash,
    sound_Oar,
    sound_Crunch, // a boot in snow
    sound_Plank,  // a footbridge: hollow wood over water
    sound_Stone,  // an arch or stepping stones: a hard clack
};

typedef struct {
    uint8_t kind;
    SoundGround ground;
    double t, dur; // seconds
    double f0, f1;
    double amp, pan;
    int notes;
    double gap;
    double phase;
    double lp;
    uint8_t song;   // bird: 0 chip, 1 trill, 2 whistle, 3 owl, 4 canyon wren; a call: its SoundCall kind
    uint8_t gain;   // which of the synth's Gain scales it
    double vib, vd; // bird vibrato rate (Hz) and depth (fraction of pitch)
    uint64_t own;   // a bird's own dice, so every phrase of its song comes out the same
} soundVoice;

typedef struct {
    double f, period, off;
    double base, ph; // the cricket's own pace, and how far into this chirp's period it is
} soundCricket;

#define sound_Notes 48

// The songs the music loops through, in order; sound_SongNames says each in a word for the menu.
enum { sound_Lofi, sound_Jazz, sound_Ballad, sound_Bossa, sound_NSongs };
extern const char *const sound_SongNames[sound_NSongs];

// soundNote is one note of the music: phase, pitch, age, and a loudness that decays by k each sample.
typedef struct {
    uint8_t kind;
    bool live, released, cut; // cut: a held note let go at once, as a sax player breathes or a bass walks on
    double ph, f, t, amp, pan, dec, k;
} soundNote;

// Each layer's loudness is scaled by its own gain, so a dev board can balance the mix by ear; steps are one per ground.
enum {
    sound_GWind,
    sound_GRain,
    sound_GDrops,
    sound_GBirds,
    sound_GOwl,
    sound_GCrickets,
    sound_GFalls,
    sound_GFire,
    sound_GMusic,
    sound_GChorus,                                         // the extra birds of the dawn chorus
    sound_GReverb,                                         // the woods' echo of birds, calls and steps
    sound_GCall,                                           // + a SoundCall kind from sound_Bark on
    sound_GStep = sound_GCall + sound_NCalls - sound_Bark, // + a SoundGround
    sound_GCount = sound_GStep + sound_Stone + 1,
};
extern const char *const sound_GainNames[sound_GCount];

// SoundSynth yields float32 stereo samples; Set and Step are safe to call from the game loop.
typedef struct {
    Mutex *mu;
    SoundParams want;
    VEC(SoundGround) queued;
    VEC(SoundCall) calls;
    // ponytail: unsynchronised like Go's, a missed toggle frame is harmless; make it _Atomic if TSan complains
    bool Muted;
    bool MusicOff;          // ambience alone: tests weigh a footstep against the bare bed
    _Atomic int Song;       // which song plays, or -1 to loop through them all; read once a bar
    _Atomic uint32_t Reads; // blocks rendered: the page watches it to notice the browser's audio has died
    // ponytail: written by the game thread, read by the audio thread unlocked; a torn float for one sample is inaudible
    double Gain[sound_GCount];
    SoundParams cur;
    uint64_t rng;
    double t;
    double wl, wr; // wind filters
    double wl2;
    double rainLP;
    VEC(soundVoice) voices;
    soundCricket crickets[3];
    double foot;
    double fallsLP;
    soundNote notes[sound_Notes];
    int eighth, chord, lead;
    double nextEighth; // when the next eighth sounds: the tempo slows at night, so it can't be eighth * length
    int playBars;      // bars of this song left before the next; the music never rests
    int song;          // the song playing now
    uint64_t drng;     // the drums' and breath's own noise, so they never shift the world's dice
    double mlpL, mlpR; // the music's tape filter
    double fogL, fogR; // the mist's filter on far sounds
    // the woods' echo: three damped combs, their lengths prime so they never ring together
    float rv[3][1559];
    int rvAt[3];
    double rvLP[3];
    int rvLive; // samples of tail left to ring out after leaving the trees
} SoundSynth;

SoundSynth *sound_New(uint64_t seed);
void sound_Synth_free(SoundSynth *s);
void sound_Synth_Set(SoundSynth *s, SoundParams p);
void sound_Synth_Step(SoundSynth *s, SoundGround g);
void sound_Synth_Call(SoundSynth *s, SoundCall c);
// Read fills buf like Go's io.Reader: little-endian float32 stereo frames, 8 bytes each; returns bytes written.
int sound_Synth_Read(SoundSynth *s, uint8_t *buf, int len);
// ReadF32 fills frames interleaved L,R floats from the same generator, for a raylib AudioStream callback.
void sound_Synth_ReadF32(SoundSynth *s, float *out, int frames);
// Resident is the song of one of a place's birds: the same place and bird always give the same song.
soundVoice sound_Resident(uint64_t place, int who);

#endif
