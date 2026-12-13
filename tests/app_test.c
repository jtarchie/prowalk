#include "app.h"
#include "test.h"

// ink counts pixels of the trail under the name on the card layer: no card or hint shares that colour.
static int ink(App *a, int sw, int sh) {
    app_draw(a, sw, sh);
    bool dirty;
    const Image *ui = app_texture(a, TEX_UI, &dirty);
    int w = rect_dx(ui->rect), h = rect_dy(ui->rect), n = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *p = ui->pix + image_off(ui, x, y);
            n += p[0] == 0xd9 && p[1] == 0xae && p[2] == 0x72 && p[3] == 0xff;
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
    app_free(a);
    game_Game_free(g);
    sound_Synth_free(s);
}

int main(void) {
    RUN(test_title);
    return TEST_END();
}
