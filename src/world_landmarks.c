#include "world_internal.h"

#include <stdlib.h>
#include <string.h>

static bool fallsNear(World *w, WorldLandmark *l);

// shoreNear seeks a spot by the landmark for a lighthouse (dry, with wide water beyond) or a wreck (shallows under a
// bank), and keeps it in FX, FY.
static bool shoreNear(World *w, WorldLandmark *l, bool light) {
    for (int iy = -66; iy <= 66; iy += 6) {
        for (int ix = -66; ix <= 66; ix += 6) {
            double x = l->X + (double)ix, y = l->Y + (double)iy, d = world_World_WaterDepth(w, x, y);
            if (light ? (d > -1.5 || d < -7) : (d < 0.4 || d > 1.6)) {
                continue;
            }
            for (int k = 0; k < 8; k++) {
                double c = cos(k * M_PI / 4), s = sin(k * M_PI / 4);
                bool ok = light ? world_World_WaterDepth(w, x + c * 22, y + s * 22) > 1 &&
                                      world_World_WaterDepth(w, x + c * 60, y + s * 60) > 4 &&
                                      world_World_WaterDepth(w, x + c * 110, y + s * 110) > 4
                                : world_World_WaterDepth(w, x + c * 10, y + s * 10) < 0 &&
                                      world_World_WaterDepth(w, x - c * 24, y - s * 24) > 1;
                if (ok) {
                    l->FX = x;
                    l->FY = y;
                    return true;
                }
            }
        }
    }
    return false;
}

// rim reports a highland edge where the land falls away toward the camera's first view, which is the way a bench
// faces: a lookout is only worth the name if the seat looks out.
static bool rim(World *w, const WorldLandmark *l, const WorldTheme *th) {
    return th->High > 0.5 && world_rawSurface(w, l->X, l->Y + 90) < world_rawSurface(w, l->X, l->Y) - 60;
}

// rarePlace turns a cairn into one of the rare places if the land here suits any, starting from a different one each
// time so none crowds out the rest.
static void rarePlace(World *w, WorldLandmark *l, ArtSample sm, const WorldTheme *th) {
    bool snow = sm.Kind == art_KSnow;
    if (rim(w, l, th)) {
        l->Kind = world_LLookout;
        return;
    }
    if (th->Dry > 0.7) {
        // before the rest, so the rotation below, and every other place, stays as it was
        uint64_t pick = (l->Var >> 52) % 3;
        l->Kind = pick == 1 ? world_LCabin : pick == 2 && sm.Kind == art_KSlick ? world_LTracks : world_LArch;
        return;
    }
    for (int i = 0; i < 8; i++) {
        WorldLKind k = (WorldLKind)(world_LRuin + ((l->Var >> 56) + (uint64_t)i) % 8);
        bool ok = false;
        switch (k) {
        case world_LRuin:
            ok = th->Gold > 0.7 && !snow;
            break;
        case world_LSpring:
            ok = snow;
            break;
        case world_LRing:
            ok = th->Wood > 0.5 && !snow && th->Dry < 0.3;
            break;
        case world_LLighthouse:
            ok = shoreNear(w, l, true);
            break;
        case world_LDen:
            ok = (th->Wood > 0.3 || th->Autumn > 0.5) && !snow && th->Dry < 0.3;
            break;
        case world_LWreck:
            ok = shoreNear(w, l, false);
            break;
        case world_LOrchard:
            ok = th->Wood < 0.35 && th->Gold < 0.5 && th->High < 0.3 && !snow && th->Dry < 0.3;
            break;
        default:
            break; // the lookout was tried first, above: rims are scarce
        }
        if (ok) {
            l->Kind = k;
            return;
        }
    }
}

