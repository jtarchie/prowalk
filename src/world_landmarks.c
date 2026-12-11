#include "world_internal.h"

#include <stdlib.h>

static bool fallsNear(World *w, WorldLandmark *l);

static WorldLandmark placeLandmark(World *w, int cx, int cy) {
    uint64_t h = art_Hash(w->Seed + 30, cx, cy);
    if (h % 10 >= 8) {
        return (WorldLandmark){0};
    }
    for (int i = 0; i < 8; i++) {
        uint64_t hh = art_Hash(w->Seed + 31, cx * 8 + i, cy);
        double x = (double)(cx * world_LmW) + world_LmW * (0.2 + 0.6 * (double)(hh % 1000) / 1000);
        double y = (double)(cy * world_LmH) + world_LmH * (0.2 + 0.6 * (double)((hh >> 16) % 1000) / 1000);
        if (world_World_Depth(w, x, y) > -3 ||
            fabs(world_World_Surface(w, x + 10, y) - world_World_Surface(w, x - 10, y)) > 6) {
            continue;
        }
        WorldTheme th;
        ArtSample sm = world_World_AtF(w, x, y, &th);
        WorldLandmark l = {.X = x, .Y = y, .Var = hh};
        if ((hh >> 44) % 6 != 0) {
            l.Kind = world_LCairn;
        } else if (fallsNear(w, &l)) {
            l.Kind = world_LFalls;
        } else if (sm.H - sm.Base > 40) {
            l.Kind = world_LBench;
            if ((hh >> 40) % 2 == 0) {
                l.Kind = world_LTower;
            }
        } else if (th.Wood > 0.5) {
            l.Kind = world_LShrine;
            if ((hh >> 36) % 2 == 0) {
                l.Kind = world_LLog;
            }
        } else if (th.Autumn > 0.5) {
            l.Kind = world_LMaples;
        } else if (th.Gold > 0.5) {
            l.Kind = world_LStones;
        } else {
            l.Kind = world_LOak;
        }
        return l;
    }
    return (WorldLandmark){0};
}

// Landmark is at most one per large cell, kept to the cell's inner area so clearings never straddle cells.
WorldLandmark world_World_Landmark(World *w, int cx, int cy) {
    int32_t k[2] = {(int32_t)cx, (int32_t)cy};
    const WorldLandmark *hit = map_get(&w->lms, k);
    if (hit) {
        return hit[0];
    }
    if (w->lms.len > 1 << 14) {
        map_clear(&w->lms);
    }
    WorldLandmark l = placeLandmark(w, cx, cy);
    WorldLandmark *v = map_put(&w->lms, k, NULL);
    v[0] = l;
    return l;
}

// clearing is how far plants keep back from a landmark.
double world_Landmark_clearing(const WorldLandmark *l) {
    switch (l->Kind) {
    case world_LStones:
    case world_LMaples:
        return 46;
    case world_LCairn:
        return 12;
    case world_LNone:
        return 0;
    }
    return 28;
}

static WorldThing at(const WorldLandmark *l, WorldKind k, double dx, double dy, uint64_t v) {
    return (WorldThing){.Kind = k, .Var = v, .WX = (int)(l->X + dx), .WY = (int)(l->Y + dy), .Shadow = true};
}

