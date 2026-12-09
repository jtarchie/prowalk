// Port of go/art/props.go: boulders, flowers, grasses, reeds, lilies, mushrooms, cacti and stumps.
#include "art_internal.h"

#include <math.h>

// Each fma() is a fusion read off Go's arm64 assembly; clang's own contraction picks different products.
#pragma clang fp contract(off)

typedef struct {
    double rx, ry, cx, cy;
    double bump[10];
} boulderShape;

static bool boulder_in(const boulderShape *b, int x, int y) {
    double dx = ((double)x + 0.5 - b->cx) / b->rx, dy = ((double)y + 0.5 - b->cy) / b->ry;
    if (dy > 0.75) {
        return false; // flat base sits on the ground
    }
    double a = (art_atan2(dy, dx) / (2 * M_PI) + 0.5) * 10;
    return fma(dy, dy, dx * dx) <= art_pow(1 + b->bump[(int)a % 10], 2);
}

// Go folds math.Pi/3 exactly before rounding once.
static const double piOver3 = 0x1.0c152382d7366p+0;

ArtSprite *art_Boulder(uint64_t seed, int size, bool mossy) {
    Rand rng = rand_pcg(seed, 4);
    int w = size * 2 + 4, h = size + size / 2 + 4;
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 2);
    boulderShape b = {0};
    b.rx = (double)size * fma(rand_float64(&rng), 0.2, 0.8);
    b.ry = (double)size * 0.7;
    b.cx = (double)w / 2;
    b.cy = fma(-(double)size, 0.7, (double)h - 2); // Go fuses ry's product here
    for (int i = 0; i < 10; i++) {
        b.bump[i] = (rand_float64(&rng) - 0.5) * 0.25;
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (!boulder_in(&b, x, y)) {
                continue;
            }
            double nx = ((double)x + 0.5 - b.cx) / b.rx, ny = ((double)y + 0.5 - b.cy) / b.ry;
            double nz = sqrt(fmax(0, fma(-ny, ny, fma(-nx, nx, 1))));
            double a = round(art_atan2(ny, nx) / piOver3); // six facets
            double fx = art_cos(a * M_PI / 3) * 0.7, fy = art_sin(a * M_PI / 3) * 0.7;
            if (nz > 0.75) {
                fx = 0; // flat lit crown
                fy = -0.3;
            }
            double v = fma(art_Rand01(seed, x / 2, y) - 0.5, 0.12, fma(-fma(fy, art_ly, fx * art_lx), 0.5, 0.5));
            Color c = art_Ramp_Pick(&art_Stone, v, x, y, 0.3);
            if (mossy && ny < -0.35 && art_Noise(seed, (double)x / 3, (double)y / 2) > 0.45) {
                c = art_Ramp_Pick(&art_Grass, fma(-nx, 0.2, 0.55), x, y, 0.5);
            }
            if (!boulder_in(&b, x, y + 1) || !boulder_in(&b, x + 1, y)) {
                c = art_Stone.data[1];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    // one hairline crack
    int x = (int)b.cx + rand_intn(&rng, 3) - 1, y = (int)fma(-b.ry, 0.5, b.cy);
    for (int i = 0; i < size / 2; i++) {
        if (boulder_in(&b, x, y) && boulder_in(&b, x, y + 1)) {
            art_Sprite_set(s, x, y, art_Stone.data[1]);
        }
        y++;
        x += rand_intn(&rng, 3) - 1;
    }
    s->ShadowRX = (int)b.rx + 1;
    s->ShadowRY = imax(2, size / 3);
    s->ShadowOX = 2;
    return s;
}

ArtSprite *art_Flowers(uint64_t seed) {
    Rand rng = rand_pcg(seed, 5);
    ArtSprite *s = art_newSprite(16, 12, 8, 10);
    const char *const *p = art_Petals[rand_intn(&rng, art_Petals_len)];
    Color dark = art_hex(p[0]), light = art_hex(p[1]);
    int n = 3 + rand_intn(&rng, 3);
    for (int k = 0; k < n; k++) {
        int x = 2 + rand_intn(&rng, 12);
        int y = 5 + rand_intn(&rng, 5);
        int stem = 2 + rand_intn(&rng, 2);
        for (int i = 1; i <= stem; i++) {
            art_Sprite_set(s, x, y - i + stem, art_Grass.data[2]);
        }
        art_Sprite_set(s, x + 1, y + stem - 1, art_Grass.data[3]); // leaf
        art_Sprite_set(s, x, y - 1, light);
        art_Sprite_set(s, x - 1, y, light);
        art_Sprite_set(s, x + 1, y, dark);
        art_Sprite_set(s, x, y + 1, dark);
        art_Sprite_set(s, x, y, art_hex("f6d27a"));
    }
    return s;
}

ArtSprite *art_Tuft(uint64_t seed, ArtRamp r, int sway) {
    Rand rng = rand_pcg(seed, 6);
    ArtSprite *s = art_newSprite(14, 12, 7, 11);
    int n = 7 + rand_intn(&rng, 4);
    for (int i = 0; i < n; i++) {
        int bx = 2 + i * 10 / n + rand_intn(&rng, 2);
        int hgt = 5 + rand_intn(&rng, 6) - iabs(i - n / 2) / 2;
        double lean = fma((double)sway, 0.3, (double)(rand_intn(&rng, 3) - 1) * 0.25);
        for (int j = 0; j < hgt; j++) {
            double t = (double)j / (double)hgt;
            int x = bx + (int)round(lean * (double)j * t * 1.6);
            Color c = art_Ramp_At(&r, 1 + (int)(t * 6)); // dark root to sunlit tip so tufts stand off the lawn
            art_Sprite_set(s, x, 11 - j, c);
        }
    }
    return s;
}

ArtSprite *art_Reeds(uint64_t seed, int sway) {
    Rand rng = rand_pcg(seed, 7);
    ArtSprite *s = art_newSprite(12, 18, 6, 16);
    int n = 3 + rand_intn(&rng, 2);
    for (int i = 0; i < n; i++) {
        int x = 2 + i * 3 + rand_intn(&rng, 2);
        int hgt = 9 + rand_intn(&rng, 6);
        for (int j = 0; j < hgt; j++) {
            int dx = (int)round((double)sway * (double)(j * j) / (double)(hgt * hgt));
            art_Sprite_set(s, x + dx, 16 - j, art_Ramp_At(&art_Grass, 2 + j * 3 / hgt));
            if (j > hgt - 5 && j < hgt - 1 && i % 2 == 0) {
                art_Sprite_set(s, x + dx, 16 - j, art_Ramp_At(&art_Bark, 2 + (j % 2)));
                art_Sprite_set(s, x + dx + 1, 16 - j, art_Bark.data[1]);
            }
        }
    }
    for (int x = 1; x <= 10; x++) {
        art_Sprite_set(s, x, 17, art_Water.data[5]); // waterline ripple
    }
    return s;
}

ArtSprite *art_LilyPad(uint64_t seed) {
    Rand rng = rand_pcg(seed, 8);
    ArtSprite *s = art_newSprite(10, 6, 5, 4);
    for (int y = 0; y < 6; y++) {
        for (int x = 0; x < 10; x++) {
            double dx = ((double)x + 0.5 - 5) / 4.2, dy = ((double)y + 0.5 - 3) / 2.2;
            if (fma(dy, dy, dx * dx) > 1 || (dy < 0 && fabs(dx) < 0.15)) {
                continue;
            }
            Color c = art_Ramp_At(&art_Leaf, 4);
            if (dy > 0.4 || dx > 0.5) {
                c = art_Leaf.data[2];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    if (rand_intn(&rng, 2) == 0) {
        art_Sprite_set(s, 4, 1, art_hex("f4a2c4"));
        art_Sprite_set(s, 5, 1, art_hex("eeeef6"));
        art_Sprite_set(s, 4, 0, art_hex("eeeef6"));
        art_Sprite_set(s, 5, 2, art_hex("c25a8a"));
    }
    return s;
}

static const Color capCols[] = {ART_RGB(0x5a1e2e), ART_RGB(0xa8343a), ART_RGB(0xd8584a), ART_RGB(0xf4e6d0)};

ArtSprite *art_Mushrooms(uint64_t seed) {
    Rand rng = rand_pcg(seed, 9);
    ArtSprite *s = art_newSprite(12, 9, 6, 8);
    const Color *cap = capCols;
    int n = 2 + rand_intn(&rng, 2);
    for (int k = 0; k < n; k++) {
        int x = 2 + rand_intn(&rng, 8);
        int hgt = 2 + rand_intn(&rng, 3);
        int r = 1 + rand_intn(&rng, 2);
        for (int j = 0; j < hgt; j++) {
            art_Sprite_set(s, x, 8 - j, art_Sand.data[4]);
        }
        int top = 8 - hgt;
        for (int dx = -r; dx <= r; dx++) {
            art_Sprite_set(s, x + dx, top, cap[2]);
            art_Sprite_set(s, x + dx, top + 1, cap[1]);
        }
        art_Sprite_set(s, x, top - 1, cap[2]);
        art_Sprite_set(s, x - r, top, cap[3]);
        art_Sprite_set(s, x + r, top + 1, cap[0]);
    }
    return s;
}

static const Color cactusCols[] = {ART_RGB(0x1c3330), ART_RGB(0x2a5242), ART_RGB(0x3f7550), ART_RGB(0x65985a),
                                   ART_RGB(0xa6c46e)};
static const ArtRamp cactusRamp = ART_RAMP_OF(cactusCols);

static void cactusCol(ArtSprite *s, int x0, int y0, int y1, int hw) {
    const ArtRamp *cr = &cactusRamp;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0 - hw; x <= x0 + hw; x++) {
            double u = (double)(x - x0) / (double)(hw + 1);
            Color c = art_Ramp_At(cr, 3 - (int)round((u + 0.3) * 2));
            if ((x - x0) % 2 == 0 && u < 0.5) {
                c = art_Ramp_At(cr, 4); // rib highlight
            }
            if (x == x0 + hw || y == y0) {
                c = cr->data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
}

ArtSprite *art_Cactus(uint64_t seed) {
    Rand rng = rand_pcg(seed, 10);
    ArtSprite *s = art_newSprite(18, 28, 9, 26);
    int hgt = 16 + rand_intn(&rng, 8);
    cactusCol(s, 9, 26 - hgt, 26, 2);
    static const int ds[2] = {-1, 1};
    for (int di = 0; di < 2; di++) {
        int d = ds[di];
        if (rand_intn(&rng, 3) == 0) {
            continue;
        }
        int ay = 26 - hgt / 2 - rand_intn(&rng, 4);
        for (int x = 9 + d * 3; x != 9 + d * 5; x += d) {
            art_Sprite_set(s, x, ay, cactusRamp.data[2]);
            art_Sprite_set(s, x, ay + 1, cactusRamp.data[1]);
        }
        int y0 = ay - 5 - rand_intn(&rng, 3);
        cactusCol(s, 9 + d * 5, y0, ay + 1, 1);
    }
    s->ShadowRX = 5;
    s->ShadowRY = 2;
    s->ShadowOX = 3;
    return s;
}

ArtSprite *art_Stump(uint64_t seed) {
    (void)seed;
    ArtSprite *s = art_newSprite(16, 12, 8, 10);
    for (int y = 3; y <= 10; y++) {
        for (int x = 3; x <= 12; x++) {
            double u = (double)(x - 3) / 9;
            Color c = art_Ramp_Pick(&art_Bark, fma(-u, 0.7, 0.8), x, y, 0.5);
            if (x == 12) {
                c = art_Bark.data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    art_Sprite_set(s, 2, 10, art_Bark.data[2]);
    art_Sprite_set(s, 13, 10, art_Bark.data[1]);
    for (int y = 1; y <= 4; y++) {
        for (int x = 3; x <= 12; x++) {
            double dx = ((double)x + 0.5 - 8) / 5, dy = ((double)y + 0.5 - 3) / 2;
            double d = art_hypot(dx, dy);
            if (d > 1) {
                continue;
            }
            Color c = art_Sand.data[3];
            if ((int)(d * 4) % 2 == 1) {
                c = art_Sand.data[2];
            }
            if (d > 0.85) {
                c = art_Bark.data[2];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    s->ShadowRX = 6;
    s->ShadowRY = 2;
    s->ShadowOX = 2;
    return s;
}
