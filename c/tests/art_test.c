#include "art.h"
#include "art_internal.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

static void golden_s(FILE *f, char *buf, size_t n) {
    char fmt[32];
    snprintf(fmt, sizeof fmt, " s %%%zu[^\n]", n - 1);
    if (fscanf(f, fmt, buf) != 1) {
        fputs("golden: expected a string line\n", stderr);
        exit(1);
    }
}

static uint64_t pack(Color c) { return (uint64_t)c.r << 24 | (uint64_t)c.g << 16 | (uint64_t)c.b << 8 | (uint64_t)c.a; }

// Go and C round floats differently: relative error above 1, absolute below it, where cancellation leaves tiny values.
#define FLOAT_TOL 1e-9
static long nfloat, ninexact;
static double maxerr;

static void chkf(double got, double want, const char *what, int i) {
    nfloat++;
    if (got == want) {
        return;
    }
    ninexact++;
    maxerr = fmax(maxerr, fabs(got - want) / fmax(1, fmax(fabs(got), fabs(want))));
    CHECK(near(got, want, FLOAT_TOL), "%s %d: got %.17g want %.17g", what, i, got, want);
}

static void report_floats(const char *name) {
    fprintf(stderr, "  %s: %ld floats, %ld not bit-exact, max err %.3g\n", name, nfloat, ninexact, maxerr);
    nfloat = ninexact = 0;
    maxerr = 0;
}

// An image passes when at most frac of its pixels differ, each by at most delta per channel: float-rounding flips only.
typedef struct {
    double frac;
    int delta;
} PixBound;

typedef struct {
    int bad, worst, fx, fy;
} PixDiff;

static const ArtRamp *const allRamps[] = {&art_Grass, &art_GoldGrass, &art_Leaf, &art_Autumn, &art_Pine, &art_Bark,
                                          &art_Dirt,  &art_Stone,     &art_Sand, &art_Water,  &art_Snow, &art_Ice};

// A rounding flip at a dither threshold moves a pixel one ramp step, so the largest such step bounds a pixel's delta.
static int rampStep(void) {
    int step = 0;
    for (size_t r = 0; r < sizeof allRamps / sizeof allRamps[0]; r++) {
        for (int i = 1; i < allRamps[r]->len; i++) {
            Color a = allRamps[r]->data[i - 1], b = allRamps[r]->data[i];
            step = imax(step, imax(iabs(a.r - b.r), imax(iabs(a.g - b.g), iabs(a.b - b.b))));
        }
    }
    return step;
}

// Flips are rare (0 seen on arm64); 0.5% leaves headroom for other libms while a broken sprite or region still fails.
static PixBound flipBound(void) { return (PixBound){0.005, rampStep()}; }

static PixDiff diffPix(const Image *img, const uint8_t *want, int w, int h) {
    int bad = 0, worst = 0, fx = -1, fy = -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *g = img->pix + image_off(img, img->rect.min.x + x, img->rect.min.y + y);
            const uint8_t *e = want + ((size_t)y * (size_t)w + (size_t)x) * 4;
            if (memcmp(g, e, 4) != 0) {
                if (bad == 0) {
                    fx = x;
                    fy = y;
                }
                bad++;
                for (int k = 0; k < 4; k++) {
                    worst = imax(worst, iabs((int)g[k] - (int)e[k]));
                }
            }
        }
    }
    return (PixDiff){bad, worst, fx, fy};
}

static bool withinBound(PixDiff d, int npix, PixBound b) {
    return (double)d.bad <= b.frac * (double)npix && (d.bad == 0 || d.worst <= b.delta);
}

