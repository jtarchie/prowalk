// Port of go/art/terrain.go: the heightfield renderer and every ground colour.
#include "art_internal.h"

#include <math.h>
#include <stdlib.h>

// strata bands a red wall by height, so a band runs level along the wall whatever the column's top
static Color strata(int wx, int h, double down) {
    double g = ((double)h + (art_Noise(61, (double)wx / 40, (double)h / 9) - 0.5) * 3) / 7;
    int band = (int)floor(g);
    double ink = (art_Noise(62, (double)wx / 5, (double)h / 1.5) - 0.5) * 0.1 - down * 0.25;
    const ArtRamp *r = art_Hash(63, band, 0) % 3 == 0 ? &art_Slick : &art_RedSand;
    return art_Ramp_Pick(r, 0.6 + ink + (double)(band & 1) * 0.06, wx, h, 0.3);
}

// redGround is red sand or slickrock seen from above; a steep slope is a wall, so it wears the wall's strata.
static Color redGround(ArtSample s, int wx, int wy, double dx, double dy, double lit, double wob) {
    if (fabs(dy) > 2.2 || fabs(dx) > 3) {
        return strata(wx, (int)s.H, 0.2);
    }
    if (s.Kind == art_KRedSand) {
        double v = 0.58 + lit * 0.9 + wob + (art_Noise(64, (double)wx / 18, (double)wy / 14) - 0.5) * 0.12;
        return art_Ramp_Pick(&art_RedSand, v, wx, wy, 0.2);
    }
    // smooth domes: broad soft light and faint cross-bedding lines
    double v = 0.56 + lit * 1.3 + (art_Noise(65, (double)wx / 26, (double)wy / 20) - 0.5) * 0.14;
    if (art_posmod(wy + (int)(art_Noise(66, (double)wx / 30, (double)wy / 30) * 40), 9) == 0) {
        v -= 0.06;
    }
    return art_Ramp_Pick(&art_Slick, v, wx, wy, 0.15);
}

Color art_BankColor(ArtKind k, int wx, int f, int span, int h) {
    if (art_KindRed(k)) {
        return strata(wx, h, (double)f / (double)span);
    }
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
    case art_KRedSand:
    case art_KSlick:
        return redGround(s, wx, wy, dx, dy, lit, wob);
    case art_KSand: {
        double v = 0.62 + lit * 0.6 + wob;
        if (art_Rand01(13, wx, wy) < 0.04) {
            v -= 0.2;
        }
        return art_Ramp_Pick(&art_Sand, v, wx, wy, 0);
    }
    case art_KRock: {
        // warm granite: plum in shade, honey where the sun lands, with thin ledges and their lit lips across it
        static const Color granite_[] = {ART_RGB(0x4a3a52), ART_RGB(0x695a6e), ART_RGB(0x8c7e86),
                                         ART_RGB(0xb0a294), ART_RGB(0xd0c0a4), ART_RGB(0xeadcbc)};
        static const ArtRamp granite = ART_RAMP_OF(granite_);
        double v = (art_Noise(14, (double)wx / 6, (double)wy / 5) - 0.5) * 0.3 + lit * 1.3 + 0.55;
        double ledge = art_Noise(15, (double)wx / 11, (double)wy / 1.6);
        if (ledge > 0.74) { // a ledge's shadow, over about a sixth of the rock: twice that read busier than the grass
            v -= 0.22;
        } else if (ledge > 0.7) { // and its lit lip
            v += 0.12;
        }
        return art_Ramp_Pick(&granite, v, wx, wy, 0.35);
    }
    case art_KSnow:
        // broad slope light plus slow drifts; plum in shade, cream where the sun lands
        return art_Ramp_Pick(&art_Snow, (art_Noise(31, (double)wx / 7, (double)wy / 7) - 0.5) * 0.12 + lit * 1.6 + 0.66,
                             wx, wy, 0.18);
    case art_KIce: {
        double v = (art_Noise(32, (double)wx / 14, (double)wy / 3) - 0.5) * 0.3 + 0.6;
        if (art_Hash(33, floor_div(wx, 9), wy) % 41 == 0) {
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
    uint64_t h = art_Hash(21, floor_div(wx, 6), floor_div(wy, 5));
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
    int row = floor_div(wy, 7);
    if (art_posmod(wy, 7) == 0 && art_Hash(19, 0, row) % 3 == 0) {
        const int per = 53;
        int off = (int)(t * (double)per) + (int)(art_Hash(17, 0, row) % (uint64_t)per);
        if (art_posmod(wx + off, per) < 2 + (int)(art_Hash(18, floor_div(wx + off, per), row) % 3)) {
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
