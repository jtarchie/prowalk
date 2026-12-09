// Port of go/art/light.go: time-of-day grading, cloud shadows, fireflies and rain.
#include "art_internal.h"

#include <math.h>

// Each fma() is a fusion read off Go's arm64 assembly; clang's own contraction picks different products.
#pragma clang fp contract(off)

static uint8_t clamp8(double v) { return f2u8(fmax(0, fmin(255, v))); }

void art_CloudShadows(Image *img, int ox, int oy, double t) {
    Rect b = img->rect;
    for (int y = 0; y < rect_dy(b); y++) {
        for (int x = 0; x < rect_dx(b); x++) {
            double n = art_FBM(41, fma(t, 6, (double)(x + ox)) / 90, (double)(y + oy) / 60, 3);
            if (n < 0.56 || (n < 0.6 && art_Bayer(x, y) < (0.6 - n) / 0.04)) {
                continue;
            }
            art_Shade(img, x, y, 0.32);
        }
    }
}

void art_Grade(Image *img, ArtMood m, int lx, int ly) {
    Rect b = img->rect;
    for (int y = 0; y < rect_dy(b); y++) {
        for (int x = 0; x < rect_dx(b); x++) {
            Color c = image_at(img, x, y);
            double r = (double)c.r, g = (double)c.g, bl = (double)c.b;
            double lum = fma(bl, 0.11, fma(r, 0.3, g * 0.59)) / 255;
            switch (m) {
            case art_Golden: {
                // warm key light, violet-lifted shadows
                double nr = fma(r, 1.2, 12 * (1 - lum)), ng = g * 0.94, nb = fma(bl, 0.66, 30 * (1 - lum));
                r = nr;
                g = ng;
                bl = nb;
                break;
            }
            case art_Night: {
                double d = art_hypot((double)(x - lx), (double)(y - ly) * 1.3);
                // lantern falloff quantised into bands so the glow stays pixel-crisp
                double k = fmax(0, 1 - d / 52);
                k = floor(fma(k, 4, art_Bayer(x, y) * 0.9)) / 4;
                double nr = fma(r, 0.26, 6), ng = fma(g, 0.32, 10), nb = fma(bl, 0.55, 26);
                r = fma(fma(r, 1.05, -nr), k, nr);
                g = fma(fma(g, 0.86, -ng), k, ng);
                bl = fma(fma(bl, 0.62, -nb), k, nb);
                break;
            }
            case art_Rain: {
                double gray = lum * 255;
                double nr = fma(gray, 0.35, r * 0.65) * 0.74, ng = fma(gray, 0.35, g * 0.65) * 0.78,
                       nb = fma(fma(gray, 0.35, bl * 0.65), 0.9, 8);
                r = nr;
                g = ng;
                bl = nb;
                break;
            }
            default:
                break;
            }
            image_set(img, x, y, (Color){clamp8(r), clamp8(g), clamp8(bl), 255});
        }
    }
}

static void add(Image *img, int x, int y, Color c, double k) {
    if (!pt_in(pt(x, y), img->rect)) {
        return;
    }
    Color o = image_at(img, x, y);
    image_set(img, x, y,
              (Color){clamp8(fma((double)c.r, k, (double)o.r)), clamp8(fma((double)c.g, k, (double)o.g)),
                      clamp8(fma((double)c.b, k, (double)o.b)), 255});
}

void art_Fireflies(Image *img, uint64_t seed, int n, double t) {
    Rect b = img->rect;
    Color glow = art_hex("d8f07a");
    static const int offs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int i = 0; i < n; i++) {
        int x = (int)fma(art_Rand01(seed, i, 0), (double)rect_dx(b), art_sin(t + (double)i) * 4);
        int y = (int)fma(art_Rand01(seed, i, 1), (double)rect_dy(b), art_cos(fma(t, 0.7, (double)i)) * 3);
        if (art_Rand01(seed, i, 2) < 0.3) {
            continue; // blinked off
        }
        add(img, x, y, glow, 1);
        for (int o = 0; o < 4; o++) {
            add(img, x + offs[o][0], y + offs[o][1], glow, 0.35);
        }
    }
}

void art_RainStreaks(Image *img, uint64_t seed, int n, double wind) {
    Rect b = img->rect;
    Color drop = art_hex("b8cce0");
    for (int i = 0; i < n; i++) {
        int x = (int)(art_Rand01(seed, i, 0) * (double)rect_dx(b));
        int y = (int)(art_Rand01(seed, i, 1) * (double)rect_dy(b));
        if (i % 4 == 0) {
            add(img, x - 1, y, drop, 0.3);
            add(img, x + 1, y, drop, 0.3);
            add(img, x, y - 1, drop, 0.2);
            continue;
        }
        for (int j = 0; j < 5; j++) {
            add(img, x + (int)((double)j * wind), y + j, drop, fma((double)j, 0.04, 0.22));
        }
    }
}
