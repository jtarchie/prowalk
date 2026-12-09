// Port of go/art/boat.go: docks and the rowboat.
#include "art_internal.h"

#include <math.h>
#include <string.h>

// Each fma() is a fusion read off Go's arm64 assembly; clang's own contraction picks different products.
#pragma clang fp contract(off)

ArtSprite *art_Dock(uint64_t seed, int dir) {
    (void)seed;
    ArtSprite *s;
    if (dir % 2 == 0) {
        int w = art_DockLen + 2;
        int ax = 0;
        if (dir == 2) {
            ax = w - 1;
        }
        s = art_newSprite(w, 8, ax, 7);
        for (int x = 0; x < w; x++) {
            for (int y = 0; y <= 2; y++) {
                Color c = art_Ramp_Pick(&art_Bark, fma(-(double)y, 0.12, 0.75), x, y, 0.2);
                if (x % 4 == 3) {
                    c = art_Bark.data[2]; // seams between planks
                }
                art_Sprite_set(s, x, y, c);
            }
            art_Sprite_set(s, x, 3, art_Bark.data[1]);
        }
        const int posts[3] = {1, w / 2, w - 2};
        for (int i = 0; i < 3; i++) {
            for (int y = 4; y <= 7; y++) {
                art_Sprite_set(s, posts[i], y, art_Bark.data[1 - imin(1, y / 7)]);
            }
        }
    } else {
        int h = art_DockLen * 3 / 4 + 5;
        s = art_newSprite(13, h, 6, h - 1);
        for (int y = 0; y < h - 4; y++) {
            for (int x = 1; x <= 11; x++) {
                Color c = art_Ramp_Pick(&art_Bark, fma(-(double)(x - 1), 0.035, 0.8), x, y, 0.2);
                if (y % 3 == 2) {
                    c = art_Bark.data[2];
                }
                if (x == 11) {
                    c = art_Bark.data[1];
                }
                art_Sprite_set(s, x, y, c);
            }
        }
        for (int y = h - 4; y < h; y++) {
            art_Sprite_set(s, 1, y, art_Bark.data[1]);
            art_Sprite_set(s, 11, y, art_Bark.data[0]);
        }
    }
    s->ShadowRX = 0;
    s->ShadowRY = 0;
    s->ShadowOX = 0;
    return s;
}

static const char *const hull[9] = {
    "....................", "....................", "..bbbbbbbbbbbbbbbb..",
    ".biiiiiiiiiiiiiiiib.", "bBBBBBBBBBBBBBBBBBBB", ".hhhhhhhhhhhhhhhhhh.",
    "..hhhhhhhhhhhhhhhh..", "....HHHHHHHHHHHH....", "....................",
};

ArtSprite *art_Rowboat(int oar) {
    ArtSprite *s = art_newSprite(20, 9, 10, 7);
    for (int y = 0; y < 9; y++) {
        const char *row = hull[y];
        int n = (int)strlen(row);
        for (int x = 0; x < n; x++) {
            switch (row[x]) {
            case 'b':
                art_Sprite_set(s, x, y, art_Bark.data[2]);
                break;
            case 'i':
                art_Sprite_set(s, x, y, art_Bark.data[0]);
                break;
            case 'B':
                art_Sprite_set(s, x, y, art_Bark.data[4]);
                break;
            case 'h':
                art_Sprite_set(s, x, y, art_Ramp_Pick(&art_Bark, fma(-(double)(y - 5), 0.15, 0.6), x, y, 0.2));
                break;
            case 'H':
                art_Sprite_set(s, x, y, art_Bark.data[1]);
                break;
            }
        }
    }
    if (oar != 0) {
        // the near oar sweeps from the oarlock down to a blade in the water, ahead or behind
        int bx = 10 + oar * 6;
        for (int i = 0; i <= 4; i++) {
            art_Sprite_set(s, 10 + (bx - 10) * i / 4, 4 + i, art_Bark.data[1]);
        }
        art_Sprite_set(s, bx, 8, art_Water.data[4]);
        art_Sprite_set(s, bx + 1, 8, art_Water.data[4]);
    }
    return s;
}
