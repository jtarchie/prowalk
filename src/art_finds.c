// The rare places' flat props: things that look the same from every side, so one picture serves all four views.
#include "art_internal.h"

// Column is one pillar of a ruined hall: whole with its capital, or broken off short.
ArtSprite *art_Column(uint64_t seed) {
    enum { w = 13, h = 42, foot = 39, mid = w / 2 };
    ArtSprite *s = art_newSprite(w, h, w / 2, foot);
    bool whole = seed % 3 == 0;
    int top = whole ? 6 : 16 + (int)((seed >> 8) % 14);
    for (int y = top; y <= foot; y++) {
        bool plinth = y > foot - 3;
        int hw = plinth ? 5 : 3;
        for (int x = mid - hw; x <= mid + hw; x++) {
            int jag = whole ? 0 : (int)(art_Hash(seed, x, 0) % 4); // a broken top is ragged
            if (y < top + jag) {
                continue;
            }
            double u = (double)(x - mid) / (double)hw;
            double v = 0.66 - u * 0.3 + (art_Rand01(seed + 1, x, y / 5) - 0.5) * 0.1;
            if (!plinth && x % 2 == 0) {
                v -= 0.1; // fluting
            }
            if ((foot - y) % 9 == 0) {
                v -= 0.16; // the joints between its drums
            }
            Color c = art_Ramp_Pick(&art_Stone, v, x, y, 0.25);
            if (art_Noise(seed + 3, (double)x / 3, (double)y / 4) > 0.66 && u < 0.4) {
                c = art_Ramp_Pick(&art_Leaf, 0.38, x, y, 0.4); // ivy
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    for (int y = top - 3; whole && y < top; y++) { // the capital
        for (int x = mid - 5; x <= mid + 5; x++) {
            art_Sprite_set(s, x, y,
                           art_Ramp_Pick(&art_Stone, y == top - 3 ? 0.86 : 0.7 - (double)(x - mid) * 0.04, x, y, 0.2));
        }
    }
    s->ShadowRX = 7;
    s->ShadowRY = 3;
    s->ShadowOX = 3;
    return s;
}

// Steam is the wisps over a hot spring; the pool itself is painted into the ground.
ArtSprite *art_Steam(uint64_t seed) {
    ArtSprite *s = art_newSprite(30, 30, 15, 27);
    for (int k = 0; k < 4; k++) {
        double bx = 5 + k * 6 + (art_Rand01(seed + 5, k, 0) - 0.5) * 3;
        int tall = 14 + (int)(art_Hash(seed + 6, k, 0) % 9);
        for (int j = 0; j < tall; j++) {
            int y = 26 - j - (k % 2) * 3;
            double lean = sin((double)j / 3.2 + k * 1.7) * 2.2 + (double)j * 0.12;
            int hw = j > tall - 4 ? 0 : 1;
            for (int x = (int)(bx + lean) - hw; x <= (int)(bx + lean) + hw; x++) {
                if (art_Bayer(x, y) < 0.72 - (double)j / (double)tall * 0.45) {
                    art_Sprite_set(s, x, y, art_hex(j > tall / 2 ? "e6ecf0" : "f8fbfa"));
                }
            }
        }
    }
    return s;
}

const Point art_LighthouseLamp = {0, -63};

ArtSprite *art_Lighthouse(uint64_t seed) {
    enum { w = 30, h = 82 };
    static const Color white[4] = {ART_RGB(0x8a8090), ART_RGB(0xb4acae), ART_RGB(0xdcd6cc), ART_RGB(0xf6f1e6)};
    static const Color red[4] = {ART_RGB(0x6a2830), ART_RGB(0x963a36), ART_RGB(0xc2503c), ART_RGB(0xde7450)};
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 4);
    double cx = (double)w / 2;
    for (int y = h - 12; y < h; y++) { // the rock it stands on
        double t = (double)(y - (h - 12)) / 11, hw = 7 + 7 * sqrt(t);
        for (int x = (int)(cx - hw); x <= (int)(cx + hw); x++) {
            double u = ((double)x - cx) / hw;
            if (y > h - 3 && fabs(u) > 0.8) {
                continue;
            }
            double v = 0.6 - u * 0.3 - t * 0.15 + (art_Rand01(seed, x / 2, y / 2) - 0.5) * 0.2;
            art_Sprite_set(s, x, y, art_Ramp_Pick(&art_Stone, v, x, y, 0.3));
        }
    }
    for (int y = 22; y <= h - 10; y++) { // the tapered tower, two red bands
        double t = (double)(y - 22) / (double)(h - 32), hw = 4.6 + 2.6 * t;
        bool band = (y > 30 && y < 40) || (y > 52 && y < 62);
        for (int x = (int)ceil(cx - hw - 0.5); x <= (int)floor(cx + hw - 0.5); x++) {
            double u = ((double)x + 0.5 - cx) / hw;
            int i = u < -0.45 ? 3 : u < 0.15 ? 2 : u < 0.65 ? 1 : 0;
            if (i > 0 && art_Bayer(x, y) > 0.8 && u > -0.45) {
                i--;
            }
            art_Sprite_set(s, x, y, band ? red[i] : white[i]);
        }
    }
    for (int y = h - 17; y <= h - 11; y++) { // door
        for (int x = (int)cx - 2; x <= (int)cx + 1; x++) {
            if (y != h - 17 || (x != (int)cx - 2 && x != (int)cx + 1)) {
                art_Sprite_set(s, x, y, art_Bark.data[0]);
            }
        }
    }
    art_Sprite_set(s, (int)cx - 1, 46, art_Bark.data[0]);
    art_Sprite_set(s, (int)cx - 1, 47, art_Bark.data[0]);
    for (int x = (int)cx - 7; x <= (int)cx + 6; x++) { // gallery
        art_Sprite_set(s, x, 20, art_Bark.data[1]);
        art_Sprite_set(s, x, 21, art_Bark.data[0]);
        if (x % 2 == 0) {
            art_Sprite_set(s, x, 18, art_Bark.data[1]);
            art_Sprite_set(s, x, 19, art_Bark.data[1]);
        }
    }
    for (int y = 11; y <= 19; y++) { // the lamp room
        for (int x = (int)cx - 4; x <= (int)cx + 3; x++) {
            bool bar = x == (int)cx - 4 || x == (int)cx + 3 || x == (int)cx - 1;
            art_Sprite_set(s, x, y, bar ? art_Bark.data[0] : art_hex(y < 14 ? "fff0b0" : "f6c86a"));
        }
    }
    for (int y = 4; y <= 10; y++) { // roof
        int hw = y - 4;
        for (int x = (int)cx - 1 - hw; x <= (int)cx + hw; x++) {
            art_Sprite_set(s, x, y, red[x < (int)cx - 1 ? 2 : x < (int)cx + 2 ? 1 : 0]);
        }
    }
    art_Sprite_set(s, (int)cx - 1, 2, art_Bark.data[0]);
    art_Sprite_set(s, (int)cx - 1, 3, art_Bark.data[0]);
    s->ShadowRX = 14;
    s->ShadowRY = 4;
    s->ShadowOX = 6;
    return s;
}

// FruitTree is the ordinary leafy tree in fruit, so an orchard belongs with the woods around it.
ArtSprite *art_FruitTree(uint64_t seed) {
    ArtSprite *s = art_Broadleaf(seed, art_Leaf);
    int w = rect_dx(s->Img->rect), h = rect_dy(s->Img->rect);
    for (int y = 3; y < h * 6 / 10; y += 2) {
        for (int x = 2; x < w - 2; x += 2) {
            if (art_Hash(seed + 40, x / 2, y / 2) % 11 == 0 && art_Sprite_opaque(s, x, y) &&
                art_Sprite_opaque(s, x + 1, y + 1) && art_Sprite_opaque(s, x - 1, y - 1)) {
                art_Sprite_set(s, x, y, art_hex("e8604a"));
                art_Sprite_set(s, x + 1, y, art_hex("b83a38"));
                art_Sprite_set(s, x, y + 1, art_hex("b83a38"));
                art_Sprite_set(s, x + 1, y + 1, art_hex("8a2a34"));
            }
        }
    }
    return s;
}
