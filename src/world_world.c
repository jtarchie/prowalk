// Package world is the deterministic landscape: every query is a pure function of (seed, x, y).
#include "world_internal.h"

#include <stdlib.h>
#include <string.h>

#define grid 4
#define maxNodes (1 << 15) // hundreds of chunks of corners; 1<<19 made each World hold ~75 MB
#define highFrom 0.60      // FBM level where a highland starts to rise
#define riverFloor (-1.4)  // wadeable, so walking off the trails never stalls at a river; trails cross on bridges

World *world_New(uint64_t seed) {
    World *w = xcalloc(1, sizeof *w);
    w->Seed = seed;
    map_init(&w->nodes, sizeof(int32_t[2]), sizeof(double[8]));
    map_init(&w->lms, sizeof(int32_t[2]), sizeof(WorldLandmark));
    map_init(&w->edges, sizeof(int32_t[4]), sizeof(WorldEdgeData));
    map_init(&w->docks, sizeof(int32_t[2]), sizeof(WorldDockPair));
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
    free(w->cells);
    free(w);
}

// canyon is the ground at river distance rv: sand floor and stream, steep wall, one broad ledge, steep wall to top.
static double canyon(double top, double rv) {
    const double a = 0.05, b = a + 0.007, c = b + 0.016, d = c + 0.009;
    double t = 0;
    if (rv < a) {
        t = 1;
    } else if (rv < b) {
        double u = (rv - a) / (b - a);
        t = 1 - 0.48 * u * u * (3 - 2 * u);
    } else if (rv < c) {
        t = 0.52 - 0.06 * (rv - b) / (c - b);
    } else if (rv < d) {
        double u = (rv - c) / (d - c);
        t = 0.46 * (1 - u * u * (3 - 2 * u));
    }
    double sf = world_clamp01((rv - 0.012) / 0.012);
    double floor = riverFloor + (3.5 - riverFloor) * sf * sf * (3 - 2 * sf);
    return top * (1 - t) + floor * t;
}

static void node(World *w, int gx, int gy, double out[8]) {
    int32_t k[2] = {(int32_t)gx, (int32_t)gy};
    const double *hit = map_get(&w->nodes, k);
    if (hit) {
        memcpy(out, hit, sizeof(double[8]));
        return;
    }
    if (w->nodes.len > maxNodes) {
        map_clear(&w->nodes); // memo of a pure function, so dropping it only costs recompute
    }
    uint64_t s = w->Seed;
    double fx = (double)(gx * grid), fy = (double)(gy * grid);
    double h = (art_FBM(s, fx / 380, fy / 300, 4) - 0.36) * 150;
    // highlands: a slow field that saturates, so one long ramp leads onto a broad shelf where the hills carry on
    double up = world_clamp01((art_FBM(s + 40, fx / 1500, fy / 1250, 3) - highFrom) / 0.10);
    up = up * up * (3 - 2 * up);
    // the climate: slower than any theme, so a red rock region lasts minutes of walking
    double dry = world_clamp01((art_FBM(s + 50, fx / 11200, fy / 8960, 2) - 0.63) / 0.08);
    double rv = fabs(art_FBM(s + 2, fx / 620, fy / 480, 3) - 0.5);
    double h0 = h;
    if (rv < 0.045) {
        // a flat bed in the middle, so even a river in a tight ravine shows a ribbon of water, not a 1 px line
        double t = fmin(1, (0.045 - rv) / 0.03);
        t = t * t * (3 - 2 * t);
        // ponytail: all water sits at sea level, so rivers stop at a highland's foot; lift WaterH for mountain lakes
        t *= 1 - up * (1 - dry);
        h = h * (1 - t) + riverFloor * t;
    }
    h += up * world_HighRise;
    double cut = dry * up; // on dry highland the river saws through the shelf: a canyon
    if (cut > 0) {
        h = h * (1 - cut) + canyon(h0 + up * world_HighRise, rv) * cut;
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
    out[5] = cold * (1 - dry); // dry air never freezes, so red rock and frozen lakes can't share a place
    out[6] = up;
    out[7] = dry;
    double *v = map_put(&w->nodes, k, NULL);
    memcpy(v, out, sizeof(double[8]));
}

ArtSample world_World_At(World *w, int wx, int wy, WorldTheme *th) {
    return world_World_AtF(w, (double)wx, (double)wy, th);
}

static double lerp(const double (*c)[8], int i, double tx, double ty) {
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
    const double (*c)[8] = (const double (*)[8])w->corners;
    double h = lerp(c, 0, tx, ty), m = lerp(c, 1, tx, ty);
    WorldTheme th = {lerp(c, 2, tx, ty), lerp(c, 3, tx, ty), lerp(c, 4, tx, ty),
                     lerp(c, 5, tx, ty), lerp(c, 6, tx, ty), lerp(c, 7, tx, ty)};
    if (tho) {
        tho[0] = th;
    }
    // most of the rise is the floor, the rest counts as height, so highlands run a little rockier and snowier
    double base = th.High * world_HighRise * 0.8, rel = h - base;
    ArtSample s = {.H = h,
                   .Base = base,
                   .WaterH = world_SeaLevel,
                   .Lush = world_clamp01(th.Wood * 0.15 + (m - 0.35) * 2.5),
                   .Gold = th.Gold,
                   .Kind = art_KGrass};
    int ix = (int)floor(fx), iy = (int)floor(fy);
    if (h < 3.5 + art_Noise(w->Seed + 3, (double)ix / 9, (double)iy / 7) * 2) {
        s.Kind = art_KSand;
    } else if (rel > 85) {
        s.Kind = art_KRock;
    } else if (m > 0.56) {
        s.Kind = art_KMeadow;
    }
    if (th.Dry + (art_Noise(w->Seed + 51, fx / 40, fy / 32) - 0.5) * 0.5 > 0.5) {
        // red rock: bare slickrock on the drier swells and every steep face, red sand between
        s.Kind = m < 0.44 || rel > 40 || s.Kind == art_KRock ? art_KSlick : art_KRedSand;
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
    if (art_KindRed(s.Kind)) {
        return s; // no snow or frost on red rock: its cold is already gone
    }
    double line = (art_Noise(w->Seed + 24, fx / 50, fy / 50) - 0.5) * 14 + 95 - 75 * th.Cold;
    s.Snow =
        world_clamp01((rel - line) / 2 + 0.5); // a narrow dithered band: wider read as speckle where snow meets grass
    if (s.Snow > art_Bayer(ix, iy) && s.Kind != art_KSand) {
        s.Kind = art_KSnow;
    } else if (s.Kind != art_KSand && rel < line + 3) {
        s.Frost = world_clamp01(1 - (line - rel) / 16); // the snow fades in rather than starting at a line
    }
    return s;
}

ArtSample world_World_Sample(World *w, int wx, int wy) { return world_World_At(w, wx, wy, NULL); }

double world_World_WaterDepth(World *w, double fx, double fy) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    return s.WaterH - s.H;
}

double world_rawSurface(World *w, double fx, double fy) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    return fmax(s.H, s.WaterH);
}

