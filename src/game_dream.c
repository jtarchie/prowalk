#include "game_internal.h"

#include <math.h>
#include <string.h>

// ticks: still in the ring before it takes, then how long it lasts, fades in and fades out
enum { dreamStill = 10 * 60, dreamHold = 120 * 60, dreamIn = 5 * 60, dreamOut = 10 * 60 };

// inRing: the walker stands inside a mushroom ring; its clumps sit round a middle set back from the junction.
static bool inRing(Game *g) {
    int cx = floor_div((int)g->Player.X, world_LmW), cy = floor_div((int)g->Player.Y, world_LmH);
    for (int j = cy - 1; j <= cy + 1; j++) {
        for (int i = cx - 1; i <= cx + 1; i++) {
            WorldLandmark l = world_World_Landmark(g->World, i, j);
            double dx = (g->Player.X - (l.X - 30)) / 20, dy = (g->Player.Y - (l.Y - 24)) / 15;
            if (l.Kind == world_LRing && dx * dx + dy * dy < 1) {
                return true;
            }
        }
    }
    return false;
}

// game_Game_dream counts only the player's own stillness, never the idle walker's, so smoke runs never find it
void game_Game_dream(Game *g) {
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    bool in = !g->Wandering && night > 0.5 && inRing(g);
    if (g->dreamT == 0) {
        g->dreamStill = in && !g->Player.Moving ? g->dreamStill + 1 : 0;
        if (g->dreamStill >= dreamStill) {
            g->dreamT = 1;
            g->dreamStill = 0;
        }
        return;
    }
    g->dreamT++;
    if (in && g->dreamT < dreamIn + dreamHold) {
        g->dream = fmin(1, g->dream + 1.0 / (double)dreamIn);
        return;
    }
    g->dreamT = imax(g->dreamT, dreamIn + dreamHold); // walking out of the ring ends it, gently
    g->dream = fmax(0, g->dream - 1.0 / (double)dreamOut);
    if (g->dream == 0) {
        g->dreamT = 0;
    }
}

typedef struct {
    Image *img, *last;
    double k, t;
    bool calm, trail;
} dreamCtx;

// dreamRow turns hue in YIQ, where hue is just a turn of the I-Q plane: a 2x2 rotate, no per-pixel trig
static void dreamRow(void *p, int y) {
    const dreamCtx *c = p;
    Image *img = c->img;
    int W = rect_dx(img->rect);
    double a = c->calm ? c->k * 0.9 * sin(2 * M_PI * c->t / 30)
                       : c->k * (2 * M_PI * c->t / 20 + 0.8 * sin(y / 40.0 + c->t * 0.6));
    // night is dark and grey, so the dream lights it as well as turning it
    double sat = 1 + 1.4 * c->k, lift = 1 + 0.35 * c->k, cs = cos(a) * sat, sn = sin(a) * sat;
    uint8_t *row = img->pix + image_off(img, img->rect.min.x, img->rect.min.y + y);
    int dx = c->calm ? 0 : (int)lround(2.5 * c->k * sin(y / 16.0 + c->t * 1.2));
    if (dx > 0) {
        memmove(row + dx * 4, row, (size_t)(W - dx) * 4);
    } else if (dx < 0) {
        memmove(row, row - dx * 4, (size_t)(W + dx) * 4);
    }
    const uint8_t *was =
        c->trail ? c->last->pix + image_off(c->last, c->last->rect.min.x, c->last->rect.min.y + y) : NULL;
    // to YIQ, turn and stretch I-Q, back to RGB, brighter: one matrix for the row, so a pixel is nine multiplies
    static const double toY[3][3] = {{0.299, 0.587, 0.114}, {0.596, -0.274, -0.322}, {0.211, -0.523, 0.312}};
    static const double toR[3][3] = {{1, 0.956, 0.621}, {1, -0.272, -0.647}, {1, -1.106, 1.703}};
    const double turn[3][3] = {{1, 0, 0}, {0, cs, -sn}, {0, sn, cs}};
    int m[9]; // in 1/1024ths, so the pixel loop is integer and vectorises
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            double v = 0;
            for (int a1 = 0; a1 < 3; a1++) {
                for (int a2 = 0; a2 < 3; a2++) {
                    v += toR[r][a1] * turn[a1][a2] * toY[a2][k];
                }
            }
            m[r * 3 + k] = (int)lround(v * lift * 1024);
        }
    }
    int keep = (int)lround(0.3 * c->k * 256);
    for (int x = 0; x < W; x++) {
        uint8_t *o = row + x * 4;
        int r = o[0], gg = o[1], b = o[2];
        int nr = (m[0] * r + m[1] * gg + m[2] * b) >> 10, ng = (m[3] * r + m[4] * gg + m[5] * b) >> 10,
            nb = (m[6] * r + m[7] * gg + m[8] * b) >> 10;
        if (was) {
            nr += ((was[x * 4] - nr) * keep) >> 8;
            ng += ((was[x * 4 + 1] - ng) * keep) >> 8;
            nb += ((was[x * 4 + 2] - nb) * keep) >> 8;
        }
        o[0] = (uint8_t)(nr < 0 ? 0 : nr > 255 ? 255 : nr);
        o[1] = (uint8_t)(ng < 0 ? 0 : ng > 255 ? 255 : ng);
        o[2] = (uint8_t)(nb < 0 ? 0 : nb > 255 ? 255 : nb);
    }
}

// game_Game_dreamDraw lays the dream over the finished frame; with less motion asked for, only the colours move.
void game_Game_dreamDraw(Game *g, Image *img) {
    if (g->dream <= 0) {
        image_free(g->dreamLast);
        g->dreamLast = NULL;
        return;
    }
    dreamCtx c = {.img = img, .k = g->dream * g->dream * (3 - 2 * g->dream), .t = g->dreamT / 60.0, .calm = g->Calm};
    if (g->dreamLast &&
        (rect_dx(g->dreamLast->rect) != rect_dx(img->rect) || rect_dy(g->dreamLast->rect) != rect_dy(img->rect))) {
        image_free(g->dreamLast);
        g->dreamLast = NULL;
    }
    c.trail = !c.calm && g->dreamLast;
    c.last = g->dreamLast;
    parallel_for(rect_dy(img->rect), dreamRow, &c);
    if (c.calm) {
        return;
    }
    if (!g->dreamLast) {
        g->dreamLast = image_new(rect(0, 0, rect_dx(img->rect), rect_dy(img->rect)));
    }
    for (int y = 0; y < rect_dy(img->rect); y++) {
        memcpy(g->dreamLast->pix + image_off(g->dreamLast, 0, y),
               img->pix + image_off(img, img->rect.min.x, img->rect.min.y + y), (size_t)rect_dx(img->rect) * 4);
    }
}
