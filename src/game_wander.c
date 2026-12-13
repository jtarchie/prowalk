// How the walker finds its own way when left alone: a slowly turning journey, trails taken when they suit it, and each
// step felt out round deep water and steep ground.
#include "game_internal.h"

#include <stdlib.h>

#define trailReach 90            // how far off a trail still counts as beside it
#define trailLost 150            // farther than this from its next point, a boat or a detour has carried us off
#define trailLag (5 * 60)        // this long without getting closer means the trail is blocked
#define trailBlocked (10 * 3600) // how long a blocked trail is left alone

bool game_Wander_seen(const GameWander *wd, int cx, int cy) {
    for (int i = 0; i < game_trailMemory && i < wd->rn; i++) {
        if (wd->recent[i][0] == cx && wd->recent[i][1] == cy) {
            return true;
        }
    }
    return false;
}

void game_Wander_remember(GameWander *wd, int cx, int cy) {
    if (game_Wander_seen(wd, cx, cy)) {
        return;
    }
    wd->recent[wd->rn % game_trailMemory][0] = cx;
    wd->recent[wd->rn % game_trailMemory][1] = cy;
    wd->rn++;
}

double game_angDiff(double a, double b) { return fabs(remainder(a - b, 2 * M_PI)); }

// openWay is the bearing with the longest run of walkable ground, leaning toward the journey.
static double openWay(World *w, const GamePlayer *p, double journey) {
    double best = journey, bestScore = -HUGE_VAL;
    for (int i = 0; i < 16; i++) {
        double a = i * M_PI / 8, reach = 0;
        for (int d = 8; d <= 160; d += 8) {
            double dep = world_World_Depth(w, cos(a) * d + p->X, sin(a) * d + p->Y);
            if (dep >= game_stepDeep) {
                break;
            }
            reach = d;
            if (dep > 0) {
                reach = reach - 4; // dry beats wading
            }
        }
        double s = 40 * cos(a - journey) + reach;
        if (s > bestScore) {
            best = a, bestScore = s;
        }
    }
    return best;
}

static bool blocked(const GameWander *wd, int ax, int ay, int bx, int by) {
    for (int i = 0; i < 4; i++) {
        const int *b = wd->blocked[i];
        if (wd->blockedT[i] > 0 && ((b[0] == ax && b[1] == ay && b[2] == bx && b[3] == by) ||
                                    (b[0] == bx && b[1] == by && b[2] == ax && b[3] == ay))) {
            return true;
        }
    }
    return false;
}

// giveUp leaves the trail being followed and keeps off it for a while.
static void giveUp(GameWander *wd) {
    if (!wd->Following) {
        return;
    }
    int *b = wd->blocked[wd->bi];
    b[0] = wd->from[0], b[1] = wd->from[1], b[2] = wd->to[0], b[3] = wd->to[1];
    wd->blockedT[wd->bi] = trailBlocked;
    wd->bi = (wd->bi + 1) % 4;
    wd->Following = false;
}

// acquire steps onto the nearest trail, heading for whichever end has not been visited lately.
static bool acquire(GameWander *wd, World *w, const GamePlayer *p) {
    int c[4], seg;
    if (!world_World_NearestTrail(w, p->X, p->Y, trailReach, c, &seg) || blocked(wd, c[0], c[1], c[2], c[3])) {
        return false;
    }
    bool sa = game_Wander_seen(wd, c[0], c[1]), sb = game_Wander_seen(wd, c[2], c[3]);
    if (sa && sb) {
        return false; // both ways lead back: walk on across country until a fresh trail turns up
    }
    bool fwd = sa;
    if (!sa && !sb) {
        double pts[world_TrailN + 1][2];
        world_World_TrailFrom(w, c[0], c[1], c[2], c[3], pts);
        fwd = (pts[seg + 1][0] - pts[seg][0]) * cos(wd->Journey) + (pts[seg + 1][1] - pts[seg][1]) * sin(wd->Journey) >=
              0;
    }
    int k = fwd ? 0 : 2;
    wd->from[0] = c[k], wd->from[1] = c[k + 1], wd->to[0] = c[2 - k], wd->to[1] = c[3 - k];
    wd->seg = fwd ? seg : world_TrailN - 1 - seg;
    wd->Following = true;
    wd->lead = HUGE_VAL;
    wd->lag = 0;
    game_Wander_remember(wd, wd->from[0], wd->from[1]);
    return true;
}

