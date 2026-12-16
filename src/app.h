// The window-independent half of the app (main.go's app): input mapping, the letterboxed fit, cards, the zoom dissolve.
#ifndef PROWALK_APP_H
#define PROWALK_APP_H

#include "core.h"
#include "game.h"
#include "sound.h"

enum { APP_W = 480, APP_H = 270, APP_TOUCH = 234 }; // APP_TOUCH: a touch screen's short side, in game pixels

typedef enum {
    PK_LEFT,
    PK_RIGHT,
    PK_UP,
    PK_DOWN,
    PK_A,
    PK_D,
    PK_W,
    PK_S,
    PK_SHIFT_L,
    PK_SHIFT_R,
    PK_SPACE,
    PK_T,
    PK_N,
    PK_E,
    PK_M,
    PK_H,
    PK_F,
    PK_SLASH,  // ? on most layouts; read with or without shift
    PK_COMMA,  // < turns the view one way
    PK_PERIOD, // > turns it the other
    PK_L,      // look up at the sky, and back down
    PK_J,      // the next song
    PK_COUNT
} AppKey;

typedef struct {
    bool down[PK_COUNT];
    bool pressed[PK_COUNT]; // went down since the last tick
    bool any_key;           // some key went down, one of ours or not
    int cx, cy;             // cursor in screen pixels
    bool mouse_down;
    bool touch; // a finger is down at (tx, ty)
    int tx, ty;
    bool closing;
    double tps, fps; // only for the smoke-test report
} AppInput;

// Textures the platform keeps on the GPU; the app owns their pixels and says when they changed.
enum { TEX_GAME, TEX_PREV, TEX_UI, TEX_CURSOR, TEX_COUNT };

typedef struct {
    int tex, x, y, k;
    float alpha;
} AppDraw;

typedef struct App App;

App *app_new(Game *g, SoundSynth *synth, int max_frames, const char *shot, const char *save_path, bool resumed);
void app_free(App *a);
// app_set_version names the build on the info card, so a stale cached page can be told from a fresh one.
void app_set_version(App *a, const char *version);
// app_set_sound_note adds a line to the info card: how long the sound took to start after the first tap.
void app_set_sound_note(App *a, const char *note);
// app_set_begin opens on the title, which swallows the first tap or key: a browser's sound waits on one.
void app_set_begin(App *a);
// app_update is one 60 Hz tick; false means quit (closing, or a smoke test is done).
bool app_update(App *a, const AppInput *in);
// app_draw composes a frame for a screen of sw x sh device pixels, filling the texture and draw lists below.
void app_draw(App *a, int sw, int sh);
void app_save(App *a);

// After app_draw: clear to `letterbox`, upload any dirty textures, then draw `draws` in order with premultiplied alpha.
extern const Color app_letterbox;
const Image *app_texture(App *a, int tex, bool *dirty);
int app_draws(const App *a, const AppDraw **draws);
bool app_cursor_hidden(const App *a);
// app_turning says the view is mid-turn, when the world stands still and every step of the turn should be seen.
bool app_turning(const App *a);
// app_watching is whether the player may be watching with their hands off: looking at the sky, or the walker wandering.
bool app_watching(const App *a);
bool app_take_fullscreen_toggle(App *a);
// app_set_view says how the picture meets the screen. fill gives the view the screen's own shape (a phone, upright or
// sideways) instead of 480x270 inside bars; the insets, in screen pixels, are edges that cards and buttons keep off.
void app_set_view(App *a, bool fill, int top, int right, int bottom, int left);
// app_fullscreen_at is whether screen pixel (x, y) is on the touch menu's full screen row; a page must start full
// screen inside the tap's own event, so it asks this on the finger's lift.
bool app_fullscreen_at(App *a, int x, int y);
// app_set_fullscreen says whether full screen exists here (not on iPhones) and is on, for the touch menu.
void app_set_fullscreen(App *a, bool supported, bool on);

// app_spoken is what the cards say right now, for a screen reader: notes always, prompts and signs unless wandering.
const char *app_spoken(const App *a);
// app_set_calm honours a wish for less motion: view turns and zoom changes cut, and resting doesn't hurry time.
void app_set_calm(App *a, bool calm);
// app_set_motion_full is the player's own choice over that wish, from the menu's motion row: the page keeps it.
void app_set_motion_full(App *a, bool full);
bool app_motion_full(const App *a);

// app_card and app_compose are exposed for tests and screenshots.
void app_card(Image *dst, const char *const *lines, int n, int margin, bool bottom, float alpha);
Image *app_compose_shot(const Image *game, const Image *ui);
bool app_write_png(const Image *img, const char *path);

#endif
