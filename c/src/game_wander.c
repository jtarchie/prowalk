#include "game_internal.h"

#include <stdlib.h>

// openWay is the bearing with the longest run of walkable ground, leaning toward the journey.
static double openWay(World *w, const GamePlayer *p, double journey) {
    double best = journey, bestScore = -HUGE_VAL;
    for (int i = 0; i < 16; i++) {
        double a = (double)i * M_PI / 8;
        double reach = 0.0;
        for (int di = 8; di <= 160; di += 8) {
            double d = (double)di;
            double dep = world_World_Depth(w, cos(a) * d + p->X, sin(a) * d + p->Y);
            if (dep >= game_stepDeep) {
                break;
            }
            reach = d;
            if (dep > 0) {
                reach -= 4; // dry beats wading
            }
        }
        double s = 40 * cos(a - journey) + reach;
        if (s > bestScore) {
            best = a;
            bestScore = s;
        }
    }
    return best;
}

typedef struct {
    double a, base;
    int i;
} cand;

static int cmpCand(const void *x, const void *y) {
    const cand *a = x, *b = y;
    if (a->base != b->base) {
        return a->base < b->base ? -1 : 1;
    }
    return (a->i > b->i) - (a->i < b->i);
}

void game_Wander_Dir(GameWander *wd, World *w, const GamePlayer *p, double *dxo, double *dyo) {
    wd->t++;
    // the journey hangs off a base bearing that turns once an hour; stalls step a quarter turn to one side, then the
    // other, never back
    if (++wd->jTicks >= 3600) {
        if (((p->Y - wd->jy) * sin(wd->Journey) + (p->X - wd->jx) * cos(wd->Journey)) >= 500) {
            wd->side = 0;
        } else if (wd->side == 0) {
            wd->side = copysign(1, art_Noise(97, wd->t / 3600, 0) - 0.5);
        } else {
            wd->side = -wd->side;
        }
        wd->jx = p->X;
        wd->jy = p->Y;
        wd->jTicks = 0;
    }
    double target = (wd->side * M_PI) * 0.5 + (wd->t / (60 * 3600) * 2 * M_PI); // Go turns /2 into *0.5 and fuses it
    wd->Journey = remainder(target - wd->Journey, 2 * M_PI) * 0.01 + wd->Journey;
    wd->Desire = (art_Noise(99, wd->t / 900, 0) - 0.5) * 0.004 + wd->Desire;
    wd->Desire = remainder(wd->Journey - wd->Desire, 2 * M_PI) * 0.002 + wd->Desire;
    // stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
    if (++wd->checkTicks >= 600) {
        if (((p->Y - wd->checkY) * sin(wd->Desire) + (p->X - wd->checkX) * cos(wd->Desire)) < 150) {
            wd->Desire += M_PI / 2;
        }
        wd->checkX = p->X;
        wd->checkY = p->Y;
        wd->checkTicks = 0;
    }
    // watchdog: barely moved in 10 s (circling a trail fork, pinned at a wading limit) means commit to the most open
    // way for a while
    if (++wd->stallT >= 600) {
        // a real 10 s walk covers ~480 px; contour circles span 70–90 px, and any loop turns the heading a full circle;
        // and out-and-back: under 120 px from where it was 30 s ago
        const double *back = wd->past[wd->pi];
        if (hypot(p->X - wd->sx, p->Y - wd->sy) < 80 || fabs(wd->Heading - wd->sh) > 2 * M_PI ||
            (wd->seen >= 3 && hypot(p->X - back[0], p->Y - back[1]) < 120)) {
            wd->Desire = openWay(w, p, wd->Journey);
            wd->escape = 300;
            wd->Stalled = true;
        }
        wd->sx = p->X;
        wd->sy = p->Y;
        wd->sh = wd->Heading;
        wd->stallT = 0;
        wd->past[wd->pi][0] = p->X;
        wd->past[wd->pi][1] = p->Y;
        wd->pi = (wd->pi + 1) % 3;
        wd->seen++;
    }
    double qx, qy, tx, ty;
    if (wd->escape > 0) {
        wd->escape--;
    } else if (world_World_NearestOnTrail(w, p->X, p->Y, 90, &qx, &qy, &tx, &ty) &&
               fabs(ty * sin(wd->Journey) + tx * cos(wd->Journey)) > 0.3) {
        // trails pull the goal: step onto a nearby one, then follow it the way we were already heading
        if ((ty * sin(wd->Journey) + tx * cos(wd->Journey)) < 0) {
            tx = -tx;
            ty = -ty;
        }
        double d = hypot(qx - p->X, qy - p->Y);
        if (d > 3) {
            tx = (qx - p->X) / d * 0.8 + tx;
            ty = (qy - p->Y) / d * 0.8 + ty;
        }
        wd->Desire = atan2(ty, tx);
    }
    double best = wd->Heading, bestCost = HUGE_VAL;
    double here;
    double hereDepth = world_World_DepthSurface(w, p->X, p->Y, &here);
    double deep = fmax(game_stepDeep, hereDepth); // the same limit Step walks to, or it aims where it can't go
    double pull = 1.2;
    if (wd->escape > 0) {
        pull = 4; // escaping: the way out beats slope and habit
    }
    // nearly a full circle of bearings, so a dead end can always be turned out of; tried cheapest-turn first, since
    // probes only add cost and a bearing whose turn alone already loses needs no probing
    cand cands[25];
    for (int i = 0; i < 25; i++) {
        double a = (double)(i - 12) * 0.25 + wd->Heading;
        cands[i].a = a;
        cands[i].i = i;
        cands[i].base = game_angDiff(a, wd->Heading) * 0.8 + game_angDiff(a, wd->Desire) * pull;
    }
    qsort(cands, 25, sizeof cands[0], cmpCand);
    int bestI = -1;
    for (int ci = 0; ci < 25; ci++) {
        cand c = cands[ci];
        if (c.base > bestCost || (c.base == bestCost && c.i > bestI)) {
            break; // sorted: no later bearing can beat (or tie ahead of) the best
        }
        double ux = cos(c.a), uy = sin(c.a);
        double cost = c.base;
        static const double probes[4] = {2, 12, 28, 48}; // 2: the very next step, or a sheer shelf at the shore pins us
        for (int k = 0; k < 4; k++) {
            double d = probes[k];
            double surf;
            double dep = world_World_DepthSurface(w, ux * d + p->X, uy * d + p->Y, &surf);
            if (dep >= deep) {
                cost += 600 / d;
                break;
            }
            if (dep > 0) {
                cost += 2; // wading is allowed but a hiker prefers dry feet, and it halves the pace
            }
            cost = fabs(surf - here) / d * 1.5 + cost;
        }
        if (cost < bestCost || (cost == bestCost && c.i < bestI)) {
            best = c.a;
            bestCost = cost;
            bestI = c.i;
        }
    }
    double diff = remainder(best - wd->Heading, 2 * M_PI);
    wd->Heading += fmax(-0.05, fmin(0.05, diff));
    dxo[0] = cos(wd->Heading);
    dyo[0] = sin(wd->Heading);
}

double game_angDiff(double a, double b) { return fabs(remainder(a - b, 2 * M_PI)); }
