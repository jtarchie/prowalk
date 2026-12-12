#include "game_internal.h"

#include <stdlib.h>

// updateWet tracks how full the puddles are: they fill in rain (not snow) and dry slowly after.
void game_Game_updateWet(Game *g) {
    double rain = g->Sky->Now.Rain - game_Game_snowing(g);
    if (rain > 0.2) {
        g->wet = fmin(1, g->wet + rain / game_fillTicks);
    } else {
        g->wet = fmax(0, g->wet - 1.0 / game_dryTicks);
    }
    for (int i = 0; i < g->splashes.len;) {
        if (g->Tick - g->splashes.data[i].t > 24) {
            for (int j = i + 1; j < g->splashes.len; j++) {
                g->splashes.data[j - 1] = g->splashes.data[j];
            }
            g->splashes.len--;
            continue;
        }
        i++;
    }
}

// inPuddle reports whether a point is in a puddle that currently holds water.
bool game_Game_inPuddle(Game *g, double x, double y) {
    if (g->wet < 0.15) {
        return false;
    }
    WorldPuddles ps = world_World_Puddles(g->World, x - 8, y - 8, x + 8, y + 8);
    bool in = false;
    for (int i = 0; i < ps.len && !in; i++) {
        WorldPuddle p = ps.data[i];
        in = hypot((x - p.X) / (p.RX * g->wet), (y - p.Y) / (p.RY * g->wet)) < 1;
    }
    vec_free(&ps);
    return in;
}

static const Color puddleSky = {0xc8, 0xd4, 0xe2, 255};
static const Color puddleDeep = {0x7a, 0x86, 0xa6, 255};
static const Color puddleRim = {0x4a, 0x34, 0x40, 255};
static const Color ringCol = {0xf4, 0xf6, 0xf8, 255};

static void blend(Image *img, int x, int y, Color c, double k) {
    image_set(img, x, y, game_lerpC(image_at(img, x, y), c, k));
}

typedef struct {
    int cx, cy;
    double rx, ry;
} keepIn;

// ring draws a fading ripple ellipse, optionally clipped.
static void ring(Image *img, int cx, int cy, double r, const keepIn *keep) {
    double k = 0.75 * (-r * 0.125 + 1);
    if (k <= 0) {
        return;
    }
    for (int ai = 0; (double)ai * (0.35 / r) < 2 * M_PI; ai++) {
        double a = (double)ai * (0.35 / r);
        int x = cx + (int)round(cos(a) * r), y = cy + (int)round(sin(a) * r * 0.45);
        if (pt_in(pt(x, y), img->rect) &&
            (keep == NULL || hypot((double)(x - keep->cx) / keep->rx, (double)(y - keep->cy) / keep->ry) < 0.8)) {
            image_set(img, x, y, game_lerpC(image_at(img, x, y), ringCol, k));
        }
    }
}

// still reports open water at a spot, from the baked land: not ice, not under a bridge's deck.
static bool still(const Game *g, int wx, int wy, float deep, float *surf) {
    int cx = game_floorDiv(wx, game_CS), cy = game_floorDiv(wy, game_CS);
    const gameChunk *ch = game_Chunks_peek(g->Chunks, cx, cy);
    if (ch == NULL) {
        return false;
    }
    int i = (wy - cy * game_CS) * game_CS + (wx - cx * game_CS);
    if (surf != NULL) {
        surf[0] = ch->surf[i];
    }
    return ch->depth[i] > deep && ch->kind[i] != art_KIce && ch->deck[i] == 0;
}

// rainRings drops rings on open water while it rains: each 8 px cell gets a chance of one a quarter second.
static void rainRings(Game *g, Image *img, const ArtDepth *d, int ox, int oy, double x0, double y0, double x1,
                      double y1) {
    double rain = g->Sky->Now.Rain - game_Game_snowing(g);
    int W = rect_dx(img->rect);
    const gameChunk *ch = NULL;
    for (int cy = (int)floor(y0 / 8); cy <= (int)floor(y1 / 8); cy++) {
        for (int cx = (int)floor(x0 / 8); cx <= (int)floor(x1 / 8); cx++) {
            if ((cx & 7) == 0 || cx == (int)floor(x0 / 8)) {
                ch = game_Chunks_peek(g->Chunks, cx >> 3, cy >> 3);
            }
            if (ch == NULL || ch->depth[((cy & 7) * 8 + 4) * game_CS + (cx & 7) * 8 + 4] <= 0) {
                continue; // most of a frame is land: pass it by before any dice are thrown
            }
            int t = g->Tick + (int)(art_Hash(g->World->Seed + 91, cx, cy) % 14); // cells out of step with each other
            uint64_t h = art_Hash(g->World->Seed + 92 + (uint64_t)(t / 14), cx, cy);
            if ((double)(h % 1000) > rain * 110) {
                continue;
            }
            int wx = cx * 8 + (int)((h >> 10) % 8), wy = cy * 8 + (int)((h >> 14) % 8);
            float surf;
            if (!still(g, wx, wy, 0.3F, &surf) || !still(g, wx - 4, wy, 0, NULL) || !still(g, wx + 4, wy, 0, NULL) ||
                !still(g, wx, wy + 3, 0, NULL) || !still(g, wx, wy - 3, 0, NULL)) {
                continue; // a ring keeps off the shore
            }
            double vx, vy;
            game_Game_toView(g, wx, wy, &vx, &vy);
            int sx = (int)vx - ox, sy = (int)floor(vy * art_Squash - (double)surf) - oy;
            if (!pt_in(pt(sx, sy), img->rect) || fabs((double)d->Row[sy * W + sx] - vy) > 3) {
                continue;
            }
            ring(img, sx, sy, (double)(t % 14) / 14 * 3.5 + 0.8, NULL);
        }
    }
}