static void checkGoldenImage(const char *name, const Image *img, PixBound b) {
    int w = 0, h = 0;
    uint8_t *want = golden_rgba(name, &w, &h);
    CHECK(rect_dx(img->rect) == w && rect_dy(img->rect) == h, "%s: size %dx%d, want %dx%d", name, rect_dx(img->rect),
          rect_dy(img->rect), w, h);
    if (rect_dx(img->rect) == w && rect_dy(img->rect) == h) {
        PixDiff d = diffPix(img, want, w, h);
        fprintf(stderr, "  %s: %d/%d pixels differ (%.3f%%), max channel delta %d\n", name, d.bad, w * h,
                100.0 * d.bad / (w * h), d.worst);
        CHECK(withinBound(d, w * h, b), "%s: %d pixels differ, worst %d, first at (%d,%d)", name, d.bad, d.worst, d.fx,
              d.fy);
    }
    free(want);
}

static void test_noise(void) {
    FILE *f = golden_open("core/noise.txt");
    for (int i = 0; i < 200; i++) {
        int x = i * 37 - 3000, y = i * -53 + 1700;
        CHECK(art_Hash((uint64_t)i, x, y) == golden_u(f), "Hash %d", i);
        CHECK(art_Rand01(9, x, y) == golden_f(f), "Rand01 %d", i);
        double fx = (double)x * 0.0137, fy = (double)y * 0.0211;
        chkf(art_Noise((uint64_t)i, fx, fy), golden_f(f), "Noise", i);
        chkf(art_FBM((uint64_t)i, fx, fy, 4), golden_f(f), "FBM", i);
    }
    report_floats("Noise/FBM");
    fclose(f);
}

static const ArtRamp *rampByName(const char *n) {
    static const struct {
        const char *name;
        const ArtRamp *r;
    } rs[] = {{"Grass", &art_Grass},
              {"GoldGrass", &art_GoldGrass},
              {"Leaf", &art_Leaf},
              {"Autumn", &art_Autumn},
              {"Pine", &art_Pine}};
    for (size_t i = 0; i < sizeof rs / sizeof rs[0]; i++) {
        if (strcmp(rs[i].name, n) == 0) {
            return rs[i].r;
        }
    }
    fprintf(stderr, "unknown ramp %s\n", n);
    exit(1);
}

static int colorN, colorBad, colorWorst;
static void checkColor(FILE *f, Color c, const char *what, int i) {
    uint64_t want = golden_u(f);
    colorN++;
    if (pack(c) != want) {
        if (getenv("ART_COLORS")) {
            fprintf(stderr, "%s %d: got %08llx want %08llx\n", what, i, (unsigned long long)pack(c),
                    (unsigned long long)want);
        }
        for (int k = 0; k < 32; k += 8) {
            colorWorst = imax(colorWorst, iabs((int)(pack(c) >> k & 255) - (int)(want >> k & 255)));
        }
        colorBad++;
    }
}