// Things expands a landmark into sprites; multi-part landmarks are separate things so each sorts in depth.
WorldThings world_Landmark_Things(const WorldLandmark *l) {
    WorldThings out = {0};
    switch (l->Kind) {
    case world_LOak:
        vec_push(&out, at(l, world_GiantOak, 0, 0, l->Var));
        break;
    case world_LTower:
        vec_push(&out, at(l, world_Tower, 0, 0, l->Var));
        break;
    case world_LBench:
        vec_push(&out, at(l, world_Bench, 0, 0, l->Var));
        vec_push(&out, at(l, world_Lantern, -16, -2, l->Var));
        break;
    case world_LShrine:
        vec_push(&out, at(l, world_Shrine, 0, 0, l->Var));
        vec_push(&out, at(l, world_Torch, -13, 4, l->Var));
        vec_push(&out, at(l, world_Torch, 13, 4, l->Var + 1));
        break;
    case world_LCairn:
        vec_push(&out, at(l, world_Cairn, 0, 0, l->Var));
        return out;
    case world_LFalls:
        vec_push(&out, ((WorldThing){.Kind = world_Waterfall, .Var = l->Var, .WX = (int)l->FX, .WY = (int)l->FY}));
        vec_push(&out, at(l, world_Boulder, 0, 0, l->Var));
        break;
    case world_LLog: {
        WorldThing lg = at(l, world_HollowLog, 0, 0, l->Var);
        vec_push(&out, lg);
        if ((l->Var >> 50) % 3 == 0) {
            // curled up in the hollow, a rabbit or a fox
            WorldKind k = world_Rabbit;
            if ((l->Var >> 52) % 2 == 0) {
                k = world_Fox;
            }
            int turn;
            world_Thing_Model(&lg, &turn);
            double a = (double)turn * 2 * M_PI / art_Turns; // the model's +X, where the hollow end lies
            WorldThing c = at(l, k, 10 * sin(a), 10 * cos(a) + 1, l->Var);
            c.Flip = sin(a) < 0;
            vec_push(&out, c);
        }
        break;
    }
    case world_LStones:
    case world_LMaples: {
        int n = 7;
        double rx = 26.0, ry = 20.0;
        WorldKind k = world_StandingStone;
        if (l->Kind == world_LMaples) {
            n = 6;
            rx = 34;
            ry = 26;
            k = world_Maple;
        }
        for (int i = 0; i < n; i++) {
            double a = (double)i / (double)n * 2 * M_PI + 0.3;
            vec_push(&out, at(l, k, cos(a) * rx, sin(a) * ry, l->Var + (uint64_t)i));
        }
        if (l->Kind == world_LStones) {
            vec_push(&out, at(l, world_Campfire, 0, 0, l->Var));
        }
        break;
    }
    }
    if (l->Kind != world_LNone) {
        vec_push(&out, at(l, world_Signpost, 16, 16, l->Var));
    }
    if (l->Kind != world_LNone && (l->Var >> 48) % 3 == 0) {
        vec_push(&out, at(l, world_Dog, -20, 12, l->Var)); // about one landmark in three has a dog dozing by it
    }
    return out;
}

static WorldSeg *trail(World *w, const WorldLandmark *a, const WorldLandmark *b) {
    enum { n = world_TrailN };
    double dx = b->X - a->X, dy = b->Y - a->Y;
    double l = hypot(dx, dy);
    double px = -dy / l, py = dx / l;
    double bend = ((double)(art_Hash(w->Seed + 32, (int)a->X, (int)b->Y) % 1000) / 1000 - 0.5) * 0.5 * l;
    double cx = (a->X + b->X) / 2 + px * bend, cy = (a->Y + b->Y) / 2 + py * bend;
    double pts[n + 1][2];
    for (int i = 0; i < n + 1; i++) {
        double t = (double)i / (double)n;
        double u = 1 - t;
        double x = u * u * a->X + 2 * u * t * cx + t * t * b->X;
        double y = u * u * a->Y + 2 * u * t * cy + t * t * b->Y;
        // a gentle meander so trails wander like they were walked, not drawn
        double m = sin(t * M_PI * 3 + (double)(a->Var % 7)) * 14 * sin(t * M_PI);
        x = x + px * m;
        y = y + py * m;
        if (world_World_Depth(w, x, y) >= world_WadeDepth) {
            return NULL;
        }
        pts[i][0] = x;
        pts[i][1] = y;
    }
    WorldSeg *segs = xmalloc(sizeof(WorldSeg) * n);
    for (int i = 0; i < n; i++) {
        segs[i] = (WorldSeg){pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]};
    }
    return segs;
}

void world_World_freeEdges(World *w) {
    for (size_t i = 0; i < w->edges.cap; i++) {
        if (map_used(&w->edges, i)) {
            const WorldEdgeData *e = map_val(&w->edges, i);
            free(e->segs);
        }
    }
}

// edge returns the flattened trail between two landmark cells, or none if it would cross deep water.
static WorldEdgeData edge(World *w, int ax, int ay, int bx, int by) {
    int32_t k[4] = {(int32_t)ax, (int32_t)ay, (int32_t)bx, (int32_t)by};
    const WorldEdgeData *hit = map_get(&w->edges, k);
    if (hit) {
        return hit[0];
    }
    if (w->edges.len > 1 << 14) {
        world_World_freeEdges(w);
        map_clear(&w->edges);
    }
    WorldEdgeData e = {0};
    WorldLandmark a = world_World_Landmark(w, ax, ay), b = world_World_Landmark(w, bx, by);
    if (a.Kind != world_LNone && b.Kind != world_LNone) {
        e.segs = trail(w, &a, &b);
        e.n = e.segs ? world_TrailN : 0;
    }
    e.x0 = HUGE_VAL;
    e.y0 = HUGE_VAL;
    e.x1 = -HUGE_VAL;
    e.y1 = -HUGE_VAL;
    for (int i = 0; i < e.n; i++) {
        const WorldSeg *s = &e.segs[i];
        e.x0 = fmin(e.x0, fmin(s->AX, s->BX));
        e.x1 = fmax(e.x1, fmax(s->AX, s->BX));
        e.y0 = fmin(e.y0, fmin(s->AY, s->BY));
        e.y1 = fmax(e.y1, fmax(s->AY, s->BY));
    }
    WorldEdgeData *v = map_put(&w->edges, k, NULL);
    v[0] = e;
    return e;
}

