#include "game_internal.h"

#include <stdlib.h>

typedef struct {
    void (*f)(void *ctx, int y0, int y1);
    void *ctx;
    int n, bands;
} rowsJob;

static void rowsBand(void *ctx, int b) {
    const rowsJob *j = ctx;
    j->f(j->ctx, b * j->n / j->bands, (b + 1) * j->n / j->bands);
}

// inRows splits rows 0..n into bands and runs them at once; the rows must be independent. Several bands per core,
// because on chips with fast and slow cores a frame otherwise waits on the band that drew a slow one.
void game_inRows(int n, void (*f)(void *ctx, int y0, int y1), void *ctx) {
    rowsJob j = {f, ctx, n, imin(n, 4 * num_cpu())};
    parallel_for(j.bands, rowsBand, &j);
}

typedef struct {
    Game *g;
    Image *img;
    const ArtDepth *d;
    double *field;
    int ox, W, H, gw, gh;
    double th;
} cloudJob;

enum {
    blk = 8
}; // clouds are ~240 px across and interpolated between samples; 8 px looks the same as 4 at a quarter of the noise

static void cloudField(void *ctx, int gy0, int gy1) {
    const cloudJob *j = ctx;
    const GameSky *s = j->g->Sky;
    for (int gy = gy0; gy < gy1; gy++) {
        for (int gx = 0; gx < j->gw; gx++) {
            double wx, wy; // the world under this sample, so shadows stay put on the land as the camera turns
            game_Game_fromView(j->g, (double)(gx * blk + j->ox),
                               (double)j->d->Row[imin(gy * blk, j->H - 1) * j->W + imin(gx * blk, j->W - 1)], &wx, &wy);
            j->field[gy * j->gw + gx] =
                art_FBM(j->g->World->Seed + 40, (wx - s->WindX) / 240, (wy - s->WindY) / 180, 3);
        }
    }
}

static void cloudShade(void *ctx, int y0, int y1) {
    const cloudJob *j = ctx;
    const double *field = j->field;
    int gw = j->gw;
    double th = j->th;
    for (int y = y0; y < y1; y++) {
        int gy = y / blk;
        double fy = (double)(y % blk) / (double)blk;
        for (int x = 0; x < j->W; x++) {
            int gx = x / blk;
            double fx = (double)(x % blk) / (double)blk;
            int i = gy * gw + gx;
            double top = (field[i + 1] - field[i]) * fx + field[i];
            double bot = (field[i + gw + 1] - field[i + gw]) * fx + field[i + gw];
            double n = (bot - top) * fy + top;
            // dithered rim so cloud edges stay soft but on-grid
            if (n < th - 0.04 || (n < th + 0.04 && art_Bayer(x, y) > (n - th + 0.04) / 0.08)) {
                continue;
            }
            art_Shade(j->img, x, y, 0.26);
        }
    }
}

// clouds sample their drifting field every 8 px and blend per pixel, so edges are soft at a coarse sample's cost.
void game_Game_clouds(Game *g, Image *img, const ArtDepth *d, int ox) {
    double cover = g->Sky->Now.Cloud;
    if (cover < 0.05) {
        return;
    }
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int gw = W / blk + 2, gh = H / blk + 2;
    vec_reserve(&g->cloudField, gw * gh); // reused: at 960x540 it is 265 KB a frame
    cloudJob j = {g, img, d, g->cloudField.data, ox, W, H, gw, gh, (-cover * 0.55 + 1)};
    game_inRows(gh, cloudField, &j);
    game_inRows(H, cloudShade, &j);
}

static void addPx(Image *img, int x, int y, double k) {
    if (!pt_in(pt(x, y), img->rect)) {
        return;
    }
    uint8_t *p = img->pix + image_off(img, x, y);
    p[0] = game_clampByte(190 * k + (double)p[0]);
    p[1] = game_clampByte(205 * k + (double)p[1]);
    p[2] = game_clampByte(225 * k + (double)p[2]);
}

// rain falls in screen space, slanted by the wind, with tiny splashes.
void game_Game_rain(Game *g, Image *img) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int n = (int)(g->Sky->Now.Rain * 1000 * (double)(W * H) / (480 * 270));
    double slant = cos(g->Sky->WindDir) * game_Sky_Wind(g->Sky) * 0.8;
    for (int i = 0; i < n; i++) {
        uint64_t h = art_Hash(91, i, 0);
        int fall = 5 + (int)((h >> 40) % 3);
        int y = ((int)((h >> 8) % (uint64_t)(H + 40)) + g->Tick * fall) % (H + 40);
        int x = (int)(h % (uint64_t)W) + (int)((double)y * slant);
        x = ((x % W) + W) % W;
        int land = (int)((h >> 20) % (uint64_t)H);
        if (y >= land && y < land + fall) {
            addPx(img, x - 1, land, 0.25);
            addPx(img, x + 1, land, 0.25);
            continue;
        }
        for (int jj = 0; jj < 6; jj++) {
            addPx(img, x + (int)((double)jj * slant), y + jj, (double)jj * 0.035 + 0.1);
        }
    }
}

