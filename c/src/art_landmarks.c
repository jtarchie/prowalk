// Port of go/art/landmarks.go: standing stones, towers, benches, shrines, signposts, cairns and hollow logs.
#include "art_internal.h"

#include <math.h>

// Each fma() is a fusion read off Go's arm64 assembly; clang's own contraction picks different products.
#pragma clang fp contract(off)

ArtSprite *art_StandingStone(uint64_t seed) {
    Rand rng = rand_pcg(seed, 20);
    int w = 7 + rand_intn(&rng, 3);
    int h = 14 + rand_intn(&rng, 7);
    ArtSprite *s = art_newSprite(w + 4, h + 3, (w + 4) / 2, h + 1);
    double lean = (rand_float64(&rng) - 0.5) * 0.25;
    for (int y = 0; y < h + 1; y++) {
        double t = (double)y / (double)h;
        double hw = fma((double)w / 2, fma(0.25, t, 0.75), -0.5);
        double cx = fma((double)(w + 4), 0.5, lean * (double)(h - y));
        int top = 2 + (int)(art_Rand01(seed, 0, 0) * 2);
        for (int x = (int)(cx - hw); x <= (int)(cx + hw); x++) {
            if (y < top && (x == (int)(cx - hw) || x == (int)(cx + hw))) {
                continue; // rounded crown
            }
            double u = ((double)x - cx) / fmax(hw, 1);
            double v = fma(art_Rand01(seed + 1, x / 2, y / 2) - 0.5, 0.14, fma(-t, 0.12, fma(-u, 0.32, 0.62)));
            if (y < top + 1) {
                v += 0.15;
            }
            Color c = art_Ramp_Pick(&art_Stone, v, x, y, 0.3);
            if (art_Noise(seed + 2, (double)x / 2.5, (double)y / 3) > 0.66 && u < 0.3) {
                c = art_Ramp_At(&art_Grass, 3 + (int)(art_Bayer(x, y) * 1.8)); // lichen and moss on the shaded lee
            }
            if (x == (int)(cx + hw) || y == h) {
                c = art_Stone.data[1];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    s->ShadowRX = w / 2 + 2;
    s->ShadowRY = 2;
    s->ShadowOX = 3;
    return s;
}

ArtSprite *art_Tower(uint64_t seed) {
    enum { w = 34, h = 66 };
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 2);
    double cx = (double)w / 2, r = 12.5;
    int base = h - 3;
    for (int x = (int)(cx - r); x <= (int)(cx + r); x++) {
        double u = ((double)x + 0.5 - cx) / r;
        if (fabs(u) > 1) {
            continue;
        }
        int top = 8 + (int)(art_Hash(seed, x / 3, 0) % 12); // broken parapet
        if (x % 5 == 0) {
            top += 2;
        }
        int curve = (int)round(sqrt(fma(-u, u, 1)) * 3); // the round base bulges toward the viewer
        for (int y = top; y <= base + curve; y++) {
            int row = (y - top) / 4;
            bool joint = (x + row * 3) % 7 == 0;
            double v = fma(art_Rand01(seed + 1, x / 3, row) - 0.5, 0.1, fma(-u, 0.36, 0.54));
            if ((y - top) % 4 == 0 || joint) {
                v -= 0.18; // mortar
            }
            if (y < top + 2) {
                v += 0.12;
            }
            Color c = art_Ramp_Pick(&art_Stone, v, x, y, 0.25);
            if (art_Noise(seed + 3, (double)x / 4, (double)y / 5) > 0.62 && (double)y > (double)base * 0.45 &&
                u < 0.2) {
                c = art_Ramp_Pick(&art_Leaf, fma(art_Rand01(seed + 4, x, y), 0.2, fma(-u, 0.3, 0.35)), x, y,
                                  0.4); // ivy
            }
            if (fabs(u) > 0.96 && u > 0) {
                c = art_Stone.data[1];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    for (int y = 26; y < 34; y++) { // slit window
        art_Sprite_set(s, (int)cx - 1, y, art_Stone.data[0]);
        art_Sprite_set(s, (int)cx, y, art_Stone.data[0]);
    }
    for (int y = base - 9; y <= base + 2; y++) { // arched door
        for (int x = (int)cx - 3; x <= (int)cx + 3; x++) {
            if (y < base - 6 && fabs((double)x + 0.5 - cx) > (double)(y - (base - 10))) {
                continue;
            }
            art_Sprite_set(s, x, y, art_Bark.data[0]);
        }
    }
    Rand rng = rand_pcg(seed, 21);
    for (int i = 0; i < 7; i++) { // rubble at the foot
        int x = (int)(cx - r) + rand_intn(&rng, (int)(2 * r) + 6) - 3;
        int y = base + 1 + rand_intn(&rng, 2);
        art_Sprite_set(s, x, y, art_Stone.data[3]);
        art_Sprite_set(s, x + 1, y, art_Stone.data[2]);
    }
    s->ShadowRX = 16;
    s->ShadowRY = 5;
    s->ShadowOX = 6;
    return s;
}

ArtSprite *art_Bench(uint64_t seed) {
    (void)seed;
    ArtSprite *s = art_newSprite(20, 12, 10, 10);
    for (int x = 2; x <= 17; x++) {
        art_Sprite_set(s, x, 1, art_Bark.data[3]);
        art_Sprite_set(s, x, 2, art_Bark.data[2]);
        art_Sprite_set(s, x, 5, art_Bark.data[4]);
        art_Sprite_set(s, x, 6, art_Bark.data[3]);
        art_Sprite_set(s, x, 7, art_Bark.data[1]);
    }
    static const int legs[2] = {3, 16};
    for (int li = 0; li < 2; li++) {
        int x = legs[li];
        for (int y = 3; y <= 10; y++) {
            if (y == 3 || y == 4) {
                art_Sprite_set(s, x, y, art_Bark.data[2]);
                continue;
            }
            if (y > 7) {
                art_Sprite_set(s, x, y, art_Bark.data[1]);
            }
        }
    }
    s->ShadowRX = 9;
    s->ShadowRY = 2;
    s->ShadowOX = 2;
    return s;
}

static void shrineBox(ArtSprite *s, uint64_t seed, int x0, int y0, int x1, int y1, double v, bool mossy) {
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            double u = (double)(x - x0) / (double)imax(1, x1 - x0);
            Color c = art_Ramp_Pick(&art_Stone, fma(-u, 0.3, v), x, y, 0.3);
            if (mossy && y == y0 && art_Hash(seed, x, y) % 3 != 0) {
                c = art_Ramp_At(&art_Grass, 4);
            }
            if (x == x1 || y == y1) {
                c = art_Stone.data[1];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
}

ArtSprite *art_Shrine(uint64_t seed) {
    ArtSprite *s = art_newSprite(14, 22, 7, 20);
    shrineBox(s, seed, 3, 17, 10, 20, 0.6, false);
    shrineBox(s, seed, 5, 11, 8, 16, 0.65, false);
    shrineBox(s, seed, 2, 6, 11, 10, 0.7, false);
    shrineBox(s, seed, 1, 3, 12, 5, 0.8, true);
    shrineBox(s, seed, 5, 1, 8, 2, 0.75, true);
    for (int y = 7; y <= 9; y++) {
        for (int x = 5; x <= 8; x++) {
            art_Sprite_set(s, x, y, art_hex("f6c86a"));
        }
    }
    art_Sprite_set(s, 6, 8, art_hex("fff0b0"));
    s->ShadowRX = 6;
    s->ShadowRY = 2;
    s->ShadowOX = 2;
    return s;
}

ArtSprite *art_Signpost(uint64_t seed) {
    (void)seed;
    ArtSprite *s = art_newSprite(16, 18, 8, 16);
    for (int y = 2; y <= 16; y++) {
        art_Sprite_set(s, 7, y, art_Bark.data[3]);
        art_Sprite_set(s, 8, y, art_Bark.data[1]);
    }
    for (int x = 2; x <= 12; x++) {
        art_Sprite_set(s, x, 4, art_Bark.data[4]);
        art_Sprite_set(s, x, 5, art_Bark.data[2]);
    }
    art_Sprite_set(s, 1, 5, art_Bark.data[2]);
    for (int x = 4; x <= 14; x++) {
        art_Sprite_set(s, x, 8, art_Bark.data[3]);
        art_Sprite_set(s, x, 9, art_Bark.data[1]);
    }
    art_Sprite_set(s, 15, 8, art_Bark.data[2]);
    s->ShadowRX = 4;
    s->ShadowRY = 1;
    s->ShadowOX = 2;
    return s;
}

ArtSprite *art_Cairn(uint64_t seed) {
    ArtSprite *s = art_newSprite(12, 14, 6, 13);
    int y = 13;
    static const int widths[5] = {9, 7, 6, 4, 3};
    for (int i = 0; i < 5; i++) {
        int w = widths[i];
        int h = 3 - i / 3;
        int off = (int)(art_Hash(seed, i, 0) % 3) - 1;
        int x0 = (12 - w) / 2 + off * imin(1, i);
        for (int yy = y - h + 1; yy <= y; yy++) {
            for (int x = x0; x < x0 + w; x++) {
                double u = (double)(x - x0) / (double)imax(1, w - 1);
                Color c =
                    art_Ramp_Pick(&art_Stone, fma(-(double)(yy - (y - h + 1)), 0.1, fma(-u, 0.35, 0.75)), x, yy, 0.3);
                if (yy == y || x == x0 + w - 1) {
                    c = art_Stone.data[1];
                }
                art_Sprite_set(s, x, yy, c);
            }
        }
        y -= h;
    }
    s->ShadowRX = 5;
    s->ShadowRY = 2;
    s->ShadowOX = 1;
    return s;
}

ArtSprite *art_HollowLog(uint64_t seed) {
    int w = 30 + (int)(seed % 3) * 2, h = 13;
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 1);
    for (int x = 2; x < w - 6; x++) {
        for (int y = 2; y < h - 1; y++) {
            double v = fma(-((double)(y - 2) / (double)(h - 3)), 0.75, 0.85);
            Color c = art_Ramp_Pick(&art_Bark, v, x, y, 0.3);
            if ((x * 5 + y * 3) % 11 == 0) {
                c = art_Bark.data[1]; // furrows in the bark
            }
            if (y <= 4 && art_Noise(seed, (double)x / 4, (double)y) > 0.45) {
                c = art_Ramp_Pick(&art_Grass, fma((double)(4 - y), 0.1, 0.55), x, y, 0.3); // moss along the top
            }
            if (y == h - 2) {
                c = art_Bark.data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    int cx = w - 7, cy = h / 2 + 1;
    for (int y = 1; y < h; y++) {
        for (int x = w - 12; x < w; x++) {
            double d = art_hypot((double)(x - cx) / 5.5, (double)(y - cy) / 5.5);
            if (d < 0.55) {
                art_Sprite_set(s, x, y, (Color){0x2a, 0x1e, 0x2a, 255});
            } else if (d < 0.8) {
                art_Sprite_set(s, x, y, art_Bark.data[1]);
            } else if (d < 1) {
                art_Sprite_set(s, x, y, art_Bark.data[4]);
            }
        }
    }
    s->ShadowRX = w / 2 - 2;
    s->ShadowRY = 3;
    s->ShadowOX = 2;
    return s;
}
