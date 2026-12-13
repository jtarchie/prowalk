#include "game_internal.h"

static const Color fallsCol[3] = {{0x92, 0xc0, 0xd0, 255}, {0xc2, 0xe0, 0xde, 255}, {0xf2, 0xf6, 0xea, 255}};
static const Color fallsEdge = {0x48, 0x62, 0x8e, 255};

typedef struct {
    Image *img;
    const ArtDepth *d;
    int W;
    int lo, hi; // the rows of the bank face and pool, so the fall never paints over nearer ground
} own;

static bool owns(const own *o, int x, int y) {
    int r = (int)o->d->Row[y * o->W + x];
    return r >= o->lo && r <= o->hi;
}

static void set(const own *o, int x, int y, Color c, double k) {
    if (pt_in(pt(x, y), o->img->rect) && owns(o, x, y)) {
        image_set(o->img, x, y, game_lerpC(image_at(o->img, x, y), c, k));
    }
}

// drawFalls paints a waterfall down the face of its bank: sliding streaks, foam and rings at its foot, a drift of mist.
void game_Game_drawFalls(Game *g, Image *img, const ArtDepth *d, WorldThing th, int ox, int oy) {
    int W = rect_dx(img->rect);
    double fx = (double)th.WX, fy = (double)th.WY, vx, vy;
    game_Game_toView(g, fx, fy, &vx, &vy);
    int sx = (int)vx - ox;
    int bot = (int)floor(vy * art_Squash - world_World_Surface(g->World, fx, fy)) - oy;
    int top = bot;
    for (int ddi = 2; ddi <= 30; ddi += 1) {
        double dd = (double)ddi, ux, uy;
        game_Game_toView(g, fx, fy - dd, &ux, &uy);
        int y = (int)floor(uy * art_Squash - world_World_Surface(g->World, fx, fy - dd)) - oy;
        if (y < top) {
            top = y;
        }
    }
    int frame = g->Tick / 4;
    // the rows of the bank face and pool; a turned camera sees the face at a slant, or edge on
    double far, nearRow, across;
    game_Game_toView(g, fx, fy - 32, &across, &far);
    game_Game_toView(g, fx, fy + 3, &across, &nearRow);
    own o = {img, d, W, (int)fmin(far, nearRow), (int)fmax(far, nearRow)};
    if (g->yaw != 0) {
        o.lo -= 3;
        o.hi += 3;
    }
    enum { half = 6 }; // a fall wide enough to read as a fall, not a pale strip
    for (int x = sx - half; x <= sx + half; x++) {
        for (int y = top; y < bot; y++) {
            if (!pt_in(pt(x, y), img->rect) || !owns(&o, x, y)) {
                continue;
            }
            // streaks slide down two pixels a frame, offset per column, so the fall reads as moving water
            int k = (y - top - frame * 2 + (x * 7) % 5 + 6000) % 6;
            Color c = fallsCol[1];
            if (k == 0 || y == top) {
                c = fallsCol[2];
            } else if (k > 3) {
                c = fallsCol[0];
            }
            if (x == sx - half || x == sx + half) { // rounded edges, darker where the sheet thins
                c = game_lerpC(c, fallsEdge, 0.45);
            } else if (x == sx - half + 1 || x == sx + half - 1) {
                c = game_lerpC(c, fallsEdge, 0.2);
            }
            image_set(img, x, y, c);
        }
    }
    for (int i = 0; i < 40; i++) {
        double a = (double)frame * 0.05 + (double)i / 40 * 2 * M_PI;
        double r = 1.5 * sin((double)frame * 0.4 + (double)i) + 7;
        set(&o, sx + (int)(cos(a) * r * 1.3), bot + (int)(sin(a) * r * 0.5), fallsCol[2], 0.85);
    }
    for (int i = 0; i < 3; i++) {
        double rr = (double)((frame + i * 7) % 21) + 8;
        for (int ai = 0; (double)ai * 0.08 < 2 * M_PI; ai++) {
            double a = (double)ai * 0.08;
            set(&o, sx + (int)(cos(a) * rr * 1.4), bot + 2 + (int)(sin(a) * rr * 0.45), fallsCol[1],
                0.5 * (1 - rr / 29));
        }
    }
    for (int y = bot - 14; y < bot + 6; y++) {
        for (int x = sx - 16; x <= sx + 16; x++) {
            double dd = hypot((double)(x - sx) / 16, (double)(y - bot + 4) / 10);
            if (dd < 1 && art_Bayer(x, y + frame / 3) < (1 - dd) * 0.5) {
                set(&o, x, y, fallsCol[2], 0.45);
            }
        }
    }
}

// nearFalls finds the closest waterfall within earshot, for its sound.
double game_Game_nearFalls(Game *g, double *dx, bool *ok) {
    const GamePlayer *p = &g->Player;
    double dist = 300;
    dx[0] = 0;
    ok[0] = false;
    int cx = floor_div((int)p->X, world_LmW), cy = floor_div((int)p->Y, world_LmH);
    for (int y = cy - 1; y <= cy + 1; y++) {
        for (int x = cx - 1; x <= cx + 1; x++) {
            WorldLandmark l = world_World_Landmark(g->World, x, y);
            if (l.Kind == world_LFalls) {
                double d = hypot(l.FX - p->X, l.FY - p->Y);
                if (d < dist) {
                    dist = d;
                    dx[0] = cos(g->yaw) * (l.FX - p->X) + sin(g->yaw) * (l.FY - p->Y); // across the screen
                    ok[0] = true;
                }
            }
        }
    }
    return dist;
}