typedef struct {
    Game *g;
    uint8_t *p;
    int W, H;
    const gameLight *lights;
    int nlights;
    double r, gg, b, night, rain, fog, fr, fg, fb;
    bool split;         // dusk or dawn: the light depends on how bright the pixel is
    double lit[256][3]; // the light for each brightness, so a pixel pays a lookup, not a curve
} gradeJob;

static void gradeRow(const gradeJob *j, int y, const gameLight *lights, int nl) {
    uint8_t *p = j->p;
    int W = j->W, H = j->H, wy = j->lights[0].y;
    double r = j->r, gg = j->gg, b = j->b, night = j->night, rain = j->rain, fog = j->fog;
    // fog depends only on the row: thicker up the screen from the walker
    double fogK = fmin(0.9, fog * (1.2 * fmax(0, fmin(1, (double)(wy - y) / ((double)H * 0.55))) + 0.2));
    double gray = night * night * 0.35 + rain * 0.35; // squared: dusk keeps its colour, full night drains it
    for (int x = 0; x < W; x++) {
        int i = (y * W + x) * 4;
        double cr = (double)p[i], cg = (double)p[i + 1], cb = (double)p[i + 2];
        if (gray > 0.01) {
            // rain and night both drain colour; at night that keeps water from glowing electric blue
            double l = cb * 0.11 + cg * 0.59 + cr * 0.3;
            double k = gray;
            cr = (l - cr) * k + cr;
            cg = (l - cg) * k + cg;
            cb = (l - cb) * k + cb;
        }
        double lr = r, lg = gg, lb = b;
        if (j->split) {
            const double *k = j->lit[(p[i] * 77 + p[i + 1] * 151 + p[i + 2] * 28) >> 8]; // whole numbers: every pixel
            lr = k[0];
            lg = k[1];
            lb = k[2];
        }
        if (night > 0.05 && nl > 0) {
            double k = 0.0;
            for (int li = 0; li < nl; li++) {
                const gameLight *l = &lights[li];
                double dx = (double)(x - l->x), dy = (double)(y - l->y) * 1.3;
                double d2 = dy * dy + dx * dx;
                if (d2 < l->r * l->r) {
                    k = fmax(k, (1 - sqrt(d2) / l->r) * l->k);
                }
            }
            if (k > 0) {
                // falloff in quantised bands so the glow stays pixel-crisp
                k = floor(art_Bayer(x, y) * 0.9 + k * 4) / 4 * night;
                lr = (1.05 - lr) * k + lr;
                lg = (0.82 - lg) * k + lg;
                lb = (0.56 - lb) * k + lb;
            }
        }
        if (fog > 0.01) {
            // fog thickens up the screen from the walker, so the near world stays clear and the far one fades; by
            // screen distance, not ground row, or a ridge's crest cut the fog off in a hard line; Go fuses cr*lr into
            // both the subtraction and the product's own use
            double k = fogK;
            double mr = cr * lr, mg = cg * lg, mb = cb * lb;
            cr = (-cr * lr + j->fr) * k + mr;
            cg = (-cg * lg + j->fg) * k + mg;
            cb = (-cb * lb + j->fb) * k + mb;
        } else {
            cr *= lr;
            cg *= lg;
            cb *= lb;
        }
        p[i] = game_clampByte(cr);
        p[i + 1] = game_clampByte(cg);
        p[i + 2] = game_clampByte(cb);
    }
}

static void gradeBand(void *ctx, int y0, int y1) {
    const gradeJob *j = ctx;
    gameLight near[64];
    for (int y = y0; y < y1; y++) {
        int nn = 0; // only lights that reach this row
        gameLight *heap = NULL;
        gameLight *ls = near;
        for (int li = 0; li < j->nlights; li++) {
            const gameLight *l = &j->lights[li];
            if (fabs((double)(y - l->y)) * 1.3 < l->r) {
                if (nn == 64 && heap == NULL) {
                    heap = xmalloc(sizeof(gameLight) * (size_t)j->nlights);
                    for (int k = 0; k < nn; k++) {
                        heap[k] = near[k];
                    }
                    ls = heap;
                }
                ls[nn++] = *l;
            }
        }
        gradeRow(j, y, ls, nn);
        free(heap);
    }
}

