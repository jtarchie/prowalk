// Port of go/art/trees.go: leaf-clump crowns, conifers and snow caps.
#include "art_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Each fma() is a fusion read off Go's arm64 assembly; clang's own contraction picks different products.
#pragma clang fp contract(off)

typedef struct {
    double x, y, r;
    double edge[12];
} clump;

static double clump_radius(const clump *c, double px, double py) {
    double a = art_atan2(py - c->y, px - c->x) / (2 * M_PI) + 0.5;
    double f = a * 12;
    int i = (int)f % 12;
    double t = fma(a, 12, -floor(f));
    return c->r * fma(c->edge[(i + 1) % 12], t, fma(c->edge[i], 1 - t, 1));
}

typedef struct {
    int w, h;
    const int *owner;
} ownerMap;

static int owner_at(const ownerMap *m, int x, int y) {
    if (x < 0 || y < 0 || x >= m->w || y >= m->h) {
        return -1;
    }
    return m->owner[y * m->w + x];
}

// paintClumps shades overlapping leaf clumps; later clumps sit on top and shade those beneath.
static void paintClumps(ArtSprite *s, const clump *cl, int ncl, const ArtRamp *r, uint64_t seed, double top,
                        double bottom) {
    int w = rect_dx(s->Img->rect), h = rect_dy(s->Img->rect);
    int *owner = xmalloc((size_t)w * (size_t)h * sizeof(int));
    for (int i = 0; i < w * h; i++) {
        owner[i] = -1;
    }
    for (int k = 0; k < ncl; k++) {
        const clump *c = &cl[k];
        for (int y = (int)fma(-c->r, 1.4, c->y); y <= (int)fma(c->r, 1.4, c->y); y++) {
            for (int x = (int)fma(-c->r, 1.4, c->x); x <= (int)fma(c->r, 1.4, c->x); x++) {
                if (x < 0 || y < 0 || x >= w || y >= h) {
                    continue;
                }
                double dx = (double)x + 0.5 - c->x, dy = (double)y + 0.5 - c->y;
                if (art_hypot(dx, dy) <= clump_radius(c, (double)x + 0.5, (double)y + 0.5)) {
                    owner[y * w + x] = k;
                }
            }
        }
    }
    ownerMap m = {w, h, owner};
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int k = owner_at(&m, x, y);
            if (k < 0) {
                continue;
            }
            const clump *c = &cl[k];
            double nx = ((double)x + 0.5 - c->x) / c->r, ny = ((double)y + 0.5 - c->y) / c->r;
            double nz = sqrt(fmax(0, fma(-ny, ny, fma(-nx, nx, 1))));
            double l = fma(nz, art_lz, -fma(ny, art_ly, nx * art_lx));
            double v = fma(l, 0.42, 0.38);
            v = fma(-(((double)y - top) / (bottom - top)), 0.32, v); // canopy underside sits in its own shade
            // leaf grain: 2px clusters
            v = fma(art_Rand01(seed, x / 2 + y % 2, y / 2) - 0.5, 0.22, v);
            // a clump stacked above casts a gap shadow onto this one
            for (int d = 1; d <= 2; d++) {
                int o = owner_at(&m, x + d / 2, y - d);
                if (o > k) {
                    v -= 0.34 / (double)d;
                    break;
                }
            }
            Color col = art_Ramp_Pick(r, v, x, y, 0.9);
            // selective outline: darkest colour only on the shadowed silhouette
            if (owner_at(&m, x, y + 1) < 0 || owner_at(&m, x + 1, y) < 0) {
                col = r->data[1];
            } else if (owner_at(&m, x, y - 1) < 0 && nx < 0.2) {
                col = art_Ramp_At(r, r->len - 2);
            }
            art_Sprite_set(s, x, y, col);
        }
    }
    // sparse sun-catching leaves on each clump's lit shoulder
    Rand rng = rand_pcg(seed, 99);
    for (int k = 0; k < ncl; k++) {
        const clump *c = &cl[k];
        for (int j = 0; j < (int)c->r / 2; j++) {
            double a = fma(rand_float64(&rng), 1.1, -2.3);
            double d = c->r * fma(rand_float64(&rng), 0.4, 0.45);
            int x = (int)fma(art_cos(a), d, c->x), y = (int)fma(art_sin(a), d, c->y);
            if (owner_at(&m, x, y) == k && owner_at(&m, x, y + 1) >= 0) {
                art_Sprite_set(s, x, y, r->data[r->len - 1]);
            }
        }
    }
    free(owner);
}

