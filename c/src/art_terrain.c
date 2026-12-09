// Port of go/art/terrain.go: the heightfield renderer and every ground colour.
#include "art_internal.h"

#include <math.h>
#include <stdlib.h>

ArtDepth *art_Terrain(Image *dst, ArtWorldFn world, void *ctx, int ox, int oy, double t, int maxH) {
    art_init();
    int w = rect_dx(dst->rect), h = rect_dy(dst->rect);
    ArtDepth *d = xmalloc(sizeof *d);
    d->W = w;
    d->Row = xcalloc((size_t)w * (size_t)h, sizeof(int32_t));
    int nearRow = (int)((double)(oy + h + maxH) / art_Squash) + 2;
    for (int sx = 0; sx < w; sx++) {
        int wx = sx + ox;
        int top = h;
        for (int wy = nearRow; top > 0; wy--) {
            double base = (double)wy * art_Squash - (double)oy;
            if (base < 0) {
                break; // every farther row projects above the frame
            }
            if (base - (double)maxH >= (double)top) {
                continue;
            }
            ArtSample s = world(ctx, wx, wy);
            int y = (int)floor(base - fmax2(s.H, s.WaterH));
            if (y >= top) {
                continue;
            }
            Color c;
            if (s.WaterH > s.H) {
                c = art_WaterColor(s.WaterH - s.H, wx, wy, t);
            } else {
                double dx = world(ctx, wx + 2, wy).H - world(ctx, wx - 2, wy).H;
                double dy = world(ctx, wx, wy + 2).H - world(ctx, wx, wy - 2).H;
                c = art_LandColor(s, wx, wy, dx, dy);
            }
            int span = top - y;
            for (int py = imax(y, 0); py < top && py < h; py++) {
                Color cc = c;
                if (s.WaterH <= s.H && span > 3 && py > y + 1) {
                    cc = art_BankColor(s.Kind, wx, py - y, span); // steep near-face: exposed earth
                }
                image_set(dst, sx, py, cc);
                d->Row[py * w + sx] = (int32_t)wy;
            }
            top = y;
        }
    }
    return d;
}

Color art_BankColor(ArtKind k, int wx, int f, int span) {
    const ArtRamp *r = &art_Dirt;
    switch (k) {
    case art_KRock:
        r = &art_Stone;
        break;
    case art_KSnow:
        r = &art_Snow; // drifted banks, not bare rock
        break;
    default:
        break;
    }
    if (k == art_KSnow) {
        return art_Ramp_Pick(r, 0.72 - (double)f / (double)span * 0.3, wx, f,
                             0.15); // drifts are smooth, no strata
    }
    // soft layered earth: wandering strata, no per-column hatching
    double v = (art_Noise(24, (double)wx / 6, (double)f / 2.5) - 0.5) * 0.16 + 0.62 - (double)f / (double)span * 0.22;
    return art_Ramp_Pick(r, v, wx, f, 0.4);
}

Color art_LandColor(ArtSample s, int wx, int wy, double dx, double dy) {
    // slope light from the upper-left sun, banded so hills read as soft painted forms
    double lit = fmax2(-0.26, fmin2(0.26, (dx * 0.6 + dy * 0.3) * 0.11));
    // band edges wander with low-frequency noise instead of a dither grid, so fields read painted
    double wob = (art_Noise(27, (double)wx / 5, (double)wy / 4) - 0.5) * 0.06;
    switch (s.Kind) {
    case art_KSand: {
        double v = 0.62 + lit * 0.6 + wob;
        if (art_Rand01(13, wx, wy) < 0.04) {
            v -= 0.2;
        }
        return art_Ramp_Pick(&art_Sand, v, wx, wy, 0);
    }
    case art_KRock:
        return art_Ramp_Pick(
            &art_Stone, (art_Noise(14, (double)wx / 6, (double)wy / 5) - 0.5) * 0.25 + lit * 0.7 + 0.55, wx, wy, 0.4);
    case art_KSnow:
        // broad slope light plus slow drifts; plum in shade, cream where the sun lands
        return art_Ramp_Pick(&art_Snow, (art_Noise(31, (double)wx / 7, (double)wy / 7) - 0.5) * 0.12 + lit * 1.6 + 0.66,
                             wx, wy, 0.18);
    case art_KIce: {
        double v = (art_Noise(32, (double)wx / 14, (double)wy / 3) - 0.5) * 0.3 + 0.6;
        if (art_Hash(33, art_floorDiv(wx, 9), wy) % 41 == 0) {
            v += 0.25; // a pale crack line in the ice
        }
        return art_Ramp_Pick(&art_Ice, v, wx, wy, 0.1);
    }
    }
    double v = 0.38 + s.Lush * 0.22 + lit + wob;
    if (s.Kind == art_KMeadow) {
        v += 0.08;
    }
    // sparse blade marks only: the hill bands carry the form
    uint64_t h = art_Hash(21, art_floorDiv(wx, 6), art_floorDiv(wy, 5));
    if (h % 100 < 7 && art_posmod(wx, 6) == (int)((h >> 8) % 6)) {
        switch (art_posmod(wy, 5) - (int)((h >> 12) % 2)) {
        case 0:
        case 1:
            v += 0.13;
            break;
        }
    }
    // themes meet in a ragged patchwork rather than a gradient, keeping every pixel on a ramp
    const ArtRamp *r = &art_Grass;
    if ((art_Noise(29, (double)wx / 7, (double)wy / 5) - 0.5) * 0.7 + s.Gold > 0.5) {
        r = &art_GoldGrass;
    }
    Color c = art_Ramp_Pick(r, v, wx, wy, 0);
    if (s.Frost > 0) {
        // a smooth silvering plus rime in small clumps; per-pixel noise here read as speckle
        c = art_Frosted(c, 0.25 * s.Frost);
        if (art_Noise(71, (double)wx / 3, (double)wy / 2) < s.Frost * 0.8) {
            c = art_Frosted(c, 0.35 * s.Frost + 0.25);
        }
    }
    return c;
}

