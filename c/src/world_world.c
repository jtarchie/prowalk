// Package world is the deterministic landscape: every query is a pure function of (seed, x, y).
#include "world_internal.h"

#include <stdlib.h>
#include <string.h>

#define grid 4
#define maxNodes (1 << 19)
#define riverFloor (-1.4) // ponytail: rivers stay wadeable until docks/bridges exist; deepen then

World *world_New(uint64_t seed) {
    World *w = xcalloc(1, sizeof *w);
    w->Seed = seed;
    map_init(&w->nodes, sizeof(int32_t[2]), sizeof(double[6]));
    map_init(&w->lms, sizeof(int32_t[2]), sizeof(WorldLandmark));
    map_init(&w->edges, sizeof(int32_t[4]), sizeof(WorldEdgeData));
    map_init(&w->docks, sizeof(int32_t[2]), sizeof(WorldDockPair));
    map_init(&w->ladders, sizeof(int32_t[2]), sizeof(WorldLadder));
    return w;
}

void world_World_free(World *w) {
    if (!w) {
        return;
    }
    world_World_freeEdges(w);
    map_free(&w->nodes);
    map_free(&w->lms);
    map_free(&w->edges);
    map_free(&w->docks);
    map_free(&w->ladders);
    free(w);
}

static void node(World *w, int gx, int gy, double out[6]) {
    int32_t k[2] = {(int32_t)gx, (int32_t)gy};
    const double *hit = map_get(&w->nodes, k);
    if (hit) {
        memcpy(out, hit, sizeof(double[6]));
        return;
    }
    if (w->nodes.len > maxNodes) {
        map_clear(&w->nodes); // memo of a pure function, so dropping it only costs recompute
    }
    uint64_t s = w->Seed;
    double fx = (double)(gx * grid), fy = (double)(gy * grid);
    double h = (art_FBM(s, fx / 380, fy / 300, 4) - 0.36) * 150;
    double rv = fabs(art_FBM(s + 2, fx / 620, fy / 480, 3) - 0.5);
    if (rv < 0.045) {
        // a flat bed in the middle, so even a river in a tight ravine shows a ribbon of water, not a 1 px line
        double t = fmin(1, (0.045 - rv) / 0.03);
        double tt = t * t, ease = 3 - 2 * t;
        t = tt * ease;
        // Go fuses 1-t with the product that made t, and h*(1-t) + riverFloor*t on its second product
        h = fma(riverFloor, t, h * fma(-tt, ease, 1));
    }
    double m = art_FBM(s + 1, fx / 500, fy / 400, 3);
    // themes: huge, slow fields so a region lasts a minute or two of walking and fades into the next
    double gold = world_clamp01((art_FBM(s + 20, fx / 1500, fy / 1200, 2) - 0.45) / 0.12);
    double wood = world_clamp01((art_FBM(s + 21, fx / 1300, fy / 1100, 2) - 0.47) / 0.12);
    double autumn = world_clamp01((art_FBM(s + 22, fx / 1700, fy / 1400, 2) - 0.55) / 0.1);
    double cold = world_clamp01((art_FBM(s + 23, fx / 1600, fy / 1300, 2) - 0.65) / 0.08);
    out[0] = h;
    out[1] = m;
    out[2] = gold;
    out[3] = wood;
    out[4] = autumn;
    out[5] = cold;
    double *v = map_put(&w->nodes, k, NULL);
    memcpy(v, out, sizeof(double[6]));
}

ArtSample world_World_At(World *w, int wx, int wy, WorldTheme *th) {
    return world_World_AtF(w, (double)wx, (double)wy, th);
}

static double lerp(const double (*c)[6], int i, double tx, double ty) {
    double top = c[0][i] + (c[1][i] - c[0][i]) * tx;
    double bot = c[2][i] + (c[3][i] - c[2][i]) * tx;
    return top + (bot - top) * ty;
}

