#include "game_internal.h"

#include <stdlib.h>

enum {
    detourCell = 8, // px per search cell
    detourR = 64,   // search radius in cells (~500 px)
    detourAhead = 160,
};

static void clearRoute(Game *g) {
    vec_clear(&g->route);
    g->routeAt = 0;
}

static int routeLen(const Game *g) { return g->route.len - g->routeAt; }

// setRoute adopts a planned path (n < 0: none) as Go's g.route.
static void setRoute(Game *g, gameXY *path, int n) {
    clearRoute(g);
    for (int i = 0; i < n; i++) {
        vec_push(&g->route, path[i]);
    }
    free(path);
}

// clear reports whether a few steps along heading a stay in water no deeper than lim.
static bool clearAhead(Game *g, double x, double y, double a, double lim) {
    static const double ds[3] = {6, 14, 24};
    for (int i = 0; i < 3; i++) {
        if (world_World_Depth(g->World, cos(a) * ds[i] + x, sin(a) * ds[i] + y) > lim) {
            return false;
        }
    }
    return true;
}

static bool dry(Game *g, double x, double y, double a) { return clearAhead(g, x, y, a, 0); }

// detour turns a held direction that water is blocking into a walk around it, so holding a key never just grinds a
// shore.
void game_Game_detour(Game *g, double *dxp, double *dyp) {
    GamePlayer *p = &g->Player;
    double dx = dxp[0], dy = dyp[0];
    double ang = atan2(dy, dx);
    if (routeLen(g) > 0 && game_angDiff(ang, g->routeAng) < 0.8) {
        gameXY wp = g->route.data[g->routeAt];
        double d = hypot(wp.x - p->X, wp.y - p->Y);
        if (d < 6) {
            g->routeAt++;
            g->routeBest = HUGE_VAL;
            g->routeStall = 0;
            if (routeLen(g) == 0) {
                return;
            }
            wp = g->route.data[g->routeAt];
        }
        // a waypoint we can't get closer to (deep water between cells) abandons the route for the shore walk
        if (d < g->routeBest - 0.5) {
            g->routeBest = d;
            g->routeStall = 0;
        } else if (++g->routeStall > 60) {
            clearRoute(g);
            game_Game_startHug(g, ang);
            return;
        }
        dxp[0] = wp.x - p->X;
        dyp[0] = wp.y - p->Y;
        return;
    }
    clearRoute(g);
    if (game_angDiff(ang, g->blockAng) > 0.3) {
        g->blockAng = ang;
        g->blockX = p->X;
        g->blockY = p->Y;
        g->blockT = 0;
        g->hug = 0;
    }
    if (g->hug != 0) {
        // wall-following: keep the water on one side, sweeping from just toward it; leave once the held way is open
        // again and we are further along it than where the shore walk began, so it never ping-pongs
        double ux = cos(ang), uy = sin(ang);
        if ((p->Y * uy + (p->X * ux)) > g->hugFrom + 20 && dry(g, p->X, p->Y, ang)) {
            g->hug = 0;
            return;
        }
        double here = world_World_Depth(g->World, p->X, p->Y);
        static const double lims[2] = {0, world_WadeDepth - 0.3};
        for (int li = 0; li < 2; li++) {
            double start = -(g->hug * M_PI) * 0.5 + g->hugDir;
            for (int ai = 0; (double)ai * 0.15 < 2 * M_PI; ai++) {
                double a = (double)ai * 0.15;
                double h = g->hug * a + start;
                // the very next step must be one Step will take, or a pool's edge can hold us forever
                bool first =
                    world_World_Depth(g->World, p->X + cos(h), p->Y + sin(h)) < fmax(world_WadeDepth - 0.3, here);
                if (first && clearAhead(g, p->X, p->Y, h, lims[li])) {
                    g->hugDir = h;
                    dxp[0] = cos(h);
                    dyp[0] = sin(h);
                    return;
                }
            }
        }
    }
    // long wades are slow and the board says go around; after a few seconds in the water look for dry ground ahead
    if (p->Wading) {
        if (++g->wadeT == 180) {
            gameXY *r = NULL;
            int n = game_planDetour(g->World, p->X, p->Y, cos(ang), sin(ang), 0, &r);
            if (n >= 0 && n < 60) {
                setRoute(g, r, n);
                g->routeAng = ang;
                g->routeBest = HUGE_VAL;
                g->routeStall = 0;
            } else {
                free(r);
            }
        }
    } else {
        g->wadeT = 0;
    }
    if (++g->blockT < 90) {
        return;
    }
    double ux = cos(ang), uy = sin(ang);
    if (((p->Y - g->blockY) * uy + (p->X - g->blockX) * ux) < 10) {
        gameXY *r = NULL;
        int n = game_planDetour(g->World, p->X, p->Y, ux, uy, world_WadeDepth - 0.5, &r);
        setRoute(g, r, n);
        g->routeAng = ang;
        g->routeBest = HUGE_VAL;
        g->routeStall = 0;
        if (n < 0 && g->hug == 0) {
            game_Game_startHug(g, ang); // too wide to see round: walk the shore
        }
    }
    g->blockX = p->X;
    g->blockY = p->Y;
    g->blockT = 0;
}