const Color art_FrostColor = {0xee, 0xea, 0xf2, 255};

static uint8_t frostMix(uint8_t a, uint8_t b, double k) { return f2u8(((double)b - (double)a) * k + (double)a); }

Color art_Frosted(Color c, double k) {
    return (Color){frostMix(c.r, art_FrostColor.r, k), frostMix(c.g, art_FrostColor.g, k),
                   frostMix(c.b, art_FrostColor.b, k), 255};
}

Color art_WaterColor(double depth, int wx, int wy, double t) {
    return art_WaterColorN(depth, wx, wy, t, art_WaterNoise(wx, wy));
}

double art_WaterNoise(int wx, int wy) { return art_Noise(28, (double)wx / 7, (double)wy / 4); }

Color art_WaterColorN(double depth, int wx, int wy, double t, double n) {
    const double tau = 2 * M_PI;
    double v = 0.42 - fmin2(depth, 14) * 0.016;
    if (depth < 4) {
        v += 0.12;
    }
    // slow swell: periodic in t so a GIF loop has no seam
    v += art_sinT((double)wy * 0.09 + tau * t + (double)wx * 0.045) * 0.04;
    // glints: short dashes that travel exactly one pattern period per loop
    int row = art_floorDiv(wy, 7);
    if (art_posmod(wy, 7) == 0 && art_Hash(19, 0, row) % 3 == 0) {
        const int per = 53;
        int off = (int)(t * (double)per) + (int)(art_Hash(17, 0, row) % (uint64_t)per);
        if (art_posmod(wx + off, per) < 2 + (int)(art_Hash(18, art_floorDiv(wx + off, per), row) % 3)) {
            v += 0.22;
        }
    }
    // lapping foam line that breathes with the loop; only the shallowest water reaches it, so skip the sine elsewhere
    if (depth < 0.75 && depth < 0.3 * art_sinT((double)wy * 0.13 + tau * t + (double)wx * 0.21) + 0.45) {
        return art_Water.data[art_Water.len - 1];
    }
    return art_Ramp_Pick(&art_Water, (n - 0.5) * 0.1 + v, wx, wy, 0);
}

Color art_PathColor(double gold, double wood, int wx, int wy, double dx, double dy, double edge) {
    double lit = fmax2(-0.2, fmin2(0.2, (dx * 0.6 + dy * 0.3) * 0.1));
    double speck = art_Rand01(34, wx, wy);
    double v = 0.6 + lit - edge * edge * 0.18;
    if (wood > 0.55) {
        if (speck < 0.12) {
            return art_Ramp_Pick(&art_Pine, v - 0.1, wx, wy, 0);
        }
        return art_Ramp_Pick(&art_Bark, v, wx, wy, 0);
    }
    if (gold > 0.5) {
        if (speck < 0.1) {
            return art_Ramp_Pick(&art_Stone, v + 0.1, wx, wy, 0);
        }
        return art_Ramp_Pick(&art_Sand, v + 0.08, wx, wy, 0);
    }
    if (speck < 0.06) {
        return art_Ramp_Pick(&art_Stone, v, wx, wy, 0);
    }
    return art_Ramp_Pick(&art_Dirt, v + 0.08, wx, wy, 0);
}

Color art_Darken(Color c, double k) {
    return (Color){f2u8((double)c.r * (1 - k * 0.5)), f2u8((double)c.g * (1 - k * 0.6)),
                   f2u8((double)c.b * (1 - k * 0.32)), 255};
}

static double sinTable[4096];

void art_initSin(void) {
    for (int i = 0; i < 4096; i++) {
        sinTable[i] = sin((double)i / 4096 * 2 * M_PI);
    }
}

double art_sinT(double a) {
    int64_t i = (int64_t)(a * (4096 / (2 * M_PI))) & 4095; // two's complement wraps negatives into range
    return sinTable[i];
}