static const int trailNb[3][2] = {{1, 0}, {0, 1}, {1, 1}};

int world_World_TrailFrom(World *w, int ax, int ay, int bx, int by, double pts[world_TrailN + 1][2]) {
    for (int j = 0; j < 3; j++) {
        bool fwd = bx - ax == trailNb[j][0] && by - ay == trailNb[j][1];
        bool back = ax - bx == trailNb[j][0] && ay - by == trailNb[j][1];
        if (!fwd && !back) {
            continue;
        }
        WorldEdgeData e = fwd ? edge(w, ax, ay, bx, by) : edge(w, bx, by, ax, ay);
        for (int i = 0; i <= e.n && e.n > 0; i++) {
            int k = fwd ? i : e.n - i;
            pts[i][0] = k < e.n ? e.segs[k].AX : e.segs[k - 1].BX;
            pts[i][1] = k < e.n ? e.segs[k].AY : e.segs[k - 1].BY;
        }
        return e.n;
    }
    return 0;
}

bool world_World_NearestTrail(World *w, double x, double y, double r, int cells[4], int *seg) {
    double best = r;
    bool ok = false;
    int c0 = (int)floor((x - r) / world_LmW) - 1, r0 = (int)floor((y - r) / world_LmH) - 1;
    int c1 = (int)floor((x + r) / world_LmW) + 1, r1 = (int)floor((y + r) / world_LmH) + 1;
    for (int cy = r0; cy <= r1; cy++) {
        for (int cx = c0; cx <= c1; cx++) {
            for (int j = 0; j < 3; j++) {
                WorldEdgeData e = edge(w, cx, cy, cx + trailNb[j][0], cy + trailNb[j][1]);
                if (e.x1 < x - r || e.x0 > x + r || e.y1 < y - r || e.y0 > y + r) {
                    continue;
                }
                for (int i = 0; i < e.n; i++) {
                    double d = world_SegDist(&e.segs[i], 1, x, y);
                    if (d < best) {
                        best = d;
                        ok = true;
                        cells[0] = cx;
                        cells[1] = cy;
                        cells[2] = cx + trailNb[j][0];
                        cells[3] = cy + trailNb[j][1];
                        seg[0] = i;
                    }
                }
            }
        }
    }
    return ok;
}

// Segments returns every trail segment that may lie within a box, so callers can test many pixels cheaply.
WorldSegs world_World_Segments(World *w, double x0, double y0, double x1, double y1) {
    static const int nb[3][2] = {{1, 0}, {0, 1}, {1, 1}};
    WorldSegs out = {0};
    int c0 = (int)floor(x0 / world_LmW) - 1, r0 = (int)floor(y0 / world_LmH) - 1;
    int c1 = (int)floor(x1 / world_LmW) + 1, r1 = (int)floor(y1 / world_LmH) + 1;
    for (int cy = r0; cy <= r1; cy++) {
        for (int cx = c0; cx <= c1; cx++) {
            for (int j = 0; j < 3; j++) {
                WorldEdgeData e = edge(w, cx, cy, cx + nb[j][0], cy + nb[j][1]);
                if (e.x1 < x0 || e.x0 > x1 || e.y1 < y0 || e.y0 > y1) {
                    continue; // the whole trail misses the box
                }
                for (int i = 0; i < e.n; i++) {
                    WorldSeg s = e.segs[i];
                    if (fmax(s.AX, s.BX) < x0 || fmin(s.AX, s.BX) > x1 || fmax(s.AY, s.BY) < y0 ||
                        fmin(s.AY, s.BY) > y1) {
                        continue;
                    }
                    vec_push(&out, s);
                }
            }
        }
    }
    return out;
}

