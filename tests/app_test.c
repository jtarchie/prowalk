#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "test.h"

// ink counts pixels of the name's opaque plum shadow on the card layer: cards and hints are see-through plum.
static int ink(App *a, int sw, int sh) {
    app_draw(a, sw, sh);
    bool dirty;
    const Image *ui = app_texture(a, TEX_UI, &dirty);
    int w = rect_dx(ui->rect), h = rect_dy(ui->rect), n = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *p = ui->pix + image_off(ui, x, y);
            n += p[0] == 0x2e && p[1] == 0x26 && p[2] == 0x32 && p[3] == 0xff;
        }
    }
    return n;
}

static void test_title(void) {
    Game *g = game_New(7);
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    AppInput in = {.cx = -100000, .cy = -100000};
    app_update(a, &in);
    CHECK(ink(a, 960, 540) == 0, "no title unless the host asks for one, so smoke runs stay comparable");
    app_set_begin(a);
    app_update(a, &in);
    int desk = ink(a, 960, 540);
    CHECK(desk > 100, "the title should be drawn in a desktop window, got %d pixels", desk);
    double x = g->Player.X, y = g->Player.Y;
    for (int i = 0; i < 120; i++) {
        app_update(a, &in);
    }
    CHECK(near(g->Player.X, x, 1e-9) && near(g->Player.Y, y, 1e-9), "the walker waits behind the title");
    CHECK(ink(a, 960, 540) == desk, "the title stays until a key or tap");
    app_set_view(a, true, 0, 0, 0, 0);
    int tall = ink(a, 780, 1688);
    CHECK(tall > desk, "a phone draws the name larger: %d against %d", tall, desk);
    app_set_view(a, false, 0, 0, 0, 0);
    in.any_key = true;
    app_update(a, &in);
    in.any_key = false;
    for (int i = 0; i < 31; i++) {
        app_update(a, &in);
    }
    CHECK(ink(a, 960, 540) == 0, "a key fades the title out within half a second");
    CHECK(g->Wandering, "a wandering walk sets off again once the title lifts");
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_look_buttons: the sky is reachable with no L key: a mouse clicks the line that offers it, a finger its button,
// and the way back down answers even under a note.
static void test_look_buttons(void) {
    Game *g = game_New(7);
    g->Wandering = false;
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    AppInput none = {.cx = -100000, .cy = -100000}, in = none;
    app_update(a, &in);
    app_draw(a, 960, 540);
    in.pressed[PK_L] = true;
    app_update(a, &in);
    CHECK(g->Up && g->Player.Sitting, "L should sit and look up: up %d sitting %d", g->Up, g->Player.Sitting);
    in = none;
    in.pressed[PK_L] = true;
    app_update(a, &in);
    in = none;
    for (int i = 0; i < 80; i++) {
        app_update(a, &in);
        app_draw(a, 960, 540);
    }
    CHECK(!g->Up && g->Player.Sitting && game_Game_Look(g) == 1, "L again should look down and stay seated");
    double x = g->Player.X, y = g->Player.Y;
    in.cx = 480; // the line at the foot of the frame that says what L does
    in.cy = 504;
    app_update(a, &in);
    in.mouse_down = true;
    app_update(a, &in);
    app_update(a, &in);
    in.mouse_down = false;
    for (int i = 0; i < 100; i++) {
        app_update(a, &in);
        app_draw(a, 960, 540);
    }
    CHECK(g->Up && g->tilt >= 1 && g->Player.X == x && g->Player.Y == y, "a click on the line should look up: up %d",
          g->Up);
    snprintf(g->note, sizeof g->note, "a note");
    g->noteT = 600;
    in = none;
    in.touch = true; // a finger on the look down button, which a note must not hide
    in.tx = 480;
    in.ty = 494;
    app_update(a, &in);
    in.touch = false;
    for (int i = 0; i < 80; i++) {
        app_update(a, &in);
        app_draw(a, 960, 540);
    }
    CHECK(!g->Up && g->tilt <= 0 && g->Player.Sitting && g->Player.X == x, "a tap on look down under a note: up %d",
          g->Up);
    g->noteT = 0;
    app_draw(a, 960, 540);
    in.touch = true; // and its neighbour, look up, left of stand up
    in.tx = 480 - 2 * 60;
    in.ty = 494;
    app_update(a, &in);
    CHECK(g->Up && g->Player.Sitting, "a tap on look up: up %d sitting %d", g->Up, g->Player.Sitting);
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_key_notes: a toggle key says what it did, since on a keyboard nothing else shows it.
static void test_key_notes(void) {
    Game *g = game_New(7);
    g->Wandering = false;
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    AppInput in = {.cx = -100000, .cy = -100000};
    app_update(a, &in);
    in.pressed[PK_T] = true;
    app_update(a, &in);
    CHECK(strcmp(game_Game_Note(g), "time  20x") == 0, "T said %s", game_Game_Note(g));
    in.pressed[PK_T] = false;
    in.pressed[PK_M] = true;
    app_update(a, &in);
    CHECK(strcmp(game_Game_Note(g), "sound  no music") == 0 && s->MusicOff && !s->Muted, "M said %s",
          game_Game_Note(g));
    in.pressed[PK_M] = false;
    app_update(a, &in);
    in.pressed[PK_M] = true;
    app_update(a, &in);
    CHECK(strcmp(game_Game_Note(g), "sound  off") == 0 && s->Muted, "M again said %s", game_Game_Note(g));
    in.pressed[PK_M] = false;
    app_update(a, &in);
    in.pressed[PK_M] = true;
    app_update(a, &in);
    CHECK(strcmp(game_Game_Note(g), "sound  on") == 0 && !s->Muted && !s->MusicOff, "M a third time said %s",
          game_Game_Note(g));
    in.pressed[PK_M] = false;
    for (int k = 0; k <= sound_NSongs; k++) { // J walks every song alone, then all of them again
        in.pressed[PK_J] = true;
        app_update(a, &in);
        in.pressed[PK_J] = false;
        app_update(a, &in);
        const char *want = k < sound_NSongs ? sound_SongNames[k] : "all songs";
        CHECK(strstr(game_Game_Note(g), want) && s->Song == (k < sound_NSongs ? k : -1), "J said %s",
              game_Game_Note(g));
    }
    in.pressed[PK_N] = true;
    app_update(a, &in);
    CHECK(strncmp(game_Game_Note(g), "weather  ", 9) == 0, "N said %s", game_Game_Note(g));
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_motion_choice: a system's wish for less motion cuts the turn, until the player picks the full turn themselves.
static void test_motion_choice(void) {
    Game *g = game_New(7);
    g->Wandering = false;
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    AppInput in = {.cx = -100000, .cy = -100000};
    app_update(a, &in);
    app_set_calm(a, true);
    in.pressed[PK_PERIOD] = true;
    app_update(a, &in);
    CHECK(!app_turning(a) && g->View == 1, "a calm turn should cut: view %d", g->View);
    in.pressed[PK_PERIOD] = false;
    app_update(a, &in);
    app_set_motion_full(a, true);
    app_set_calm(a, true); // the page says so every frame, and must not undo the choice
    in.pressed[PK_PERIOD] = true;
    app_update(a, &in);
    CHECK(app_turning(a) && app_motion_full(a), "the chosen full turn should swing: view %d", g->View);
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_spoken: a screen reader hears notes, and the player's prompts, but not every prompt a wandering walk passes.
static void test_spoken(void) {
    Game *g = game_New(7);
    g->Wandering = false;
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    AppInput in = {.cx = -100000, .cy = -100000};
    app_update(a, &in);
    app_draw(a, 960, 540);
    const char *p = game_Game_Prompt(g);
    CHECK(strncmp(app_spoken(a), p, strlen(p)) == 0, "spoken '%s', prompt '%s'", app_spoken(a), p);
    snprintf(g->note, sizeof g->note, "a note");
    g->noteT = 600;
    app_draw(a, 960, 540);
    CHECK(strcmp(app_spoken(a), "a note") == 0, "a note should be spoken, got '%s'", app_spoken(a));
    g->noteT = 0;
    g->Wandering = true;
    app_draw(a, 960, 540);
    CHECK(app_spoken(a)[0] == 0, "wandering should be quiet, got '%s'", app_spoken(a));
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_shot_zoomed: a shot taken while the view is zoomed out is still written, at the normal view's size.
static void test_shot_zoomed(void) {
    const char *dir = getenv("TMPDIR");
    char path[1024];
    snprintf(path, sizeof path, "%s/prowalk_shot_zoomed.png", dir && dir[0] ? dir : "/tmp");
    remove(path);
    Game *g = game_New(7);
    g->Wandering = false;
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 3, path, NULL, false);
    g->Wide = true; // as on a hilltop; it holds for 30 s before the land may take it back
    AppInput in = {.cx = -100000, .cy = -100000};
    while (app_update(a, &in)) {
        app_draw(a, APP_W * 6, APP_H * 6);
    }
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL, "no shot at %s", path);
    if (f) {
        fclose(f);
        remove(path);
    }
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

// test_view_sizes: the view fills the window at the whole step nearest 270 game pixels on its short side, closer on a
// touch screen; a window at a whole multiple of 480 x 270 still gets exactly that.
static void test_view_sizes(void) {
    Game *g = game_New(7);
    SoundSynth *s = sound_New(7);
    App *a = app_new(g, s, 0, NULL, NULL, false);
    struct {
        bool touch;
        int sw, sh, w, h;
    } cases[] = {{false, 960, 540, 480, 270},  {false, 2880, 1620, 480, 270}, {false, 900, 520, 450, 260},
                 {false, 1280, 800, 426, 266}, {true, 1170, 2532, 234, 506},  {true, 2532, 1170, 506, 234}};
    for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        app_set_view(a, cases[i].touch, 0, 0, 0, 0);
        app_draw(a, cases[i].sw, cases[i].sh);
        bool d;
        const Image *img = app_texture(a, TEX_GAME, &d);
        CHECK(rect_dx(img->rect) == cases[i].w && rect_dy(img->rect) == cases[i].h, "%dx%d drew %dx%d, want %dx%d",
              cases[i].sw, cases[i].sh, rect_dx(img->rect), rect_dy(img->rect), cases[i].w, cases[i].h);
    }
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

int main(void) {
    RUN(test_view_sizes);
    RUN(test_title);
    RUN(test_spoken);
    RUN(test_shot_zoomed);
    RUN(test_look_buttons);
    RUN(test_key_notes);
    RUN(test_motion_choice);
    return TEST_END();
}