// onward picks the next trail out of the landmark just reached: not the one arrived by, not to one lately passed.
static bool onward(GameWander *wd, World *w) {
    static const int next[6][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}};
    int ax = wd->to[0], ay = wd->to[1], bx = 0, by = 0;
    game_Wander_remember(wd, ax, ay);
    double bestScore = -HUGE_VAL, pts[world_TrailN + 1][2];
    for (int i = 0; i < 6; i++) {
        int cx = ax + next[i][0], cy = ay + next[i][1];
        if (game_Wander_seen(wd, cx, cy) || blocked(wd, ax, ay, cx, cy) ||
            world_World_TrailFrom(w, ax, ay, cx, cy, pts) == 0) {
            continue;
        }
        double dx = pts[4][0] - pts[0][0], dy = pts[4][1] - pts[0][1];
        double score = (dx * cos(wd->Journey) + dy * sin(wd->Journey)) / hypot(dx, dy); // the one that best suits
        if (score > bestScore) {
            bestScore = score;
            bx = cx, by = cy;
        }
    }
    if (bestScore == -HUGE_VAL) {
        wd->Following = false;
        return false;
    }
    wd->from[0] = ax, wd->from[1] = ay, wd->to[0] = bx, wd->to[1] = by;
    wd->seg = 0;
    wd->lead = HUGE_VAL;
    wd->lag = 0;
    return true;
}

// follow aims the walker along its trail; false when there is no trail to follow and it should wander freely.
static bool follow(GameWander *wd, World *w, const GamePlayer *p) {
    for (int i = 0; i < 4; i++) {
        if (wd->blockedT[i] > 0) {
            wd->blockedT[i]--;
        }
    }
    if (!wd->Following && !acquire(wd, w, p)) {
        return false;
    }
    double pts[world_TrailN + 1][2];
    for (int turn = 0; turn < 2; turn++) {
        int n = world_World_TrailFrom(w, wd->from[0], wd->from[1], wd->to[0], wd->to[1], pts);
        if (n == 0) {
            wd->Following = false;
            return false;
        }
        // a point is passed once we are level with it, not only on top of it, so a step aside never sends us back
        for (; wd->seg < n - 1; wd->seg++, wd->lead = HUGE_VAL, wd->lag = 0) {
            const double *a = pts[wd->seg], *b = pts[wd->seg + 1];
            if ((p->X - b[0]) * (b[0] - a[0]) + (p->Y - b[1]) * (b[1] - a[1]) < 0) {
                break;
            }
        }
        // the landmark stands on the trail's end: turn onto the next trail from its clearing, not from its doorstep
        if (wd->seg < n - 3 || hypot(pts[n][0] - p->X, pts[n][1] - p->Y) > 26) {
            break;
        }
        if (turn == 1 || !onward(wd, w)) {
            wd->Following = false;
            return false;
        }
    }
    double tx = pts[wd->seg + 1][0], ty = pts[wd->seg + 1][1], d = hypot(tx - p->X, ty - p->Y);
    if (d > trailLost) {
        wd->Following = false;
        return false;
    }
    if (d < wd->lead - 1) {
        wd->lead = d;
        wd->lag = 0;
    } else if (++wd->lag > trailLag) {
        giveUp(wd);
        return false;
    }
    wd->Desire = atan2(ty - p->Y, tx - p->X);
    return true;
}

typedef struct {
    double a, base;
    int i;
} gameCand;

static int cheaperTurn(const void *x, const void *y) {
    const gameCand *a = x, *b = y;
    if (a->base != b->base) {
        return a->base < b->base ? -1 : 1;
    }
    return a->i - b->i;
}