// grade applies time of day, rain gloom, fog and the lights (the walker's lantern first) to the finished frame.
void game_Game_grade(Game *g, Image *img, const gameLight *lights, int n) {
    double r0, g0, b0, night;
    game_Sky_Light(g->Sky, &r0, &g0, &b0, &night);
    double rain = -game_Game_snowing(g) * 0.6 + g->Sky->Now.Rain,
           fog = g->Sky->Now.Fog; // snow dims the day less than rain
    // night is already dark; stacking rain gloom and thick fog on it turns the land to mud, so both ease off as night
    // falls
    rain *= -0.7 * night + 1;
    fog *= -0.6 * night + 1;
    double dark = -(0.08 * g->Sky->Now.Cloud) * (1 - night) + -0.32 * rain + 1;
    double r = r0 * dark, gg = g0 * dark, b = b0 * dark;
    double fr = 240 * r, fg = 236 * gg, fb = 226 * b; // warm white, brighter than any ground so fog reads as fog
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    if (night < 0.05 && rain < 0.01 && fog < 0.01 && fabs(r0 * dark - 1) < 0.01 && fabs(g0 * dark - 1) < 0.01 &&
        fabs(b0 * dark - 1) < 0.01) {
        return; // plain daylight: nothing to grade
    }
    gradeJob jj = {g, img->pix, W, H, lights, n, r, gg, b, night, rain, fog, fr, fg, fb, false, {{0}}}, *j = &jj;
    // the split follows how warm the light is, so daylight and night keep a single colour
    double warm = fmax(0, fmin(1, (r - b) / 0.25)) * (1 - night), m = (r + gg + b) / 3;
    j->split = warm > 0;
    for (int l = 0; j->split && l < 256; l++) {
        // low sun lights what is already bright honey and leaves shade, water and needles plum-blue
        double s = fmax(0, fmin(1, (l / 255.0 - 0.25) / 0.45));
        s = s * s * (3 - 2 * s);
        j->lit[l][0] = ((r * 1.04 - m * 0.86) * s + m * 0.86 - r) * warm + r;
        j->lit[l][1] = ((gg * 1.02 - m * 0.80) * s + m * 0.80 - gg) * warm + gg;
        j->lit[l][2] = ((b * 0.96 - m * 1.04) * s + m * 1.04 - b) * warm + b;
    }
    // rows are independent; several bands per core so fast cores take the slack of slow ones
    game_inRows(H, gradeBand, j);
}

static void glowAdd(Image *img, int x, int y, double a) {
    if (!pt_in(pt(x, y), img->rect)) {
        return;
    }
    uint8_t *p = img->pix + image_off(img, x, y);
    p[0] = game_clampByte(215 * a + (double)p[0]);
    p[1] = game_clampByte(240 * a + (double)p[1]);
    p[2] = game_clampByte(120 * a + (double)p[2]);
}

static void glow(Image *img, int x, int y, double k) {
    glowAdd(img, x, y, k);
    static const int off[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int o = 0; o < 4; o++) {
        glowAdd(img, x + off[o][0], y + off[o][1], k * 0.3);
    }
}

// fireflies are world-anchored per cell so they hover over real places, and glow additively after grading.
void game_Game_fireflies(Game *g, Image *img, int ox, int oy) {
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    if (night < 0.3 || g->Sky->Now.Rain > 0.3 || g->cold > 0.5) {
        return; // no fireflies in the snow
    }
    enum { cell = 36 };
    double t = (double)g->Tick / 60;
    int px = (int)g->Player.X, py = (int)g->Player.Y;
    int rx = rect_dx(img->rect) / 2 + 20, ry = (int)((double)rect_dy(img->rect) / art_Squash / 2) + 20;
    if (g->yaw != 0) {
        rx = ry = imax(rx, ry); // a turned view's sides reach as far as its depth
    }
    for (int cy = floor_div(py - ry, cell); cy <= floor_div(py + ry, cell); cy++) {
        for (int cx = floor_div(px - rx, cell); cx <= floor_div(px + rx, cell); cx++) {
            uint64_t h = art_Hash(g->World->Seed + 93, cx, cy);
            if (h % 100 > (uint64_t)(night * 30)) {
                continue;
            }
            double wx = sin(t * 0.7 + (double)(h % 97)) * 6 + (double)(cx * cell) + (double)((h >> 8) % cell);
            double wy = cos(t * 0.5 + (double)(h % 89)) * 5 + (double)(cy * cell) + (double)((h >> 16) % cell);
            if (world_World_Depth(g->World, wx, wy) > 0) {
                continue;
            }
            double blink = sin(t * 1.3 + (double)(h % 61));
            if (blink < -0.2) {
                continue;
            }
            double k = 0.4 * blink + 0.6;
            double vx, vy;
            game_Game_toView(g, wx, wy, &vx, &vy);
            int x = (int)vx - ox;
            double f1 = (vy * art_Squash - world_World_Surface(g->World, wx, wy)) - 8;
            int y = (int)floor(-sin(t + (double)(h % 13)) * 3 + f1) - oy;
            glow(img, x, y, k);
        }
    }
}

uint8_t game_clampByte(double v) {
    if (v <= 0) {
        return 0;
    }
    if (v >= 255) {
        return 255;
    }
    return (uint8_t)v;
}