static void test_color(void) {
    FILE *f = golden_open("art/color.txt");
    colorN = colorBad = colorWorst = 0;
    for (size_t ri = 0; ri < sizeof allRamps / sizeof allRamps[0]; ri++) {
        const ArtRamp *r = allRamps[ri];
        CHECK(r->len == golden_i(f), "ramp %zu len", ri);
        for (int i = -2; i < r->len + 2; i++) {
            checkColor(f, art_Ramp_At(r, i), "Ramp.At", i);
        }
        for (int i = 0; i < 60; i++) {
            int x = i * 7 - 200, y = i * -5 + 33;
            checkColor(f, art_Ramp_Pick(r, (double)i / 50 - 0.1, x, y, (double)(i % 5) * 0.25), "Ramp.Pick", i);
        }
    }
    char buf[64];
    for (int i = 0; i < art_Petals_len; i++) {
        for (int j = 0; j < 2; j++) {
            golden_s(f, buf, sizeof buf);
            CHECK(strcmp(buf, art_Petals[i][j]) == 0, "petal %d/%d", i, j);
        }
    }
    checkColor(f, art_FrostColor, "FrostColor", 0);
    CHECK(art_LanternGlow.x == golden_i(f) && art_LanternGlow.y == golden_i(f), "LanternGlow");
    CHECK(art_DockLen == golden_i(f), "DockLen");
    CHECK(art_Squash == golden_f(f), "Squash");
    for (int y = -5; y < 5; y++) {
        for (int x = -5; x < 5; x++) {
            CHECK(art_Bayer(x, y) == golden_f(f), "Bayer %d,%d", x, y);
        }
    }
    for (int i = 0; i < 400; i++) {
        double a = (double)(i - 200) * 0.0731;
        chkf(art_sinT(a), golden_f(f), "sinT", i);
    }
    for (int k = 0; k < 7; k++) {
        for (int i = 0; i < 400; i++) {
            int wx = i * 13 - 2600, wy = i * -7 + 1400;
            ArtSample s = {.H = 3,
                           .Kind = (ArtKind)k,
                           .Lush = art_Rand01(1, i, 0),
                           .Gold = art_Rand01(2, i, 0),
                           .Snow = art_Rand01(3, i, 0)};
            if (i % 3 != 0) {
                s.Frost = art_Rand01(4, i, 0);
            }
            double dx = (art_Rand01(5, i, 0) - 0.5) * 6, dy = (art_Rand01(6, i, 0) - 0.5) * 6;
            checkColor(f, art_LandColor(s, wx, wy, dx, dy), "LandColor", k * 1000 + i);
        }
    }
    for (int k = 0; k < 7; k++) {
        for (int wx = -50; wx <= 50; wx += 9) {
            for (int span = 1; span <= 12; span++) {
                for (int fr = 0; fr <= span; fr++) {
                    checkColor(f, art_BankColor((ArtKind)k, wx, fr, span), "BankColor", k);
                }
            }
        }
    }
    static const double depths[] = {0.1, 0.3, 0.5, 0.7, 0.74, 1, 2, 3.9, 5, 10, 14, 20};
    static const double ts[] = {0, 0.13, 0.5, 0.77, 0.99};
    for (size_t di = 0; di < sizeof depths / sizeof depths[0]; di++) {
        for (size_t ti = 0; ti < sizeof ts / sizeof ts[0]; ti++) {
            for (int wy = -14; wy <= 14; wy++) {
                for (int i = 0; i < 15; i++) {
                    checkColor(f, art_WaterColor(depths[di], i * 11 - 150, wy, ts[ti]), "WaterColor", (int)di);
                }
            }
        }
    }
    for (int wy = -20; wy <= 20; wy += 3) {
        for (int wx = -60; wx <= 60; wx += 5) {
            chkf(art_WaterNoise(wx, wy), golden_f(f), "WaterNoise", wx);
            checkColor(f, art_WaterColorN(2.5, wx, wy, 0.4, art_Rand01(8, wx, wy)), "WaterColorN", wx);
        }
    }
    static const double gws[4][2] = {{0.2, 0.3}, {0.7, 0.3}, {0.2, 0.8}, {0.7, 0.8}};
    for (int g = 0; g < 4; g++) {
        for (int i = 0; i < 300; i++) {
            int wx = i * 17 - 2000, wy = i * -3 + 77;
            double dx = (art_Rand01(9, i, 0) - 0.5) * 5, dy = (art_Rand01(10, i, 0) - 0.5) * 5;
            checkColor(f, art_PathColor(gws[g][0], gws[g][1], wx, wy, dx, dy, art_Rand01(11, i, 0)), "PathColor", i);
        }
    }
    for (int i = 0; i < 200; i++) {
        uint64_t h = art_Hash(12, i, 0);
        Color col = {(uint8_t)h, (uint8_t)(h >> 8), (uint8_t)(h >> 16), 255};
        double k = (double)(i % 11) / 10;
        checkColor(f, art_Frosted(col, k), "Frosted", i);
        checkColor(f, art_Darken(col, k), "Darken", i);
    }
    report_floats("sinT/WaterNoise");
    for (int i = 0; i < 2000; i++) {
        double a = (double)(i - 1000) * 0.0123, b = (double)(i % 37) - 18.5;
        chkf(sin(a), golden_f(f), "sin", i);
        chkf(cos(a), golden_f(f), "cos", i);
        chkf(atan2(a, b), golden_f(f), "atan2", i);
        chkf(hypot(a, b), golden_f(f), "hypot", i);
        chkf(pow((double)i / 2000, 0.85), golden_f(f), "pow", i);
        chkf(pow(fabs(a) + 0.01, 2), golden_f(f), "pow2", i);
    }
    report_floats("libm vs Go math");
    fprintf(stderr, "  colours: %d/%d differ (%.3f%%), max channel delta %d\n", colorBad, colorN,
            100.0 * colorBad / colorN, colorWorst);
    PixBound cb = flipBound();
    CHECK(colorBad <= (int)(cb.frac * colorN) && colorWorst <= cb.delta, "%d colours differ, worst delta %d", colorBad,
          colorWorst);
    fclose(f);
}