// drawPuddles paints the visible puddles as little mirrors of the sky, shrinking as they dry, with drop rings while it
// rains.
void game_Game_drawPuddles(Game *g, Image *img, const ArtDepth *d, int ox, int oy) {
    bool raining = g->Sky->Now.Rain - game_Game_snowing(g) > 0.2;
    if (g->wet < 0.1 && !raining) {
        return;
    }
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    double x0 = (double)(ox - 10), y0 = (double)oy / art_Squash - 80, x1 = x0 + (double)W + 20,
           y1 = y0 + (double)H / art_Squash + 200;
    if (g->yaw != 0) { // a turned view: the square round the camera that holds it at any turn
        double r = fmax(x1 - x0, y1 - y0) / 2 + 20;
        x0 = g->camX - r;
        x1 = g->camX + r;
        y0 = g->camY - r;
        y1 = g->camY + r;
    }
    if (raining) {
        rainRings(g, img, d, ox, oy, x0, y0, x1, y1);
    }
    WorldPuddles ps = {0};
    if (g->wet >= 0.1) {
        ps = world_World_Puddles(g->World, x0, y0, x1, y1);
    }
    for (int pi = 0; pi < ps.len; pi++) {
        WorldPuddle p = ps.data[pi];
        double rx = p.RX * g->wet, ry = p.RY * g->wet;
        double vx, vy;
        game_Game_toView(g, p.X, p.Y, &vx, &vy);
        int cx = (int)vx - ox;
        int cy = (int)floor(vy * art_Squash - world_World_Surface(g->World, p.X, p.Y)) - oy;
        int ix = (int)ceil(rx) + 1, iy = (int)ceil(ry) + 1;
        for (int y = cy - iy; y <= cy + iy; y++) {
            for (int x = cx - ix; x <= cx + ix; x++) {
                if (!pt_in(pt(x, y), img->rect) || fabs((double)d->Row[y * W + x] - vy) > 4) {
                    continue;
                }
                double dd = hypot((double)(x - cx) / rx, (double)(y - cy) / ry);
                if (dd < 0.75) {
                    // brighter toward the near edge, as a reflection of the sky would be
                    image_set(
                        img, x, y,
                        game_lerpC(puddleDeep, puddleSky, 0.45 + 0.5 * (double)(y - cy + iy) / (double)(2 * iy + 1)));
                } else if (dd < 1) {
                    blend(img, x, y, puddleSky, 0.5);
                } else if (dd < 1.3 && y >= cy) {
                    blend(img, x, y, puddleRim, 0.4);
                }
            }
        }
        if (raining && rx > 2) {
            uint64_t h = art_Hash((uint64_t)pi + g->World->Seed, (int)p.X, g->Tick / 10);
            int rcx = cx + (int)(h % (uint64_t)(2 * rx - 1)) - (int)rx + 1;
            int rcy = cy + (int)((h >> 8) % (uint64_t)fmax(1, 2 * ry - 1)) - (int)ry + 1;
            keepIn keep = {cx, cy, rx, ry};
            ring(img, rcx, rcy, (double)(g->Tick % 10) / 10 * 3 + 1, &keep);
        }
    }
    vec_free(&ps);
    for (int i = 0; i < g->splashes.len; i++) {
        gameSplash s = g->splashes.data[i];
        double vx, vy;
        game_Game_toView(g, s.x, s.y, &vx, &vy);
        int sx = (int)vx - ox;
        int sy = (int)floor(vy * art_Squash - world_World_Surface(g->World, s.x, s.y)) - oy;
        ring(img, sx, sy, (double)(g->Tick - s.t) / 24 * 6 + 1, NULL);
    }
}