static void trunkW(ArtSprite *s, int cx, int base, int height, double k, Rand *rng) {
    for (int y = base - height; y <= base; y++) {
        double t = (double)(base - y) / (double)height;
        double hw = (2.6 - t) * k;
        if (base - y < 3) {
            hw =
                fma(k, 2.6 - t, (double)(3 - (base - y)) * 0.9); // root flare; Go fuses the product above into this add
        }
        int lean = (int)round(art_sin(t * 2.2) * 0.8);
        int x0 = cx - (int)hw + lean, x1 = cx + (int)ceil(hw) + lean;
        for (int x = x0; x <= x1; x++) {
            double u = (double)(x - x0) / fmax(1, (double)(x1 - x0));
            double v = fma(-u, 0.75, 0.85);
            if (art_Rand01(7, x, y / 3) < 0.18) {
                v -= 0.3; // bark furrows
            }
            Color c = art_Ramp_Pick(&art_Bark, v, x, y, 0.6);
            if (x == x1) {
                c = art_Bark.data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    // two limbs reaching into the crown, visible through gaps
    static const double dirs[2] = {-1, 1};
    for (int di = 0; di < 2; di++) {
        double dir = dirs[di];
        double x = (double)cx, y = (double)(base - height + 2);
        // Go re-rolls the bound every iteration, so the rng call stays in the condition.
        for (int i = 0; i < 7 + rand_intn(rng, 4); i++) {
            x = fma(dir, 0.8, x);
            y -= 1;
            art_Sprite_set(s, (int)x, (int)y, art_Bark.data[1]);
            art_Sprite_set(s, (int)x + 1, (int)y, art_Bark.data[2]);
        }
    }
}

// lower clumps draw first; keys are distinct, so any sort matches Go's unstable sort.Slice
static void sortClumps(clump *cl, int n) {
    for (int i = 1; i < n; i++) {
        clump c = cl[i];
        int j = i - 1;
        while (j >= 0 && cl[j].y < c.y) {
            cl[j + 1] = cl[j];
            j--;
        }
        cl[j + 1] = c;
    }
}

static ArtSprite *broadleaf(uint64_t seed, ArtRamp leaves, double k) {
    Rand rng = rand_pcg(seed, 1);
    int w = (int)(64 * k), h = (int)(72 * k);
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 3);
    int base = h - 3;
    int th = (int)((double)(12 + rand_intn(&rng, 6)) * k);
    trunkW(s, w / 2, base, th, k, &rng);
    double cx = (double)(w / 2); // NOLINT(bugprone-integer-division): Go centres on float64(w/2)
    double cy = fma(-12, k, (double)(base - th));
    double rx = fma(rand_float64(&rng), 5, 18) * k;
    double ry0 = fma(rand_float64(&rng), 3, 13), ry = ry0 * k;
    int n = (int)((double)(18 + rand_intn(&rng, 6)) * k * k);
    clump *cl = xcalloc((size_t)n, sizeof *cl);
    for (int i = 0; i < n; i++) {
        double a = rand_float64(&rng) * 2 * M_PI;
        double d = sqrt(rand_float64(&rng)) * 0.8;
        if (i < 3) {
            d = 0.15;
        }
        clump c = {0};
        c.x = fma(art_cos(a) * rx, d, cx);
        c.y = fma(art_sin(a) * ry, d, cy);
        c.r = fma(rand_float64(&rng), 3, 5) * fma(k - 1, 0.5, 1);
        for (int j = 0; j < 12; j++) {
            c.edge[j] = (rand_float64(&rng) - 0.5) * 0.3;
        }
        cl[i] = c;
    }
    sortClumps(cl, n);
    paintClumps(s, cl, n, &leaves, seed, fma(-ry0, k, cy) - 8, fma(ry0, k, cy) + 8); // Go fuses ry's product here
    free(cl);
    s->ShadowRX = (int)rx + 1;
    s->ShadowRY = (int)(5 * k);
    s->ShadowOX = (int)(5 * k);
    return s;
}

ArtSprite *art_Broadleaf(uint64_t seed, ArtRamp leaves) { return broadleaf(seed, leaves, 1); }

ArtSprite *art_GiantTree(uint64_t seed, ArtRamp leaves) { return broadleaf(seed, leaves, 1.7); }

ArtSprite *art_Bush(uint64_t seed, ArtRamp leaves) {
    Rand rng = rand_pcg(seed, 2);
    ArtSprite *s = art_newSprite(24, 18, 12, 16);
    clump cl[4];
    int n = 2 + rand_intn(&rng, 3);
    for (int i = 0; i < n; i++) {
        clump c = {0};
        c.x = fma(rand_float64(&rng) - 0.5, 9, 12);
        c.y = fma(rand_float64(&rng) - 0.5, 3, 11);
        c.r = 3.5 + rand_float64(&rng) * 2;
        for (int j = 0; j < 12; j++) {
            c.edge[j] = (rand_float64(&rng) - 0.5) * 0.35;
        }
        cl[i] = c;
    }
    sortClumps(cl, n);
    paintClumps(s, cl, n, &leaves, seed, 4, 17);
    if (rand_intn(&rng, 3) == 0) {
        for (int i = 0; i < 4; i++) {
            int x = 6 + rand_intn(&rng, 12);
            int y = 8 + rand_intn(&rng, 6);
            if (art_Sprite_opaque(s, x, y) && art_Sprite_opaque(s, x, y + 1)) {
                art_Sprite_set(s, x, y, art_hex("d8485a")); // berries
            }
        }
    }
    s->ShadowRX = 8;
    s->ShadowRY = 3;
    s->ShadowOX = 2;
    return s;
}

typedef struct {
    int y0, y1;
    double hw;
} tier;

ArtSprite *art_Conifer(uint64_t seed, bool snowy) {
    Rand rng = rand_pcg(seed, 3);
    ArtSprite *s = art_newSprite(40, 72, 20, 69);
    int height = 44 + rand_intn(&rng, 16);
    int top = 69 - height;
    for (int y = 69 - 6; y <= 69; y++) {
        for (int x = 19; x <= 21; x++) {
            art_Sprite_set(s, x, y, art_Ramp_At(&art_Bark, 3 - (x - 19)));
        }
    }
    int tiers = 4 + rand_intn(&rng, 2);
    tier ts[5];
    for (int i = 0; i < tiers; i++) {
        double f = (double)(i + 1) / (double)tiers;
        int y1 = top + (int)(f * (double)(height - 7));
        int y0 = y1 - (int)fma(f, 7, 9);
        if (i == 0) {
            y0 = top;
        }
        ts[i] = (tier){y0, y1, fma(rand_float64(&rng), 1.5, fma(f, 13, 4))};
    }
    // bottom tier first; upper tiers overlap it
    for (int i = tiers - 1; i >= 0; i--) {
        tier t = ts[i];
        for (int y = t.y0; y <= t.y1 + 2; y++) {
            double p = (double)(y - t.y0) / (double)(t.y1 - t.y0);
            double pw = art_pow(fmin(p, 1), 0.85), hw = t.hw * pw; // Go also fuses this product into two compares below
            for (int x = 20 - (int)hw - 1; x <= 20 + (int)hw + 1; x++) {
                double dx = (double)x + 0.5 - 20;
                // drooping, needle-ragged hem
                double hem = fma(fabs(dx) / t.hw, 2.5, (double)t.y1) + (double)(art_Hash(seed, x, i) % 3);
                if (fabs(dx) > fma(t.hw, pw, art_Rand01(seed, x, y) * 1.2) || (double)y > hem) {
                    continue;
                }
                double u = dx / fmax(hw, 1);
                double v = fma(art_Rand01(seed + 1, x / 2, y) - 0.5, 0.2, fma(-(p * p), 0.25, fma(-u, 0.38, 0.62)));
                if ((double)y > hem - 1.5) {
                    v -= 0.35; // underside of each tier
                }
                Color c = art_Ramp_Pick(&art_Pine, v, x, y, 0.8);
                if (snowy && (double)y > hem - 4.5 && (double)y < hem - 1 && u < 0.5 &&
                    art_Rand01(seed + 2, x, y) < 0.8) {
                    c = art_Ramp_Pick(&art_Snow, fma(-u, 0.3, 0.7), x, y, 0.6);
                }
                if (fabs(dx) >= fma(t.hw, pw, -0.5) && dx > 0) {
                    c = art_Pine.data[1];
                }
                art_Sprite_set(s, x, y, c);
            }
        }
    }
    s->ShadowRX = 10;
    s->ShadowRY = 4;
    s->ShadowOX = 4;
    return s;
}

ArtSprite *art_SnowCap(const ArtSprite *s) {
    Rect b = s->Img->rect;
    ArtSprite *out = xcalloc(1, sizeof *out);
    out->Img = image_new(b);
    out->AX = s->AX;
    out->AY = s->AY;
    out->ShadowRX = s->ShadowRX;
    out->ShadowRY = s->ShadowRY;
    out->ShadowOX = s->ShadowOX;
    memcpy(out->Img->pix, s->Img->pix, (size_t)s->Img->stride * (size_t)rect_dy(b));
    for (int y = 0; y < rect_dy(b); y++) {
        for (int x = 0; x < rect_dx(b); x++) {
            if (image_at(s->Img, x, y).a == 0) {
                continue;
            }
            for (int d = 1; d <= 3; d++) {
                if ((y - d < 0 || image_at(s->Img, x, y - d).a == 0) && (d == 1 || art_Bayer(x, y) > 0.4)) {
                    image_set(out->Img, x, y, art_Ramp_Pick(&art_Snow, fma(-(double)d, 0.15, 0.95), x, y, 0.08));
                    break;
                }
            }
        }
    }
    return out;
}
