#include "game_internal.h"

#define maxPrints 800

// stamp presses a print if the ground there is snow; the oldest prints drop off once the buffer is full or they have
// faded.
void game_Game_stamp(Game *g, double x, double y, uint8_t w) {
    if (world_World_AtF(g->World, x, y, NULL).Kind != art_KSnow) {
        return;
    }
    game_Game_prunePrints(g, 1);
    vec_push(&g->prints, ((gameFootprint){(float)x, (float)y, (int32_t)g->Tick, w}));
}

// prunePrints drops faded prints, and the oldest when room is needed.
void game_Game_prunePrints(Game *g, int room) {
    int drop = 0;
    while (drop < g->prints.len &&
           (g->prints.len - drop > maxPrints - room || g->Tick - (int)g->prints.data[drop].t > game_printLife)) {
        drop++;
    }
    if (drop > 0) {
        for (int i = drop; i < g->prints.len; i++) {
            g->prints.data[i - drop] = g->prints.data[i];
        }
        g->prints.len -= drop;
    }
}

// walkerPrints stamps a boot each time a foot lands, alternating sides of the line of travel.
void game_Game_walkerPrints(Game *g, double before) {
    const GamePlayer *p = &g->Player;
    if (!p->Moving || floor(p->dist / 9) == floor(before / 9)) {
        return;
    }
    double side = (double)((int)(p->dist / 9) % 2 * 2 - 1);
    // wide enough apart to read as two tracks
    game_Game_stamp(g, -(p->uy * side) * 2.5 + p->X, ((p->ux * side) * 2.5 + p->Y) + 1, 2);
}

static const Color printShade = {0x7a, 0x6a, 0x8e, 255};

// drawPrints darkens each print toward the snow's shadow colour, weaker as it fills in; hidden behind nearer hills like
// any ground.
void game_Game_drawPrints(Game *g, Image *img, const ArtDepth *d, int ox, int oy) {
    if (g->prints.len == 0) {
        return;
    }
    int W = rect_dx(img->rect);
    double life = game_printLife * (-0.6 * game_Game_snowing(g) + 1);
    for (int pi = 0; pi < g->prints.len; pi++) {
        gameFootprint pr = g->prints.data[pi];
        double k = 1 - (double)(g->Tick - (int)pr.t) / life;
        if (k <= 0) {
            continue;
        }
        double x = (double)pr.x, y = (double)pr.y;
        double vx, vy;
        game_Game_toView(g, x, y, &vx, &vy);
        int sx = (int)vx - ox;
        int sy = (int)floor(vy * art_Squash - world_World_Surface(g->World, x, y)) - oy;
        for (int i = 0; i < (int)pr.w; i++) {
            int px = sx + i;
            if (!pt_in(pt(px, sy), img->rect) || fabs((double)d->Row[sy * W + px] - vy) > 2) {
                continue;
            }
            Color o = image_at(img, px, sy);
            double a = k * 0.5;
            image_set(img, px, sy,
                      (Color){game_lerp8(o.r, printShade.r, a), game_lerp8(o.g, printShade.g, a),
                              game_lerp8(o.b, printShade.b, a), 255});
        }
    }
}

// snowing is how much of the current rain falls as snow: all of it inside a cold region.
double game_Game_snowing(Game *g) { return g->Sky->Now.Rain * fmin(1, g->cold * 1.5); }

// snowfall drifts soft flakes down the screen, a few near ones drawn larger.
void game_Game_snowfall(Game *g, Image *img, double amount) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int n = (int)(amount * 700 * (double)(W * H) / (480 * 270));
    double t = (double)g->Tick;
    double wind = cos(g->Sky->WindDir) * game_Sky_Wind(g->Sky);
    const Color flake = {0xfe, 0xf8, 0xf0, 255};
    for (int i = 0; i < n; i++) {
        uint64_t h = art_Hash(78, i, 0);
        bool near = (h >> 50) % 5 == 0;
        double fall = 0.3 + (double)((h >> 20) % 100) / 400;
        if (near) {
            fall *= 1.8;
        }
        int y = (int)fmod(t * fall + (double)((h >> 8) % (uint64_t)(H + 20)), (double)(H + 20)) - 10;
        double s1 = t * wind * fall + (double)(h % (uint64_t)W);
        double s2 = sin(t * 0.03 + (double)(h % 31)) * 3 + s1;
        int x = (int)fmod(s2 + (double)(W * 8), (double)W);
        static const int off[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
        for (int o = 0; o < 4; o++) {
            if ((off[o][0] | off[o][1]) != 0 && !near) {
                break;
            }
            image_set(img, x + off[o][0], y + off[o][1], flake);
        }
    }
}
