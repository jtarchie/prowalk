// Port of go/art/trees.go: leaf-clump crowns, conifers and snow caps.
#include "art_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double x, y, r;
    double edge[12];
} clump;

static double clump_radius(const clump *c, double px, double py) {
    double a = atan2(py - c->y, px - c->x) / (2 * M_PI) + 0.5;
    double f = a * 12;
    int i = (int)f % 12;
    double t = a * 12 - floor(f);
    return c->r * (c->edge[(i + 1) % 12] * t + c->edge[i] * (1 - t) + 1);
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
        for (int y = (int)(c->y - c->r * 1.4); y <= (int)(c->r * 1.4 + c->y); y++) {
            for (int x = (int)(c->x - c->r * 1.4); x <= (int)(c->r * 1.4 + c->x); x++) {
                if (x < 0 || y < 0 || x >= w || y >= h) {
                    continue;
                }
                double dx = (double)x + 0.5 - c->x, dy = (double)y + 0.5 - c->y;
                if (hypot(dx, dy) <= clump_radius(c, (double)x + 0.5, (double)y + 0.5)) {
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
            double nz = sqrt(fmax(0, 1 - nx * nx - ny * ny));
            double l = nz * art_lz - (ny * art_ly + nx * art_lx);
            double v = l * 0.42 + 0.38;
            v -= ((double)y - top) / (bottom - top) * 0.32; // canopy underside sits in its own shade
            // leaf grain: 2px clusters
            v += (art_Rand01(seed, x / 2 + y % 2, y / 2) - 0.5) * 0.22;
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
            double a = rand_float64(&rng) * 1.1 - 2.3;
            double d = c->r * (rand_float64(&rng) * 0.4 + 0.45);
            int x = (int)(cos(a) * d + c->x), y = (int)(sin(a) * d + c->y);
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
            hw += (double)(3 - (base - y)) * 0.9; // root flare
        }
        int lean = (int)round(sin(t * 2.2) * 0.8);
        int x0 = cx - (int)hw + lean, x1 = cx + (int)ceil(hw) + lean;
        for (int x = x0; x <= x1; x++) {
            double u = (double)(x - x0) / fmax(1, (double)(x1 - x0));
            double v = 0.85 - u * 0.75;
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
            x += dir * 0.8;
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
    double cy = (double)(base - th) - 12 * k;
    double rx = (rand_float64(&rng) * 5 + 18) * k;
    double ry = (rand_float64(&rng) * 3 + 13) * k;
    int n = (int)((double)(18 + rand_intn(&rng, 6)) * k * k);
    clump *cl = xcalloc((size_t)n, sizeof *cl);
    for (int i = 0; i < n; i++) {
        double a = rand_float64(&rng) * 2 * M_PI;
        double d = sqrt(rand_float64(&rng)) * 0.8;
        if (i < 3) {
            d = 0.15;
        }
        clump c = {0};
        c.x = cx + cos(a) * rx * d;
        c.y = cy + sin(a) * ry * d;
        c.r = (rand_float64(&rng) * 3 + 5) * ((k - 1) * 0.5 + 1);
        for (int j = 0; j < 12; j++) {
            c.edge[j] = (rand_float64(&rng) - 0.5) * 0.3;
        }
        cl[i] = c;
    }
    sortClumps(cl, n);
    paintClumps(s, cl, n, &leaves, seed, cy - ry - 8, cy + ry + 8);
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
        c.x = (rand_float64(&rng) - 0.5) * 9 + 12;
        c.y = (rand_float64(&rng) - 0.5) * 3 + 11;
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
        int y0 = y1 - (int)(f * 7 + 9);
        if (i == 0) {
            y0 = top;
        }
        ts[i] = (tier){y0, y1, rand_float64(&rng) * 1.5 + f * 13 + 4};
    }
    // bottom tier first; upper tiers overlap it
    for (int i = tiers - 1; i >= 0; i--) {
        tier t = ts[i];
        for (int y = t.y0; y <= t.y1 + 2; y++) {
            double p = (double)(y - t.y0) / (double)(t.y1 - t.y0);
            double hw = t.hw * pow(fmin(p, 1), 0.85);
            for (int x = 20 - (int)hw - 1; x <= 20 + (int)hw + 1; x++) {
                double dx = (double)x + 0.5 - 20;
                // drooping, needle-ragged hem
                double hem = (double)t.y1 + fabs(dx) / t.hw * 2.5 + (double)(art_Hash(seed, x, i) % 3);
                if (fabs(dx) > hw + art_Rand01(seed, x, y) * 1.2 || (double)y > hem) {
                    continue;
                }
                double u = dx / fmax(hw, 1);
                double v = (art_Rand01(seed + 1, x / 2, y) - 0.5) * 0.2 + 0.62 - u * 0.38 - p * p * 0.25;
                if ((double)y > hem - 1.5) {
                    v -= 0.35; // underside of each tier
                }
                Color c = art_Ramp_Pick(&art_Pine, v, x, y, 0.8);
                if (snowy && (double)y > hem - 4.5 && (double)y < hem - 1 && u < 0.5 &&
                    art_Rand01(seed + 2, x, y) < 0.8) {
                    c = art_Ramp_Pick(&art_Snow, 0.7 - u * 0.3, x, y, 0.6);
                }
                if (fabs(dx) >= hw - 0.5 && dx > 0) {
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
                    image_set(out->Img, x, y, art_Ramp_Pick(&art_Snow, 0.95 - (double)d * 0.15, x, y, 0.08));
                    break;
                }
            }
        }
    }
    return out;
}

static const Color juniper_[] = {ART_RGB(0x2a2838), ART_RGB(0x344040), ART_RGB(0x42564a), ART_RGB(0x5a6e54),
                                 ART_RGB(0x7a8a64)};
static const ArtRamp juniperR = ART_RAMP_OF(juniper_);
static const Color sage_[] = {ART_RGB(0x4a4a50), ART_RGB(0x6a7066), ART_RGB(0x8a967e), ART_RGB(0xaab49a),
                              ART_RGB(0xc8ceb4)};
static const ArtRamp sageR = ART_RAMP_OF(sage_);

// Juniper is squat and wind-bent: two or three twisted grey stems from one root, dark tufts low and wide.
ArtSprite *art_Juniper(uint64_t seed) {
    Rand rng = rand_pcg(seed, 41);
    ArtSprite *s = art_newSprite(34, 26, 17, 24);
    int lean = rand_intn(&rng, 2) ? 1 : -1;
    clump cl[6];
    int n = 0;
    int stems = 2 + rand_intn(&rng, 2);
    for (int k = 0; k < stems; k++) {
        double x = 17, dir = (k - (stems - 1) / 2.0) * 0.6 + lean * 0.3;
        int top = 12 + rand_intn(&rng, 5);
        for (int y = 24; y >= top; y--) {
            x += dir * (rand_float64(&rng) < 0.6 ? 1 : 0);
            art_Sprite_set(s, (int)x, y, art_Ramp_At(&art_Bark, y > 21 ? 1 : 2 + k % 2));
        }
        for (int j = 0; j < 2 && n < 6; j++) {
            clump c = {0};
            c.x = x + (rand_float64(&rng) - 0.5) * 6;
            c.y = top - 1 + (rand_float64(&rng) - 0.5) * 4;
            c.r = 2.8 + rand_float64(&rng) * 1.8;
            for (int e = 0; e < 12; e++) {
                c.edge[e] = (rand_float64(&rng) - 0.5) * 0.6;
            }
            cl[n++] = c;
        }
    }
    sortClumps(cl, n);
    paintClumps(s, cl, n, &juniperR, seed, 6, 18);
    s->ShadowRX = 10;
    s->ShadowRY = 3;
    s->ShadowOX = 2;
    return s;
}

// Sage is a low silver-green mound of many small tufts, paler than any bush of the green lands.
ArtSprite *art_Sage(uint64_t seed) {
    Rand rng = rand_pcg(seed, 42);
    ArtSprite *s = art_newSprite(18, 12, 9, 11);
    clump cl[4];
    int n = 3 + rand_intn(&rng, 2);
    for (int i = 0; i < n; i++) {
        clump c = {0};
        c.x = (rand_float64(&rng) - 0.5) * 8 + 9;
        c.y = (rand_float64(&rng) - 0.5) * 2 + 8;
        c.r = 2.2 + rand_float64(&rng) * 1.3;
        for (int j = 0; j < 12; j++) {
            c.edge[j] = (rand_float64(&rng) - 0.5) * 0.6;
        }
        cl[i] = c;
    }
    sortClumps(cl, n);
    paintClumps(s, cl, n, &sageR, seed, 4, 11);
    return s;
}

// Hoodoo is a pillar of soft red rock pinched at several waists under a rounded pale cap, lit from the left.
ArtSprite *art_Hoodoo(uint64_t seed) {
    Rand rng = rand_pcg(seed, 43);
    int h = 26 + rand_intn(&rng, 22);
    double w = 3.5 + rand_float64(&rng) * 2;
    double waves = 2 + rand_float64(&rng) * 1.5, ph = rand_float64(&rng) * 6;
    ArtSprite *s = art_newSprite(26, h + 10, 13, h + 8);
    int base = h + 8, capY = base - h;
    for (int y = capY + 2; y <= base; y++) {
        double u = (double)(base - y) / h;
        double hw = w * (1.35 - 0.35 * u) * (0.8 + 0.25 * sin(u * waves * 2 * M_PI + ph)) +
                    (art_Noise(seed, 0, (double)y / 2.5) - 0.5) * 1.2;
        int band = (y + (int)(seed % 7)) / 3;
        const ArtRamp *r = art_Hash(seed, band, 1) % 3 == 0 ? &art_Slick : &art_RedSand;
        for (int x = (int)floor(13 - hw); x <= (int)ceil(13 + hw); x++) {
            double t = (x - (13 - hw)) / (2 * hw);
            art_Sprite_set(s, x, y, art_Ramp_Pick(r, 0.8 - t * 0.5, x, y, 0.2));
        }
    }
    double cw = w * 1.1 + 1.5, ch = 2.6;
    for (int y = capY - 3; y <= capY + 3; y++) {
        for (int x = 0; x < 26; x++) {
            double dx = (x - 13) / cw, dy = (y - capY) / ch;
            if (dx * dx + dy * dy > 1) {
                continue;
            }
            art_Sprite_set(s, x, y, art_Ramp_Pick(&art_Stone, 0.72 - dx * 0.25 - dy * 0.2, x, y, 0.2));
        }
    }
    s->ShadowRX = (int)w + 3;
    s->ShadowRY = 3;
    s->ShadowOX = 3;
    return s;
}

static const Color varnish_[] = {ART_RGB(0x2e1e22), ART_RGB(0x42282a), ART_RGB(0x5a3630), ART_RGB(0x744634)};
static const ArtRamp varnish = ART_RAMP_OF(varnish_);

// rockGlyph pecks one figure through the varnish: X is a pecked pixel, anything else is left dark
static void rockGlyph(ArtSprite *s, int x0, int y0, const char *const *rows, int n, Color c) {
    for (int y = 0; y < n; y++) {
        for (int x = 0; rows[y][x]; x++) {
            if (rows[y][x] == 'X' && image_at(s->Img, x0 + x, y0 + y).a) {
                art_Sprite_set(s, x0 + x, y0 + y, c);
            }
        }
    }
}

// RockArt is a rounded sandstone boulder whose face is dark with desert varnish, figures pecked through it to the
// pale rock: bighorns, a figure with raised arms, a spiral, a row of dots.
ArtSprite *art_RockArt(uint64_t seed) {
    enum { W = 34, H = 24 };
    ArtSprite *s = art_newSprite(W, H, W / 2, H - 2);
    double rx = 15.5, ry = 10.5, cx = (double)W / 2, cy = (double)(H - 2) - ry * 0.85;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            double u = (x + 0.5 - cx) / rx, v = (y + 0.5 - cy) / ry;
            double lump = (art_Noise(seed, x / 4.0, y / 4.0) - 0.5) * 0.25;
            if (u * u + (v < 0 ? v * v : v * v * 0.2) > 1 + lump || y > H - 2) {
                continue;
            }
            double top = -sqrt(fmax(0, 1 + lump - u * u)); // the outline's height above the middle at this column
            Color c = art_Ramp_Pick(&art_RedSand, 0.78 - u * 0.3 - (v - top) * 0.2, x, y, 0.2);
            if (v < top + 0.25) {
                c = art_Ramp_Pick(&art_Slick, 0.75 - u * 0.2, x, y, 0.2); // the sunlit crown
            } else if (fabs(u + 0.05) < 0.58 && v < 0.45 + (double)(art_Hash(seed, x, 7) % 5) * 0.1) {
                c = art_Ramp_Pick(&varnish, 0.3 + (v - top) * 0.25, x, y, 0.25); // the varnished panel, drips below
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    Color peck = ART_RGB(0xdcae82);
    static const char *const sheep[] = {"XX...", "X.XXX", ".XXXX", ".X.X."};
    static const char *const man[] = {"X.X.X", ".XXX.", "..X..", ".X.X."};
    static const char *const spiral[] = {"XXXX", "X..X", "X.XX", "X..."};
    int flip = (int)(seed % 2) * 12; // two layouts, so the panels are not all alike
    rockGlyph(s, 6 + flip, 9, sheep, 4, peck);
    rockGlyph(s, 12 - flip / 2, 11, sheep, 4, peck);
    rockGlyph(s, 19 - flip, 8, man, 4, peck);
    rockGlyph(s, 8 + flip / 2, 15, spiral, 4, peck);
    for (int i = 0; i < 4; i++) {
        art_Sprite_set(s, 15 + i * 2 - flip / 2, 17, peck); // a row of dots, a count nobody can read now
    }
    s->ShadowRX = 15;
    s->ShadowRY = 3;
    s->ShadowOX = 3;
    return s;
}

// OreCart is a miner's rusted ore cart, left on a stub of track by the cabin.
ArtSprite *art_OreCart(uint64_t seed) {
    static const Color rust_[] = {ART_RGB(0x3a2224), ART_RGB(0x6a3428), ART_RGB(0x9a4e2e), ART_RGB(0xc07440)};
    static const ArtRamp rust = ART_RAMP_OF(rust_);
    ArtSprite *s = art_newSprite(16, 11, 8, 10);
    for (int y = 1; y <= 7; y++) {
        int inset = (7 - y) / 3; // the bin flares out toward its rim
        for (int x = 1 + (2 - inset); x <= 14 - (2 - inset); x++) {
            double u = (double)(x - 1) / 13;
            Color c = art_Ramp_Pick(&rust, y == 1 ? 0.9 : 0.7 - u * 0.4, x, y, 0.3);
            if (y == 1 && x > 3 && x < 12) {
                c = art_Ramp_Pick(&art_RedSand, 0.4, x, y, 0.3); // a load of ore it never delivered
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    for (int k = 0; k < 2; k++) {
        int cx = k ? 11 : 4;
        for (int y = 7; y <= 10; y++) {
            for (int x = cx - 1; x <= cx + 1; x++) {
                art_Sprite_set(s, x, y, art_Stone.data[x == cx && y == 8 ? 3 : 0]);
            }
        }
    }
    (void)seed;
    s->ShadowRX = 8;
    s->ShadowRY = 2;
    return s;
}