static ArtSprite *makeSprite(const char *gen, const char *arg, uint64_t seed, int a, int b) {
    if (strcmp(gen, "Broadleaf") == 0) {
        return art_Broadleaf(seed, *rampByName(arg));
    }
    if (strcmp(gen, "Bush") == 0) {
        return art_Bush(seed, *rampByName(arg));
    }
    if (strcmp(gen, "GiantTree") == 0) {
        return art_GiantTree(seed, *rampByName(arg));
    }
    if (strcmp(gen, "Tuft") == 0) {
        return art_Tuft(seed, *rampByName(arg), a);
    }
    if (strcmp(gen, "Conifer") == 0) {
        return art_Conifer(seed, a != 0);
    }
    if (strcmp(gen, "Boulder") == 0) {
        return art_Boulder(seed, a, b != 0);
    }
    if (strcmp(gen, "Reeds") == 0) {
        return art_Reeds(seed, a);
    }
    if (strcmp(gen, "Dock") == 0) {
        return art_Dock(seed, a);
    }
    if (strcmp(gen, "Rowboat") == 0) {
        return art_Rowboat(a);
    }
    if (strcmp(gen, "Ladder") == 0) {
        return art_Ladder(a);
    }
    if (strcmp(gen, "Torch") == 0) {
        return art_Torch(a);
    }
    if (strcmp(gen, "Campfire") == 0) {
        return art_Campfire(a);
    }
    if (strcmp(gen, "LanternPost") == 0) {
        return art_LanternPost(a != 0);
    }
    if (strcmp(gen, "SnowCapBroadleaf") == 0 || strcmp(gen, "SnowCapBoulder") == 0 ||
        strcmp(gen, "SnowCapStone") == 0) {
        ArtSprite *base = gen[7] == 'B' && gen[8] == 'r' ? art_Broadleaf(seed, *rampByName(arg))
                          : gen[7] == 'B'                ? art_Boulder(seed, 8, true)
                                                         : art_StandingStone(seed);
        ArtSprite *out = art_SnowCap(base);
        art_Sprite_free(base);
        return out;
    }
    static const struct {
        const char *name;
        ArtSprite *(*fn)(uint64_t);
    } one[] = {{"Flowers", art_Flowers},   {"LilyPad", art_LilyPad}, {"Mushrooms", art_Mushrooms},
               {"Cactus", art_Cactus},     {"Stump", art_Stump},     {"StandingStone", art_StandingStone},
               {"Tower", art_Tower},       {"Bench", art_Bench},     {"Shrine", art_Shrine},
               {"Signpost", art_Signpost}, {"Cairn", art_Cairn},     {"HollowLog", art_HollowLog}};
    for (size_t i = 0; i < sizeof one / sizeof one[0]; i++) {
        if (strcmp(one[i].name, gen) == 0) {
            return one[i].fn(seed);
        }
    }
    fprintf(stderr, "unknown generator %s\n", gen);
    exit(1);
}

