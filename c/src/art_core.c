// Port of go/art/core.go: ramps, dithering, hashing, noise, sprites and blitting.
#include "art_internal.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>

// Fusions are spelled out with fma() to match Go on arm64; leaving them to clang picks different products.
#pragma clang fp contract(off)

static pthread_once_t art_once = PTHREAD_ONCE_INIT;

static void art_initOnce(void) {
    art_initSin();
    art_initCreatures();
}

void art_init(void) { pthread_once(&art_once, art_initOnce); }

Color art_hex(const char *s) {
    uint32_t v = 0;
    for (; s[0] != '\0'; s++) {
        char c = s[0];
        v <<= 4;
        if (c >= '0' && c <= '9') {
            v |= (uint32_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            v |= (uint32_t)(c - 'a') + 10;
        }
    }
    return (Color){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255};
}

Color art_Ramp_At(const ArtRamp *self, int i) { return self->data[imax(0, imin(self->len - 1, i))]; }

Color art_Ramp_Pick(const ArtRamp *self, double v, int x, int y, double dither) {
    // Go on arm64 fuses the second product into the add; pin it so clang can't pick the first.
    double f = fma(art_Bayer(x, y) - 0.5, dither, v * (double)(self->len - 1));
    return art_Ramp_At(self, (int)floor(f + 0.5));
}

static const double bayer4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

double art_Bayer(int x, int y) { return (bayer4[(y & 3) * 4 + (x & 3)] + 0.5) / 16; }

static uint64_t mix64(uint64_t z) {
    z += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

uint64_t art_Hash(uint64_t seed, int x, int y) {
    return mix64(seed ^ mix64((uint64_t)(int64_t)x ^ mix64((uint64_t)(int64_t)y + 0x632be5abULL)));
}

double art_Rand01(uint64_t seed, int x, int y) { return (double)(art_Hash(seed, x, y) >> 11) / 9007199254740992.0; }

double art_Noise(uint64_t seed, double x, double y) {
    double fx = floor(x), fy = floor(y);
    int ix = (int)fx, iy = (int)fy;
    double tx = x - fx, ty = y - fy;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    double a = art_Rand01(seed, ix, iy), b = art_Rand01(seed, ix + 1, iy);
    double c = art_Rand01(seed, ix, iy + 1), d = art_Rand01(seed, ix + 1, iy + 1);
    return fma((a - b - c + d) * tx, ty, fma(c - a, ty, fma(b - a, tx, a)));
}

double art_FBM(uint64_t seed, double x, double y, int oct) {
    double sum = 0.0, amp = 1.0, norm = 0.0;
    for (int i = 0; i < oct; i++) {
        sum = fma(amp, art_Noise(seed + (uint64_t)i * 7919, x, y), sum);
        norm += amp;
        amp *= 0.5;
        double nx = fma(fma(-0.6, y, 0.8 * x), 2.01, 17.3), ny = fma(fma(0.8, y, 0.6 * x), 2.01, -9.1);
        x = nx;
        y = ny;
    }
    return sum / norm;
}

ArtSprite *art_newSprite(int w, int h, int ax, int ay) {
    ArtSprite *s = xcalloc(1, sizeof *s);
    s->Img = image_new(rect(0, 0, w, h));
    s->AX = ax;
    s->AY = ay;
    return s;
}

void art_Sprite_free(ArtSprite *s) {
    if (!s) {
        return;
    }
    image_free(s->Img);
    free(s);
}

void art_Depth_free(ArtDepth *d) {
    if (!d) {
        return;
    }
    free(d->Row);
    free(d);
}

void art_Sprite_set(ArtSprite *s, int x, int y, Color c) { image_set(s->Img, x, y, c); }

bool art_Sprite_opaque(const ArtSprite *s, int x, int y) {
    if (!pt_in(pt(x, y), s->Img->rect)) {
        return false;
    }
    return image_at(s->Img, x, y).a != 0;
}

static bool depth_visible(const ArtDepth *d, int x, int y, int row) {
    return d == NULL || (int)d->Row[y * d->W + x] <= row;
}

static void blit(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row, bool flip) {
    Rect b = s->Img->rect;
    for (int sy = 0; sy < rect_dy(b); sy++) {
        for (int sx = 0; sx < rect_dx(b); sx++) {
            Color c = image_at(s->Img, sx, sy);
            if (c.a == 0) {
                continue;
            }
            int dx = sx - s->AX;
            if (flip) {
                dx = s->AX - sx;
            }
            Point p = pt(x + dx, y + sy - s->AY);
            if (pt_in(p, dst->rect) && depth_visible(d, p.x, p.y, row)) {
                image_set(dst, p.x, p.y, c);
            }
        }
    }
}

void art_BlitAt(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row, bool flip) {
    blit(dst, d, s, x, y, row, flip);
}

void art_Blit(Image *dst, const ArtSprite *s, int x, int y, bool flip) { blit(dst, NULL, s, x, y, 0, flip); }

void art_Shade(Image *dst, int x, int y, double k) {
    if (!pt_in(pt(x, y), dst->rect)) {
        return;
    }
    Color c = image_at(dst, x, y);
    // cool, slightly violet shadow rather than plain darkening
    c.r = f2u8((double)c.r * fma(-k, 0.5, 1));
    c.g = f2u8((double)c.g * fma(-k, 0.6, 1));
    c.b = f2u8((double)c.b * fma(-k, 0.32, 1));
    image_set(dst, x, y, c);
}

void art_CastShadow(Image *dst, const ArtSprite *s, int x, int y) {
    art_CastShadowRows(dst, NULL, s, x, y, 0, dst->rect.min.y, dst->rect.max.y);
}

void art_CastShadowAt(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row) {
    art_CastShadowRows(dst, d, s, x, y, row, dst->rect.min.y, dst->rect.max.y);
}

void art_CastShadowRows(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row, int y0, int y1) {
    if (s->ShadowRX == 0) {
        return;
    }
    int cx = x + s->ShadowOX, cy = y;
    double rx = (double)s->ShadowRX, ry = (double)s->ShadowRY;
    for (int py = imax(cy - s->ShadowRY, y0); py <= imin(cy + s->ShadowRY, y1 - 1); py++) {
        for (int px = cx - s->ShadowRX; px <= cx + s->ShadowRX; px++) {
            double dx = (double)(px - cx) / rx, dy = (double)(py - cy) / ry;
            double r2 = fma(dy, dy, dx * dx);
            if (r2 > 1) {
                continue;
            }
            // solid core, dithered rim
            if (r2 > 0.65 && art_Bayer(px, py) < (r2 - 0.65) / 0.35) {
                continue;
            }
            if (d != NULL && pt_in(pt(px, py), dst->rect) && iabs((int)d->Row[py * d->W + px] - row) > 16) {
                continue;
            }
            art_Shade(dst, px, py, 0.42);
        }
    }
}

Image *art_Upscale(const Image *img, int k) {
    Rect b = img->rect;
    Image *out = image_new(rect(0, 0, rect_dx(b) * k, rect_dy(b) * k));
    for (int y = 0; y < rect_dy(out->rect); y++) {
        for (int x = 0; x < rect_dx(out->rect); x++) {
            image_set(out, x, y, image_at(img, b.min.x + x / k, b.min.y + y / k));
        }
    }
    return out;
}

double art_hypot(double p, double q) {
    p = fabs(p);
    q = fabs(q);
    if (p < q) {
        double t = p;
        p = q;
        q = t;
    }
    if (p == 0) {
        return 0;
    }
    q = q / p;
    return p * sqrt(fma(q, q, 1));
}

int art_floorDiv(int a, int b) {
    int q = a / b;
    if (a % b != 0 && (a < 0) != (b < 0)) {
        q--;
    }
    return q;
}

int art_posmod(int a, int b) { return ((a % b) + b) % b; }