double world_SegDist(const WorldSeg *segs, int n, double x, double y) {
    double best = HUGE_VAL;
    for (int i = 0; i < n; i++) {
        const WorldSeg *s = &segs[i];
        double dx = s->BX - s->AX, dy = s->BY - s->AY;
        double t = fmax(0, fmin(1, ((x - s->AX) * dx + (y - s->AY) * dy) / (dy * dy + dx * dx)));
        best = fmin(best, hypot(x - (s->AX + t * dx), y - (s->AY + t * dy)));
    }
    return best;
}

// PathWidth wobbles along the trail so its edges look trodden rather than ruled.
double world_World_PathWidth(const World *w, double x, double y) {
    return 2.4 + art_Noise(w->Seed + 33, x / 9, y / 9) * 1.6;
}

// PathDist is the distance from a point to the nearest trail.
double world_World_PathDist(World *w, double x, double y) {
    WorldSegs segs = world_World_Segments(w, x - 30, y - 30, x + 30, y + 30);
    double d = world_SegDist(segs.data, segs.len, x, y);
    vec_free(&segs);
    return d;
}

// NearestOnTrail returns the closest trail point within r and the trail's direction there.
bool world_World_NearestOnTrail(World *w, double x, double y, double r, double *px, double *py, double *dx,
                                double *dy) {
    double best = r;
    bool ok = false;
    px[0] = py[0] = dx[0] = dy[0] = 0;
    WorldSegs segs = world_World_Segments(w, x - r, y - r, x + r, y + r);
    for (int i = 0; i < segs.len; i++) {
        const WorldSeg *s = &segs.data[i];
        double sx = s->BX - s->AX, sy = s->BY - s->AY;
        double l2 = sy * sy + sx * sx;
        double t = fmax(0, fmin(1, ((x - s->AX) * sx + (y - s->AY) * sy) / l2));
        double qx = s->AX + t * sx, qy = s->AY + t * sy;
        double d = hypot(x - qx, y - qy);
        if (d < best) {
            double l = sqrt(l2);
            best = d;
            px[0] = qx;
            py[0] = qy;
            dx[0] = sx / l;
            dy[0] = sy / l;
            ok = true;
        }
    }
    vec_free(&segs);
    return ok;
}

// Puddles lists the puddle spots along trails within a box.
WorldPuddles world_World_Puddles(World *w, double x0, double y0, double x1, double y1) {
    WorldPuddles out = {0};
    WorldSegs segs = world_World_Segments(w, x0, y0, x1, y1);
    for (int i = 0; i < segs.len; i++) {
        WorldSeg s = segs.data[i];
        uint64_t h = art_Hash(w->Seed + 34, (int)(s.AX * 7 + s.BX), (int)(s.AY * 7 + s.BY));
        if (h % 100 >= 30) {
            continue;
        }
        double f = 0.2 + (double)((h >> 8) % 60) / 100;
        WorldPuddle p = {.X = s.AX + (s.BX - s.AX) * f,
                         .Y = s.AY + (s.BY - s.AY) * f,
                         .RX = 3 + (double)((h >> 16) % 4),
                         .RY = 2 + (double)((h >> 24) % 2)};
        if (p.X < x0 || p.X > x1 || p.Y < y0 || p.Y > y1) {
            continue;
        }
        ArtSample smp = world_World_AtF(w, p.X, p.Y, NULL);
        if (smp.Kind == art_KSnow || smp.Kind == art_KIce || smp.WaterH > smp.H) {
            continue;
        }
        vec_push(&out, p);
    }
    vec_free(&segs);
    return out;
}

// fallsNear seeks water at the foot of a tall bank facing the viewer, where a waterfall can spill.
static bool fallsNear(World *w, WorldLandmark *l) {
    for (int iy = -60; iy <= 60; iy += 6) {
        for (int ix = -60; ix <= 60; ix += 6) {
            double x = l->X + (double)ix, y = l->Y + (double)iy;
            if (world_World_Depth(w, x, y) < 0.8 || world_World_Depth(w, x - 8, y) < 0.3 ||
                world_World_Depth(w, x + 8, y) < 0.3 || world_World_Depth(w, x, y + 8) < 0.3) {
                continue;
            }
            for (int d = 2; d <= 10; d++) {
                if (world_World_Depth(w, x, y - (double)d) <= 0 && world_World_Surface(w, x, y - (double)d) > 11) {
                    l->FX = x;
                    l->FY = y;
                    return true;
                }
            }
        }
    }
    return false;
}