static void test_sprites(void) {
    FILE *f = golden_open("art/sprites.txt");
    FILE *px = golden_open("art/sprites.rgba");
    int count = 0, badSprites = 0, creaturesSeen = 0, worst = 0;
    long npix = 0, badpix = 0;
    double worstFrac = 0;
    char worstWhat[192] = "";
    PixBound spriteBound = flipBound();
    char gen[64], arg[64];
    for (;;) {
        golden_s(f, gen, sizeof gen);
        if (strcmp(gen, "end") == 0) {
            break;
        }
        golden_s(f, arg, sizeof arg);
        uint64_t seed = golden_u(f);
        int a = (int)golden_i(f), b = (int)golden_i(f);
        int meta[7];
        for (int i = 0; i < 7; i++) {
            meta[i] = (int)golden_i(f);
        }
        size_t n = (size_t)meta[0] * (size_t)meta[1] * 4;
        uint8_t *want = malloc(n ? n : 1);
        if (!want || fread(want, 1, n, px) != n) {
            fputs("sprites.rgba: short read\n", stderr);
            exit(1);
        }
        bool cached = strcmp(gen, "Creature") == 0;
        ArtSprite *s;
        if (cached) {
            char *slash = strchr(arg, '/');
            slash[0] = '\0';
            s = art_Creature(arg, slash + 1);
            slash[0] = '/';
            creaturesSeen++;
        } else {
            s = makeSprite(gen, arg, seed, a, b);
        }
        char what[192];
        snprintf(what, sizeof what, "%s(%s, seed %llu, %d, %d)", gen, arg, (unsigned long long)seed, a, b);
        int got[7] = {rect_dx(s->Img->rect), rect_dy(s->Img->rect), s->AX,      s->AY,
                      s->ShadowRX,           s->ShadowRY,           s->ShadowOX};
        CHECK(memcmp(got, meta, sizeof got) == 0, "%s: meta %d %d %d %d %d %d %d want %d %d %d %d %d %d %d", what,
              got[0], got[1], got[2], got[3], got[4], got[5], got[6], meta[0], meta[1], meta[2], meta[3], meta[4],
              meta[5], meta[6]);
        if (memcmp(got, meta, sizeof got) == 0) {
            PixDiff d = diffPix(s->Img, want, meta[0], meta[1]);
            int np = meta[0] * meta[1];
            npix += np;
            badpix += d.bad;
            worst = imax(worst, d.worst);
            badSprites += d.bad != 0;
            if (np && (double)d.bad / np > worstFrac) {
                worstFrac = (double)d.bad / np;
                snprintf(worstWhat, sizeof worstWhat, "%s", what);
            }
            CHECK(withinBound(d, np, spriteBound), "%s: %d/%d pixels differ, worst %d, first at (%d,%d)", what, d.bad,
                  np, d.worst, d.fx, d.fy);
        }
        if (!cached) {
            art_Sprite_free(s);
        }
        free(want);
        count++;
    }
    int frames = (int)golden_i(f);
    CHECK(frames == art_creatureFrameCount(), "frame count %d, want %d", art_creatureFrameCount(), frames);
    CHECK(creaturesSeen == frames + 2, "creatures replayed %d", creaturesSeen);
    fprintf(stderr,
            "  sprites: %d/%d differ; %ld/%ld pixels differ (%.3f%%), max channel delta %d; worst %.2f%% in %s\n",
            badSprites, count, badpix, npix, 100.0 * (double)badpix / (double)npix, worst, 100 * worstFrac, worstWhat);
    fclose(f);
    fclose(px);
}

static ArtSample goldenWorld(void *ctx, int wx, int wy) {
    (void)ctx;
    double h =
        (double)(art_Hash(5, art_floorDiv(wx, 8), art_floorDiv(wy, 8)) % 36) + (double)art_posmod(wx + wy, 8) * 0.5;
    ArtSample s = {.H = h, .Kind = (ArtKind)(art_Hash(7, art_floorDiv(wx, 12), art_floorDiv(wy, 12)) % 7)};
    if (art_Hash(6, art_floorDiv(wx, 16), art_floorDiv(wy, 16)) % 4 == 0) {
        s.WaterH = 20;
    }
    s.Lush = (double)(art_Hash(8, art_floorDiv(wx, 5), art_floorDiv(wy, 5)) % 100) / 100;
    s.Gold = (double)(art_Hash(9, art_floorDiv(wx, 9), art_floorDiv(wy, 9)) % 100) / 100;
    if (art_Hash(10, art_floorDiv(wx, 20), art_floorDiv(wy, 20)) % 3 == 0) {
        s.Frost = (double)(art_Hash(11, wx, wy) % 100) / 100;
    }
    return s;
}