ArtSample world_World_AtF(World *w, double fx, double fy, WorldTheme *tho) {
    int gx = (int)floor(fx / grid), gy = (int)floor(fy / grid);
    double tx = fx / grid - (double)gx, ty = fy / grid - (double)gy;
    if (gx != w->lastGX || gy != w->lastGY || !w->lastOK) {
        // neighbouring samples mostly share a grid cell, so keep its four corners rather than hash them again
        node(w, gx, gy, w->corners[0]);
        node(w, gx + 1, gy, w->corners[1]);
        node(w, gx, gy + 1, w->corners[2]);
        node(w, gx + 1, gy + 1, w->corners[3]);
        w->lastGX = gx;
        w->lastGY = gy;
        w->lastOK = true;
    }
    const double (*c)[6] = (const double (*)[6])w->corners;
    double h = lerp(c, 0, tx, ty), m = lerp(c, 1, tx, ty);
    WorldTheme th = {lerp(c, 2, tx, ty), lerp(c, 3, tx, ty), lerp(c, 4, tx, ty), lerp(c, 5, tx, ty)};
    if (tho) {
        tho[0] = th;
    }
    ArtSample s = {.H = h,
                   .WaterH = world_SeaLevel,
                   .Lush = world_clamp01(fma(th.Wood, 0.15, (m - 0.35) * 2.5)),
                   .Gold = th.Gold,
                   .Kind = art_KGrass};
    int ix = (int)floor(fx), iy = (int)floor(fy);
    if (h < 3.5 + art_Noise(w->Seed + 3, (double)ix / 9, (double)iy / 7) * 2) {
        s.Kind = art_KSand;
    } else if (h > 85) {
        s.Kind = art_KRock;
    } else if (m > 0.56) {
        s.Kind = art_KMeadow;
    }
    if (h < world_SeaLevel) {
        // the heart of a cold region freezes its still water; a ragged threshold gives an uneven ice edge
        if (th.Cold + (art_Noise(w->Seed + 25, fx / 30, fy / 30) - 0.5) * 0.2 > 0.7) {
            s.H = world_SeaLevel;
            s.Kind = art_KIce;
        }
        return s;
    }
    // the snowline drops from the highest peaks to ordinary hilltops as the cold deepens
    double line = fma(art_Noise(w->Seed + 24, fx / 50, fy / 50) - 0.5, 14, 95 - 75 * th.Cold);
    s.Snow =
        world_clamp01((h - line) / 2 + 0.5); // a narrow dithered band: wider read as speckle where snow meets grass
    if (s.Snow > art_Bayer(ix, iy) && s.Kind != art_KSand) {
        s.Kind = art_KSnow;
    } else if (s.Kind != art_KSand && h < line + 3) {
        s.Frost = world_clamp01(1 - (line - h) / 16); // the snow fades in rather than starting at a line
    }
    return s;
}

ArtSample world_World_Sample(World *w, int wx, int wy) { return world_World_At(w, wx, wy, NULL); }

double world_World_Depth(World *w, double fx, double fy) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    return s.WaterH - s.H;
}

double world_World_DepthSurface(World *w, double fx, double fy, double *surface) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    surface[0] = fmax(s.H, s.WaterH);
    return s.WaterH - s.H;
}

double world_World_Surface(World *w, double fx, double fy) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    return fmax(s.H, s.WaterH);
}

// underCanopy reports a tree standing just in front of (x,y), whose crown would hide the walker on the first frame.
static bool underCanopy(World *w, double x, double y, const WorldLandmark *l) {
    WorldThings ts = world_Landmark_Things(l);
    for (int i = 0; i < ts.len; i++) {
        const WorldThing *t = &ts.data[i];
        if ((t->Kind == world_GiantOak || t->Kind == world_Maple) && fabs((double)t->WX - x) < 30 &&
            (double)t->WY - y > -6 && (double)t->WY - y < 70) {
            vec_free(&ts);
            return true; // a landmark's own crowns: the giant oak, the ring of maples
        }
    }
    vec_free(&ts);
    for (int cy = world_floorDiv((int)y - 6, world_CellH); cy <= world_floorDiv((int)y + 55, world_CellH); cy++) {
        for (int cx = world_floorDiv((int)x - 20, world_CellW); cx <= world_floorDiv((int)x + 20, world_CellW); cx++) {
            WorldThing t = world_World_Cell(w, cx, cy);
            if ((t.Kind == world_Broadleaf || t.Kind == world_Conifer) && fabs((double)t.WX - x) < 16 &&
                (double)t.WY - y > -6 && (double)t.WY - y < 50) {
                return true;
            }
        }
    }
    return false;
}

// Spawn starts the walk beside the landmark nearest the origin, so trails lead off from the first frame.
void world_World_Spawn(World *w, double *xo, double *yo) {
    static const double offs[8][2] = {{0, 22}, {-18, 14}, {18, -14}, {-22, 0}, {22, 0}, {0, 40}, {-36, 20}, {36, 20}};
    for (int r = 0; r < 12; r++) {
        for (int cy = -r; cy <= r; cy++) {
            for (int cx = -r; cx <= r; cx++) {
                if (imax(iabs(cx), iabs(cy)) != r) {
                    continue;
                }
                WorldLandmark l = world_World_Landmark(w, cx, cy);
                if (l.Kind == world_LNone || l.Kind == world_LCairn) {
                    continue;
                }
                WorldSegs segs = world_World_Segments(w, l.X - 40, l.Y - 40, l.X + 40, l.Y + 40);
                int nseg = segs.len;
                vec_free(&segs);
                if (nseg == 0) {
                    continue;
                }
                // inside the clearing, clear of the signpost, so the first frame is open ground
                for (int i = 0; i < 8; i++) {
                    double x = l.X + offs[i][0], y = l.Y + offs[i][1];
                    if (world_World_Depth(w, x, y) < -3 && !underCanopy(w, x, y, &l)) {
                        xo[0] = x;
                        yo[0] = y;
                        return;
                    }
                }
            }
        }
    }
    const WorldLandmark none = {0};
    double r = 0;
    while (r < 20000) {
        double a = 0;
        while (a < 2 * M_PI) {
            double x = r * art_cos(a), y = r * art_sin(a);
            if (world_World_Depth(w, x, y) < -3 &&
                fabs(world_World_Surface(w, x + 8, y) - world_World_Surface(w, x - 8, y)) < 4 &&
                !underCanopy(w, x, y, &none)) {
                xo[0] = x;
                yo[0] = y;
                return;
            }
            a += 0.3;
        }
        r += 24;
    }
    xo[0] = 0;
    yo[0] = 0;
}