// Wander_tick turns the walker's heading a little each tick; the game then walks it that way.
void game_Wander_tick(GameWander *wd, World *w, const GamePlayer *p) {
    wd->t++;
    if (p->Sitting) {
        return; // resting: no progress is expected, so the watchdogs must not count it as a stall
    }
    // the journey hangs off a bearing that turns once an hour; stalls step a quarter turn to one side, then the other
    if (++wd->jTicks >= 3600) {
        if ((p->Y - wd->jy) * sin(wd->Journey) + (p->X - wd->jx) * cos(wd->Journey) >= 500) {
            wd->side = 0;
        } else if (wd->side == 0) {
            wd->side = art_Noise(97, wd->t / 3600, 0) - 0.5 < 0 ? -1 : 1;
        } else {
            wd->side = -wd->side;
        }
        wd->jx = p->X, wd->jy = p->Y, wd->jTicks = 0;
    }
    double target = wd->side * M_PI * 0.5 + wd->t / (60 * 3600) * 2 * M_PI;
    wd->Journey = remainder(target - wd->Journey, 2 * M_PI) * 0.01 + wd->Journey;
    wd->Desire = (art_Noise(99, wd->t / 900, 0) - 0.5) * 0.004 + wd->Desire;
    wd->Desire = remainder(wd->Journey - wd->Desire, 2 * M_PI) * 0.002 + wd->Desire;
    // stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
    if (++wd->checkTicks >= 600) {
        if ((p->Y - wd->checkY) * sin(wd->Desire) + (p->X - wd->checkX) * cos(wd->Desire) < 150) {
            wd->Desire = wd->Desire + M_PI / 2;
        }
        wd->checkX = p->X, wd->checkY = p->Y, wd->checkTicks = 0;
    }
    // watchdog: barely moved in 10 s (circling a fork, pinned at a wading limit) means commit to the most open way
    if (++wd->stallT >= 600) {
        // a real 10 s walk covers ~480 px; a loop turns the heading a full circle; out-and-back ends near where it was
        double *past = wd->past[wd->pi];
        if (hypot(p->X - wd->sx, p->Y - wd->sy) < 80 || fabs(wd->Heading - wd->sh) > 2 * M_PI ||
            (wd->seen >= 3 && hypot(p->X - past[0], p->Y - past[1]) < 120)) {
            giveUp(wd);
            wd->Desire = openWay(w, p, wd->Journey);
            wd->escape = 300;
            wd->Stalled = true;
        }
        wd->sx = p->X, wd->sy = p->Y, wd->sh = wd->Heading, wd->stallT = 0;
        past[0] = p->X, past[1] = p->Y;
        wd->pi = (wd->pi + 1) % 3;
        wd->seen++;
    }
    bool trail = false;
    if (wd->escape > 0) {
        wd->escape--;
    } else {
        trail = follow(wd, w, p);
    }
    double here, hereDepth = world_World_DepthSurface(w, p->X, p->Y, &here);
    double deep = fmax(game_stepDeep, hereDepth); // the same limit a step walks to, or it aims where it can't go
    double pull = 1.2, steep = 1.5;
    if (wd->escape > 0) {
        pull = 4; // escaping: the way out beats slope and habit
    } else if (trail) {
        pull = 4; // on a trail: it leads, and its climbs are taken as they come
        steep = 0.3;
    }
    // nearly a full circle of bearings, so a dead end can always be turned out of; tried cheapest turn first
    gameCand cands[25];
    for (int i = 0; i < 25; i++) {
        double a = (i - 12) * 0.25 + wd->Heading;
        cands[i] = (gameCand){a, game_angDiff(a, wd->Heading) * 0.8 + game_angDiff(a, wd->Desire) * pull, i};
    }
    qsort(cands, 25, sizeof cands[0], cheaperTurn);
    static const int probes[4] = {2, 12, 28, 48}; // 2 is the very next step, or a shelf pins us
    double best = wd->Heading, bestCost = HUGE_VAL;
    int bestI = -1;
    for (int ci = 0; ci < 25; ci++) {
        const gameCand *c = &cands[ci];
        if (c->base > bestCost || (c->base == bestCost && c->i > bestI)) {
            break; // sorted, and probes only add: no later bearing can win
        }
        double ux = cos(c->a), uy = sin(c->a), cost = c->base;
        int k0 = 0;
        for (int h = 1; h <= 4 && k0 == 0; h++) { // half-pixel steps: a rail's corner can be under 1 px thick
            if (world_World_Depth(w, ux * h * 0.5 + p->X, uy * h * 0.5 + p->Y) >= deep) {
                cost = cost + 600; // a bridge's rail wall is thinner than the first probe's step: wading, it pinned us
                k0 = 4;
            }
        }
        for (int k = k0; k < 4; k++) {
            int d = probes[k];
            double surf, dep = world_World_DepthSurface(w, ux * d + p->X, uy * d + p->Y, &surf);
            if (dep >= deep) {
                cost = cost + 600.0 / d;
                break;
            }
            if (dep > 0) {
                cost = cost + 2; // wading is allowed but a hiker prefers dry feet, and it halves the pace
            }
            cost = fabs(surf - here) / d * steep + cost;
        }
        if (cost < bestCost || (cost == bestCost && c->i < bestI)) {
            best = c->a, bestCost = cost, bestI = c->i;
        }
    }
    double diff = remainder(best - wd->Heading, 2 * M_PI);
    if (!p->Moving && wd->swing * diff < 0) {
        diff = copysign(fabs(diff), wd->swing); // blocked: the bearings shift as it turns, so keep turning one way
    }
    if (diff != 0) {
        wd->swing = copysign(1, diff);
    }
    wd->Heading = wd->Heading + fmax(-0.05, fmin(0.05, diff));
}