static Image *cloneImage(const Image *img) {
    Image *out = image_new(img->rect);
    memcpy(out->pix, img->pix, (size_t)img->stride * (size_t)rect_dy(img->rect));
    return out;
}

static void test_scene(void) {
    PixBound fb = flipBound();
    fprintf(stderr, "  bound: %.1f%% of pixels, max channel delta %d (largest ramp step)\n", 100 * fb.frac, fb.delta);
    Image *img = image_new(rect(0, 0, 96, 72));
    ArtDepth *d = art_Terrain(img, goldenWorld, NULL, -20, 30, 0.37, 48);
    checkGoldenImage("art/terrain.rgba", img, fb);
    FILE *f = golden_open("art/terrain_depth.txt");
    CHECK(d->W == golden_i(f), "depth W");
    int badRows = 0;
    for (int i = 0; i < 96 * 72; i++) {
        badRows += d->Row[i] != golden_i(f);
    }
    CHECK(badRows == 0, "%d depth rows differ", badRows);
    fclose(f);

    Image *img2 = image_new(rect(0, 0, 40, 30));
    art_Depth_free(art_Terrain(img2, goldenWorld, NULL, 333, -41, 0.91, 30));
    checkGoldenImage("art/terrain2.rgba", img2, fb);
    image_free(img2);

    Image *b = cloneImage(img);
    ArtSprite *tree = art_Broadleaf(3, art_Leaf), *fox = art_Creature("fox", "walkA"), *rock = art_Boulder(9, 6, true);
    art_CastShadow(b, tree, 30, 60);
    art_Blit(b, tree, 30, 60, false);
    art_Blit(b, fox, 70, 50, true);
    art_Blit(b, fox, 10, 20, false);
    art_CastShadowAt(b, d, rock, 60, 40, 120);
    art_BlitAt(b, d, rock, 60, 40, 120, false);
    art_BlitAt(b, d, fox, 50, 66, 150, true);
    art_CastShadowRows(b, d, tree, 80, 30, 110, 20, 33);
    art_CastShadowRows(b, NULL, rock, 5, 70, 0, 66, 72);
    for (int i = 0; i < 40; i++) {
        art_Shade(b, i * 3 - 5, i * 2 - 3, (double)(i % 7) / 6);
    }
    checkGoldenImage("art/blit.rgba", b, fb);
    Image sub = {b->pix + image_off(b, 10, 5), b->stride, rect(10, 5, 30, 20)};
    Image *up = art_Upscale(&sub, 3);
    checkGoldenImage("art/upscale.rgba", up, fb);
    image_free(up);
    image_free(b);
    art_Sprite_free(tree);
    art_Sprite_free(rock);

    for (int m = art_Day; m <= art_Rain; m++) {
        Image *g = cloneImage(img);
        art_Grade(g, m, 40, 30);
        char name[32];
        snprintf(name, sizeof name, "art/grade%d.rgba", m);
        checkGoldenImage(name, g, fb);
        image_free(g);
    }
    Image *l = cloneImage(img);
    art_CloudShadows(l, 13, -7, 2.5);
    checkGoldenImage("art/clouds.rgba", l, fb);
    image_free(l);
    l = cloneImage(img);
    art_Grade(l, art_Night, 70, 10);
    art_Fireflies(l, 77, 60, 1.3);
    checkGoldenImage("art/fireflies.rgba", l, fb);
    image_free(l);
    l = cloneImage(img);
    art_RainStreaks(l, 5, 160, 0.6);
    art_RainStreaks(l, 6, 80, -0.4);
    checkGoldenImage("art/rain.rgba", l, fb);
    image_free(l);
    art_Depth_free(d);
    image_free(img);
}

int main(void) {
    art_init();
    art_init();
    RUN(test_noise);
    RUN(test_color);
    RUN(test_sprites);
    RUN(test_scene);
    return TEST_END();
}