// startHug begins a shore walk on whichever side opens up sooner.
void game_Game_startHug(Game *g, double ang) {
    GamePlayer *p = &g->Player;
    g->hug = 1;
    for (int ai = 0; (double)ai * 0.15 <= M_PI; ai++) {
        double a = (double)ai * 0.15;
        if (dry(g, p->X, p->Y, ang - a) && !dry(g, p->X, p->Y, ang + a)) {
            g->hug = -1;
            break;
        }
        if (dry(g, p->X, p->Y, ang + a)) {
            break;
        }
    }
    g->hugDir = ang;
    g->hugFrom = p->Y * sin(ang) + (p->X * cos(ang));
}

// planDetour breadth-first searches a coarse grid, through water no deeper than maxDepth, for the nearest spot well

// cellXY is the world point at the centre of BFS cell c in an n-wide grid centred on (x0,y0).
static gameXY cellXY(int c, int n, double x0, double y0) {
    int col = c % n - detourR, row = c / n - detourR;
    return (gameXY){(double)col * (double)detourCell + x0, (double)row * (double)detourCell + y0};
}
// ahead in the held direction.
int game_planDetour(World *w, double x0, double y0, double ux, double uy, double maxDepth, gameXY **path) {
    enum { n = 2 * detourR + 1 };
    int32_t *from = xmalloc(sizeof(int32_t) * n * n);
    int *queue = xmalloc(sizeof(int) * n * n);
    for (int i = 0; i < n * n; i++) {
        from[i] = -1;
    }
    int start = detourR * n + detourR;
    from[start] = start;
    int head = 0, tail = 0;
    queue[tail++] = start;
    path[0] = NULL;
    int found = -1;
    while (head < tail) {
        int c = queue[head++];
        gameXY cc = cellXY(c, n, x0, y0);
        double cx = cc.x, cy = cc.y;
        if (((cy - y0) * uy + (cx - x0) * ux) >= (double)detourAhead) {
            int len = 0;
            for (int k = c; k != start; k = from[k]) {
                len++;
            }
            gameXY *out = xmalloc(sizeof(gameXY) * (size_t)(len ? len : 1));
            int i = len;
            for (int k = c; k != start; k = from[k]) {
                out[--i] = cellXY(k, n, x0, y0);
            }
            path[0] = out;
            found = len;
            break;
        }
        int gx = c % n, gy = c / n;
        static const int off[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
        for (int o = 0; o < 8; o++) {
            int nx = gx + off[o][0], ny = gy + off[o][1];
            if (nx < 0 || ny < 0 || nx >= n || ny >= n) {
                continue;
            }
            int ni = ny * n + nx;
            if (from[ni] >= 0) {
                continue;
            }
            from[ni] = c;
            gameXY nc = cellXY(ni, n, x0, y0);
            double x = nc.x, y = nc.y;
            if (world_World_Depth(w, x, y) <= maxDepth) {
                queue[tail++] = ni;
            }
        }
    }
    free(from);
    free(queue);
    return found; // -1: too wide, so the caller follows the shore instead
}