static WorldLandmark placeLandmark(World *w, int cx, int cy) {
    uint64_t h = art_Hash(w->Seed + 30, cx, cy);
    if (h % 10 >= 8) {
        return (WorldLandmark){0};
    }
    for (int i = 0; i < 8; i++) {
        uint64_t hh = art_Hash(w->Seed + 31, cx * 8 + i, cy);
        double x = (double)(cx * world_LmW) + world_LmW * (0.2 + 0.6 * (double)(hh % 1000) / 1000);
        double y = (double)(cy * world_LmH) + world_LmH * (0.2 + 0.6 * (double)((hh >> 16) % 1000) / 1000);
        if (world_World_WaterDepth(w, x, y) > -3 ||
            fabs(world_rawSurface(w, x + 10, y) - world_rawSurface(w, x - 10, y)) > 6) {
            continue;
        }
        WorldTheme th;
        ArtSample sm = world_World_AtF(w, x, y, &th);
        WorldLandmark l = {.X = x, .Y = y, .Var = hh};
        if ((hh >> 44) % 6 != 0) {
            l.Kind = world_LCairn;
            if ((hh >> 28) % 12 == 0) {
                rarePlace(w, &l, sm, &th);
            } else if ((hh >> 28) % 12 < 5 && rim(w, &l, &th)) {
                l.Kind = world_LLookout; // rims are scarce, so one gets more chances than other ground
            }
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
    case world_LRuin:
        return 50;
    case world_LOrchard:
    case world_LDen:
    case world_LLookout: // open enough that the view is not behind a wall of pines
        return 62;
    case world_LRing:
    case world_LArch:
        return 56;
    case world_LCabin:
        return 46;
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
    case world_LRuin:
        // three ruins on the same paved floor: a gateway, the corner of a hall, or a hall's pillars
        if ((l->Var >> 58) % 3 != 0) {
            vec_push(&out, at(l, (l->Var >> 58) % 3 == 1 ? world_Gate : world_Hall, 0, world_RuinDY, l->Var));
            break;
        }
        for (int i = 0; i < 10; i++) { // some whole, some broken, some gone
            int col = i < 8 ? i % 4 : (i - 8) * 3, row = i < 4 ? 0 : i < 8 ? 2 : 1;
            uint64_t v = art_Hash(l->Var, i, 3);
            if (v % 4 != 0 || (col % 3 == 0 && row != 1)) { // the corners always stand, so it reads as a hall
                vec_push(&out, at(l, world_Column, (col - 1.5) * 18, world_RuinDY + (row - 1) * 16, v >> 8));
            }
        }
        break;
    case world_LSpring: {
        WorldThing st = at(l, world_Steam, 0, 3, l->Var);
        st.Shadow = false;
        vec_push(&out, st);
        vec_push(&out, at(l, world_Bench, -26, -8, l->Var)); // a seat to wait out the night by the warm water
        break;
    }
    case world_LCabin:
        vec_push(&out, at(l, world_Cabin, -8, -34, l->Var));
        vec_push(&out, at(l, world_OreCart, 24, -24, l->Var + 1));
        break;
    case world_LArch:
        vec_push(&out, at(l, world_Arch, -4, -30, l->Var)); // set back from the junction, so the trail looks through it
        vec_push(&out, at(l, world_Hoodoo, -44, -18, l->Var + 1));
        vec_push(&out, at(l, world_Hoodoo, 34, -38, l->Var + 2));
        vec_push(&out, at(l, world_Hoodoo, 42, -26, l->Var + 3));
        break;
    case world_LRing:
        for (int i = 0; i < 11; i++) { // beside the junction, not under it: nobody walks through a ring
            double a = (double)i / 11 * 2 * M_PI + 0.2;
            WorldThing m = at(l, world_Shroom, cos(a) * 18 - 30, sin(a) * 13 - 24, l->Var + (uint64_t)i);
            m.Shadow = false;
            vec_push(&out, m);
        }
        break;
    case world_LLighthouse:
        vec_push(&out,
                 ((WorldThing){
                     .Kind = world_Lighthouse, .Var = l->Var, .WX = (int)l->FX, .WY = (int)l->FY, .Shadow = true}));
        break;
    case world_LDen:
        vec_push(&out, at(l, world_Den, -32, -22, l->Var)); // back from the trail
        vec_push(&out, at(l, world_Fox, -8, -14, l->Var));  // the family is at home
        vec_push(&out, at(l, world_Fox, -52, -6, l->Var + 1));
        break;
    case world_LWreck:
        vec_push(&out, ((WorldThing){.Kind = world_Wreck, .Var = l->Var, .WX = (int)l->FX, .WY = (int)l->FY}));
        for (int i = 0; i < 3; i++) { // herons fishing round it; the game wakes them only at dawn
            static const int hx[3] = {-26, 24, 6}, hy[3] = {4, 0, 12};
            vec_push(&out, ((WorldThing){.Kind = world_Heron,
                                         .Var = art_Hash(l->Var, i, 5),
                                         .WX = (int)l->FX + hx[i],
                                         .WY = (int)l->FY + hy[i],
                                         .Shadow = true}));
        }
        break;
    case world_LOrchard:
        for (int i = 0; i < 6; i++) { // planted in rows, which no wild wood is; the trail runs between two of them
            uint64_t v = art_Hash(l->Var, i, 4);
            vec_push(&out, at(l, world_FruitTree, (i % 3) * 30 - 45 + (double)(v % 5), i < 3 ? -28 : -2, v));
        }
        vec_push(&out, at(l, world_Deer, -42, 12, l->Var)); // windfalls bring the deer
        break;
    case world_LLookout:
        vec_push(&out, at(l, world_Bench, 0, 0, l->Var));
        vec_push(&out, at(l, world_Lantern, -16, -2, l->Var));
        break;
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
        vec_push(&out, at(l, world_Signpost, world_SignDX, world_SignDY, l->Var));
    }
    if (l->Kind != world_LNone && (l->Var >> 48) % 3 == 0) {
        vec_push(&out, at(l, world_Dog, -20, 12, l->Var)); // about one landmark in three has a dog dozing by it
    }
    return out;
}

const char *world_LKind_Name(WorldLKind k) {
    static const char *const names[] = {"",
                                        "great oak",
                                        "standing stones",
                                        "old tower",
                                        "hilltop bench",
                                        "shrine",
                                        "maple grove",
                                        "",
                                        "hollow log",
                                        "waterfall",
                                        "ruin",
                                        "hot spring",
                                        "mushroom ring",
                                        "lighthouse",
                                        "fox den",
                                        "wreck",
                                        "orchard",
                                        "lookout",
                                        "arch",
                                        "",
                                        "miner's cabin"};
    return k < sizeof names / sizeof names[0] ? names[k] : "";
}

int world_World_SignTo(World *w, const WorldLandmark *from, WorldLandmark to[2]) {
    int cx = floor_div((int)from->X, world_LmW), cy = floor_div((int)from->Y, world_LmH), n = 0;
    double d[2] = {HUGE_VAL, HUGE_VAL};
    for (int j = cy - 3; j <= cy + 3; j++) {
        for (int i = cx - 3; i <= cx + 3; i++) {
            WorldLandmark l = world_World_Landmark(w, i, j);
            double dd = hypot(l.X - from->X, l.Y - from->Y);
            if (world_LKind_Name(l.Kind)[0] == 0 || (i == cx && j == cy)) {
                continue; // cairns are only junctions, and a sign never names the place it stands at
            }
            if (dd < d[0]) {
                d[0] = dd;
                to[0] = l;
                n = 1;
            }
        }
    }
    int t0 = n ? world_TurnTo(to[0].X - from->X, to[0].Y - from->Y) : 0;
    // board two names the nearest place further from where walks begin: following it always leads on, never round
    double out = hypot(from->X, from->Y) + world_LmH / 2.0;
    for (int pass = 0; pass < 2 && n == 1; pass++) {
        for (int j = cy - 3; j <= cy + 3; j++) {
            for (int i = cx - 3; i <= cx + 3; i++) {
                WorldLandmark l = world_World_Landmark(w, i, j);
                double dd = hypot(l.X - from->X, l.Y - from->Y);
                int off = abs((world_TurnTo(l.X - from->X, l.Y - from->Y) - t0 + art_Turns * 3 / 2) % art_Turns -
                              art_Turns / 2);
                bool want = world_LKind_Name(l.Kind)[0] != 0 && (pass == 1 || hypot(l.X, l.Y) > out);
                // the second board points somewhere else: two boards the same way say little
                if (want && !(i == cx && j == cy) && off >= art_Turns / 8 && dd < d[1]) {
                    d[1] = dd;
                    to[1] = l;
                }
            }
        }
        n += d[1] < HUGE_VAL;
    }
    return n;
}

int world_TurnTo(double dx, double dy) {
    return (((int)lround(atan2(dx, dy) * art_Turns / (2 * M_PI))) % art_Turns + art_Turns) % art_Turns;
}

uint64_t world_World_SignVar(World *w, const WorldLandmark *from) {
    WorldLandmark to[2];
    int n = world_World_SignTo(w, from, to);
    uint64_t v = (uint64_t)n;
    for (int i = 0; i < n; i++) {
        v |= (uint64_t)world_TurnTo(to[i].X - from->X, to[i].Y - from->Y) << (8 + 8 * i);
    }
    return v;
}

int world_Sign_Arms(uint64_t var, int turns[2]) {
    turns[0] = (int)((var >> 8) & 0xff);
    turns[1] = (int)((var >> 16) & 0xff);
    return (int)(var & 0xff);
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

#define bridgeMax 120.0 // longest crossing a bridge spans; wider water stops a trail
#define bridgeEnd 4.0   // how far a deck runs onto each bank

static const double bridgeW[] = {[world_BStones] = 4, [world_BPlank] = 6, [world_BArch] = 7, [world_BNatural] = 8};

// bridges spans each run of a trail through water a step would sink into with a straight deck from bank to bank; false
// if some run too deep to wade is too long to span, which drops the trail as deep water always has.
static bool bridges(World *w, WorldEdgeData *e) {
    const int sub = 16;
    bool wet = false;
    double deepest = 0, px = e->segs[0].AX, py = e->segs[0].AY, sx = 0, sy = 0;
    int si = 0;
    for (int i = 0; i < e->n; i++) {
        const WorldSeg *g = &e->segs[i];
        for (int k = 1; k <= sub; k++) {
            double t = (double)k / (double)sub;
            double x = g->AX + (g->BX - g->AX) * t, y = g->AY + (g->BY - g->AY) * t;
            double d = world_World_WaterDepth(w, x, y);
            bool now = d > 0.2;
            if (now && !wet) {
                sx = px;
                sy = py;
                si = i;
                deepest = 0;
            }
            deepest = fmax(deepest, d);
            bool last = i == e->n - 1 && k == sub;
            double dx = x - sx, dy = y - sy, l = hypot(dx, dy);
            bool ends = wet && (!now || last);
            if (ends && (now || deepest < 1 || l < 8 || l > bridgeMax || e->nbr == 4)) {
                // shallow or narrow water is waded as it always was, so puddle edges stay bare; too deep, the trail
                // goes
                if (deepest >= world_WadeDepth) {
                    return false;
                }
            } else if (ends) {
                double ux = dx / l, uy = dy / l;
                WorldTheme th;
                world_World_AtF(w, (sx + x) / 2, (sy + y) / 2, &th);
                WorldBridge b = {.AX = sx - ux * bridgeEnd,
                                 .AY = sy - uy * bridgeEnd,
                                 .BX = x + ux * bridgeEnd,
                                 .BY = y + uy * bridgeEnd,
                                 .L = l + 2 * bridgeEnd};
                // ponytail: log (woods) and rope (cold) bridges from board 24 wait; plank stands in for both
                b.Style = l < 16          ? world_BStones
                          : th.Dry > 0.5  ? world_BNatural
                          : th.Gold > 0.5 ? world_BArch
                                          : world_BPlank;
                b.W = bridgeW[b.Style];
                b.BankA = fmax(0, world_rawSurface(w, b.AX, b.AY));
                b.BankB = fmax(0, world_rawSurface(w, b.BX, b.BY));
                e->br[e->nbr++] = b;
                // the trail's bends over the water move onto the deck, so its painted ends and anyone following it
                // line up with the bridge instead of wading beside it
                for (int v = si; v < i; v++) {
                    double at = fmax(0, fmin(l, (e->segs[v].BX - sx) * ux + (e->segs[v].BY - sy) * uy));
                    e->segs[v].BX = e->segs[v + 1].AX = sx + ux * at;
                    e->segs[v].BY = e->segs[v + 1].AY = sy + uy * at;
                }
            }
            wet = now;
            px = x;
            py = y;
        }
    }
    return true;
}

bool world_Bridge_Hit(const WorldBridge *b, double x, double y, double *deck, double *along, double *across) {
    double dx = b->BX - b->AX, dy = b->BY - b->AY;
    double t = ((x - b->AX) * dx + (y - b->AY) * dy) / (b->L * b->L);
    double s = ((y - b->AY) * dx - (x - b->AX) * dy) / b->L;
    if (t < 0 || t > 1 || fabs(s) > b->W / 2) {
        return false;
    }
    // the deck steps up off each bank within a few px, then a plank bows a little and an arch humps with its length
    double k = fmin(1, fmin(t, 1 - t) * b->L / 6);
    k = k * k * (3 - 2 * k);
    double c = 1.2, hump = sin(M_PI * t);
    if (b->Style == world_BPlank) {
        c = 2.6 * k + fmin(2, b->L * 0.03) * hump;
    } else if (b->Style == world_BArch || b->Style == world_BNatural) {
        c = 3 * k + fmin(9, b->L * 0.14) * hump;
    }
    deck[0] = fmax(b->BankA + (b->BankB - b->BankA) * t, c);
    along[0] = t * b->L;
    across[0] = s;
    return true;
}

static WorldEdgeData edge(World *w, int ax, int ay, int bx, int by);

static bool bridgeIn(const WorldBridge *b, double x0, double y0, double x1, double y1) {
    double r = b->W / 2 + 2;
    return fmax(b->AX, b->BX) + r >= x0 && fmin(b->AX, b->BX) - r <= x1 && fmax(b->AY, b->BY) + r >= y0 &&
           fmin(b->AY, b->BY) - r <= y1;
}

// overlap: do two decks touch anywhere along their length
static bool overlap(const WorldBridge *a, const WorldBridge *b) {
    double bx = b->BX - b->AX, by = b->BY - b->AY;
    for (int k = 0; k <= 8; k++) {
        double x = a->AX + (a->BX - a->AX) * k / 8, y = a->AY + (a->BY - a->AY) * k / 8;
        double t = fmax(0, fmin(1, ((x - b->AX) * bx + (y - b->AY) * by) / (b->L * b->L)));
        if (hypot(x - b->AX - bx * t, y - b->AY - by * t) < (a->W + b->W) / 2 + 2) {
            return true;
        }
    }
    return false;
}

// nearCell gathers the bridges of every trail that can pass through a landmark cell: trails run to the next cell over
// and bend, so the cells around it count too.
static void nearCell(World *w, int cx, int cy) {
    static const int nb[3][2] = {{1, 0}, {0, 1}, {1, 1}};
    if (w->brOK && w->brCX == cx && w->brCY == cy) {
        return;
    }
    int n = 0;
    for (int y = cy - 1; y <= cy + 1; y++) {
        for (int x = cx - 1; x <= cx + 1; x++) {
            for (int j = 0; j < 3; j++) {
                WorldEdgeData e = edge(w, x, y, x + nb[j][0], y + nb[j][1]);
                for (int i = 0; i < e.nbr && n < (int)(sizeof w->br / sizeof w->br[0]); i++) {
                    w->br[n++] = e.br[i];
                }
            }
        }
    }
    w->brN = n;
    w->brCX = cx;
    w->brCY = cy;
    w->brOK = true;
}

int world_World_Bridges(World *w, double x0, double y0, double x1, double y1, WorldBridge *out, int max) {
    int c0 = floor_div((int)floor(x0), world_LmW), c1 = floor_div((int)floor(x1), world_LmW);
    int r0 = floor_div((int)floor(y0), world_LmH), r1 = floor_div((int)floor(y1), world_LmH);
    int n = 0;
    for (int cy = r0; cy <= r1; cy++) {
        for (int cx = c0; cx <= c1; cx++) {
            nearCell(w, cx, cy);
            for (int i = 0; i < w->brN && n < max; i++) {
                const WorldBridge *b = &w->br[i];
                bool seen = false;
                for (int k = 0; k < n && !seen; k++) {
                    seen = out[k].AX == b->AX && out[k].AY == b->AY;
                }
                if (!seen && bridgeIn(b, x0, y0, x1, y1)) {
                    out[n++] = *b;
                }
            }
        }
    }
    return n;
}

int world_World_BridgeAt(World *w, double x, double y) {
    WorldBridge bs[world_BridgesMax];
    int n = world_World_Bridges(w, x, y, x, y, bs, world_BridgesMax);
    for (int i = 0; i < n; i++) {
        double deck, along, across;
        if (world_Bridge_Hit(&bs[i], x, y, &deck, &along, &across)) {
            return bs[i].Style;
        }
    }
    return -1;
}

// overWreck: a deck over a wreck would bury it, so the trail that needs that deck goes
static bool overWreck(World *w, const WorldEdgeData *e) {
    for (int i = 0; i < e->nbr; i++) {
        WorldBridge b = e->br[i];
        int cx = floor_div((int)b.AX, world_LmW), cy = floor_div((int)b.AY, world_LmH);
        b.W += 16;
        for (int y = cy - 1; y <= cy + 1; y++) {
            for (int x = cx - 1; x <= cx + 1; x++) {
                WorldLandmark l = world_World_Landmark(w, x, y);
                double deck, along, across;
                if (l.Kind == world_LWreck && world_Bridge_Hit(&b, l.FX, l.FY, &deck, &along, &across)) {
                    return true;
                }
            }
        }
    }
    return false;
}

// rawEdge returns the flattened trail between two landmark cells, or none if it would cross deep water, before edge
// weighs its bridges against its neighbours'.
static WorldEdgeData rawEdge(World *w, int ax, int ay, int bx, int by) {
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
    if (e.n && (!bridges(w, &e) || overWreck(w, &e))) {
        free(e.segs);
        e.segs = NULL;
        e.n = 0;
        e.nbr = 0;
    }
    WorldEdgeData *v = map_put(&w->edges, k, NULL);
    v[0] = e;
    return e;
}

// edge is a trail as walked. Two trails often cross a river side by side, and their decks would merge into one wide
// muddle; the deck lying first by place keeps the spot and the other trail goes, as if it met deep water. Both sides
// judge from the raw bridges alone, so the outcome never depends on which trail was asked about first.
static WorldEdgeData edge(World *w, int ax, int ay, int bx, int by) {
    static const int nb[3][2] = {{1, 0}, {0, 1}, {1, 1}};
    WorldEdgeData e = rawEdge(w, ax, ay, bx, by);
    if (e.state == 0) {
        WorldBridge mine[4];
        int nm = e.nbr;
        memcpy(mine, e.br, sizeof mine);
        bool lose = false;
        for (int i = 0; i < nm && !lose; i++) {
            int cx = floor_div((int)floor(mine[i].AX), world_LmW);
            int cy = floor_div((int)floor(mine[i].AY), world_LmH);
            for (int y = cy - 2; y <= cy + 2 && !lose; y++) {
                for (int x = cx - 2; x <= cx + 2 && !lose; x++) {
                    for (int j = 0; j < 3 && !lose; j++) {
                        if (x == ax && y == ay && x + nb[j][0] == bx && y + nb[j][1] == by) {
                            continue;
                        }
                        WorldEdgeData o = rawEdge(w, x, y, x + nb[j][0], y + nb[j][1]);
                        for (int k = 0; k < o.nbr && !lose; k++) {
                            const WorldBridge *ob = &o.br[k];
                            lose = overlap(&mine[i], ob) &&
                                   (ob->AX < mine[i].AX || (ob->AX == mine[i].AX && ob->AY < mine[i].AY));
                        }
                    }
                }
            }
        }
        rawEdge(w, ax, ay, bx, by); // the lookups above may have evicted it: the memo is of a pure function
        int32_t key[4] = {(int32_t)ax, (int32_t)ay, (int32_t)bx, (int32_t)by};
        WorldEdgeData *p = map_get(&w->edges, key);
        p->state = lose ? 2 : 1;
        e = *p;
    }
    if (e.state == 2) {
        e.n = 0;
        e.nbr = 0;
    }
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
    // potholes: basins worn into bare slickrock, in clusters, off the trails; they fill and dry like the puddles
    enum { step = 20 };
    for (int gy = floor_div((int)floor(y0) - 8, step); gy <= floor_div((int)floor(y1) + 8, step); gy++) {
        for (int gx = floor_div((int)floor(x0) - 8, step); gx <= floor_div((int)floor(x1) + 8, step); gx++) {
            uint64_t h = art_Hash(w->Seed + 35, gx, gy);
            if (h % 100 >= 14 || art_Noise(w->Seed + 36, gx / 9.0, gy / 9.0) < 0.55) {
                continue;
            }
            WorldPuddle p = {.X = gx * step + (double)((h >> 8) % step),
                             .Y = gy * step + (double)((h >> 16) % step),
                             .RX = 3 + (double)((h >> 24) % 5),
                             .RY = 2 + (double)((h >> 32) % 3)};
            if (p.X < x0 || p.X > x1 || p.Y < y0 || p.Y > y1) {
                continue;
            }
            ArtSample smp = world_World_AtF(w, p.X, p.Y, NULL);
            if (smp.Kind == art_KSlick && smp.WaterH <= smp.H &&
                fabs(world_rawSurface(w, p.X + 6, p.Y) - world_rawSurface(w, p.X - 6, p.Y)) < 2.5 &&
                fabs(world_rawSurface(w, p.X, p.Y + 6) - world_rawSurface(w, p.X, p.Y - 6)) < 2.5) { // water lies flat
                vec_push(&out, p);
            }
        }
    }
    return out;
}

// fallsNear seeks water at the foot of a tall bank facing the viewer, where a waterfall can spill.
static bool fallsNear(World *w, WorldLandmark *l) {
    for (int iy = -60; iy <= 60; iy += 6) {
        for (int ix = -60; ix <= 60; ix += 6) {
            double x = l->X + (double)ix, y = l->Y + (double)iy;
            if (world_World_WaterDepth(w, x, y) < 0.8 || world_World_WaterDepth(w, x - 8, y) < 0.3 ||
                world_World_WaterDepth(w, x + 8, y) < 0.3 || world_World_WaterDepth(w, x, y + 8) < 0.3) {
                continue;
            }
            for (int d = 2; d <= 10; d++) {
                if (world_World_WaterDepth(w, x, y - (double)d) <= 0 && world_rawSurface(w, x, y - (double)d) > 11) {
                    l->FX = x;
                    l->FY = y;
                    return true;
                }
            }
        }
    }
    return false;
}
