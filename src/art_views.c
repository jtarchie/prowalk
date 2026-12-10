// The props that light the night.
#include "art_internal.h"

#include <math.h>

ArtSprite *art_LanternPost(bool lit) {
    ArtSprite *s = art_newSprite(11, 24, 3, 23);
    for (int y = 3; y < 24; y++) {
        art_Sprite_set(s, 2, y, art_Bark.data[3]);
        art_Sprite_set(s, 3, y, art_Bark.data[1]);
    }
    for (int x = 2; x <= 8; x++) {
        art_Sprite_set(s, x, 2, art_Bark.data[3]);
        art_Sprite_set(s, x, 3, art_Bark.data[1]);
    }
    art_Sprite_set(s, 8, 4, art_Bark.data[0]);
    Color glass = art_Stone.data[2], core = art_Stone.data[3];
    if (lit) {
        glass = art_hex("f6c86a");
        core = art_hex("fff0b0");
    }
    for (int y = 6; y <= 10; y++) {
        for (int x = 6; x <= 10; x++) {
            Color c = glass;
            if (x == 6 || x == 10 || y == 6 || y == 10) {
                c = art_Bark.data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    art_Sprite_set(s, 8, 5, art_Bark.data[0]);
    art_Sprite_set(s, 8, 8, core);
    art_Sprite_set(s, 7, 8, core);
    s->ShadowRX = 3;
    s->ShadowRY = 1;
    s->ShadowOX = 1;
    return s;
}

const Point art_LanternGlow = {5, -15};

static const char *const flames[3][6] = {
    {"...o...", "..oy...", "..yyo..", ".oyWyo.", ".oyWyo.", "..oyo.."},
    {"....o..", "...yo..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
    {".......", "..o.o..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
};

// flame paints flame shape f with its top-left at (x0,y0).
static void flame(ArtSprite *s, int f, int x0, int y0) {
    const Color o = art_hex("dc6a3a"), yl = art_hex("f6c86a"), wh = art_hex("fff0b0");
    for (int y = 0; y < 6; y++) {
        const char *row = flames[f % 3][y];
        for (int x = 0; row[x] != '\0'; x++) {
            switch (row[x]) {
            case 'o':
                art_Sprite_set(s, x0 + x, y0 + y, o);
                break;
            case 'y':
                art_Sprite_set(s, x0 + x, y0 + y, yl);
                break;
            case 'W':
                art_Sprite_set(s, x0 + x, y0 + y, wh);
                break;
            }
        }
    }
}

ArtSprite *art_Torch(int f) {
    ArtSprite *s = art_newSprite(7, 22, 3, 21);
    for (int y = 8; y < 22; y++) {
        art_Sprite_set(s, 3, y, art_Bark.data[2]);
    }
    for (int y = 7; y <= 9; y++) {
        for (int x = 2; x <= 4; x++) {
            art_Sprite_set(s, x, y, art_Bark.data[0]);
        }
    }
    if (f < 0) {
        return s;
    }
    flame(s, f, 0, 1);
    return s;
}

ArtSprite *art_Campfire(int f) {
    ArtSprite *s = art_newSprite(13, 11, 6, 9);
    for (int x = 2; x <= 10; x++) { // two logs crossed
        art_Sprite_set(s, x, 8 - iabs(x - 6) / 3, art_Bark.data[2]);
        art_Sprite_set(s, x, 7 + iabs(x - 6) / 3, art_Bark.data[1]);
    }
    for (int i = 0; i < 8; i++) { // the stone ring, squashed to lie on the ground
        double a = (double)i / 8 * 2 * M_PI;
        int x = 6 + (int)(5.5 * cos(a)), y = 8 + (int)(2.2 * sin(a));
        art_Sprite_set(s, x, y, art_Stone.data[3]);
        art_Sprite_set(s, x + 1, y, art_Stone.data[1]);
    }
    if (f < 0) {
        art_Sprite_set(s, 6, 7, art_Stone.data[2]);
        return s;
    }
    flame(s, f, 3, 1);
    s->ShadowRX = 0;
    s->ShadowRY = 0;
    s->ShadowOX = 0;
    return s;
}