// a deck's sides stand this far past its edge, and read as too deep to step into
#define railWall 1.5

double world_World_DepthSurface(World *w, double fx, double fy, double *surface) {
    ArtSample s = world_World_AtF(w, fx, fy, NULL);
    double depth = s.WaterH - s.H;
    surface[0] = fmax(s.H, s.WaterH);
    if (depth < -2) {
        return depth; // high and dry: no deck reaches up here, and most queries end at this test
    }
    WorldBridge bs[world_BridgesMax];
    int n = world_World_Bridges(w, fx - railWall, fy - railWall, fx + railWall, fy + railWall, bs, world_BridgesMax);
    for (int i = 0; i < n; i++) {
        double deck, along, across;
        if (world_Bridge_Hit(&bs[i], fx, fy, &deck, &along, &across)) {
            surface[0] = fmax(surface[0], deck);
            return fmin(depth, -0.5);
        }
    }
    for (int i = 0; i < n; i++) {
        WorldBridge wide = bs[i];
        wide.W += 2 * railWall;
        double deck, along, across;
        if (bs[i].Style != world_BStones && depth > 0.3 && world_Bridge_Hit(&wide, fx, fy, &deck, &along, &across) &&
            along > 0.5 && along < wide.L - 0.5) {
            return world_WadeDepth + 1;
        }
    }
    return depth;
}

double world_World_Depth(World *w, double fx, double fy) {
    double surface;
    return world_World_DepthSurface(w, fx, fy, &surface);
}

double world_World_Surface(World *w, double fx, double fy) {
    double surface;
    world_World_DepthSurface(w, fx, fy, &surface);
    return surface;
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
    for (int cy = floor_div((int)y - 6, world_CellH); cy <= floor_div((int)y + 55, world_CellH); cy++) {
        for (int cx = floor_div((int)x - 20, world_CellW); cx <= floor_div((int)x + 20, world_CellW); cx++) {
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
                if (l.Kind == world_LNone || l.Kind == world_LCairn || l.Kind >= world_LRuin) {
                    continue; // rare places are for finding, not for waking up beside
                }
                // start in the lowlands, so the first highland is a climb and not where you woke up
                WorldTheme th;
                world_World_At(w, f2i(l.X), f2i(l.Y), &th);
                if (th.High > 0.05 || th.Dry > 0.05) {
                    continue; // nor in red rock: that is somewhere to find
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
                    if (world_World_WaterDepth(w, x, y) < -3 && !underCanopy(w, x, y, &l)) {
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
            double x = r * cos(a), y = r * sin(a);
            WorldTheme th;
            world_World_AtF(w, x, y, &th);
            if (th.Dry < 0.05 && world_World_WaterDepth(w, x, y) < -3 &&
                fabs(world_rawSurface(w, x + 8, y) - world_rawSurface(w, x - 8, y)) < 4 &&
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
