#include "game_internal.h"

#define climbPace 0.7 // along a ladder, against 0.35 scrambling up the bank beside it

// ladderAt is a ladder whose foot or top is at (x,y).
static bool ladderAt(Game *g, double x, double y, WorldLadder *out) {
    for (int cy = game_floorDiv((int)y - 40, world_LadH); cy <= game_floorDiv((int)y + 40, world_LadH); cy++) {
        for (int cx = game_floorDiv((int)x - 8, world_LadW); cx <= game_floorDiv((int)x + 8, world_LadW); cx++) {
            WorldLadder l;
            if (world_World_Ladder(g->World, cx, cy, &l) && fabs(x - l.X) < game_ladderReach &&
                (fabs(y - l.Foot) < game_ladderReach || fabs(y - l.Top) < game_ladderReach)) {
                out[0] = l;
                return true;
            }
        }
    }
    return false;
}

// tryLadder steps onto a ladder when the walker heads up it from the foot or down it from the top.
bool game_Game_tryLadder(Game *g, double dx, double dy) {
    GamePlayer *p = &g->Player;
    double l = hypot(dx, dy);
    if (l < 0.01 || fabs(dy) / l < 0.5) {
        return false;
    }
    WorldLadder ld;
    if (!ladderAt(g, p->X, p->Y, &ld)) {
        return false;
    }
    if (dy < 0 && fabs(p->Y - ld.Foot) < game_ladderReach) {
        g->climbK = 0;
    } else if (dy > 0 && fabs(p->Y - ld.Top) < game_ladderReach) {
        g->climbK = 1;
    } else {
        return false;
    }
    g->ladder = ld;
    p->Climbing = true;
    p->Wading = false;
    p->View = game_Back;
    p->HX = 0;
    p->HY = copysign(1, dy);
    g->climbDir = copysign(1, -dy);
    return true;
}

// climb moves the walker along the ladder; let go and they wait on the rung, and they step off at either end.
void game_Game_climb(Game *g, double dy) {
    GamePlayer *p = &g->Player;
    WorldLadder ld = g->ladder;
    p->Moving = fabs(dy) > 0.3;
    if (!p->Moving) {
        return;
    }
    double v = game_baseSpeed * climbPace;
    g->climbK -= copysign(v / (double)ld.H, dy);
    double before = p->dist;
    p->dist += v;
    if (floor(p->dist / 8) != floor(before / 8)) {
        vec_push(&g->Steps, sound_Path); // a boot on a rung
    }
    if (g->climbK >= 1) {
        p->Y = ld.Top - game_ladderReach - 1;
        p->Climbing = false;
        g->ladderCool = game_ladderAgain;
    } else if (g->climbK <= 0) {
        p->Y = ld.Foot + game_ladderReach + 1;
        p->Climbing = false;
        g->ladderCool = game_ladderAgain;
    } else {
        p->Y = (ld.Top - ld.Foot) * g->climbK + ld.Foot;
    }
    p->X = ld.X;
}

// wanderToLadder steers the idle walker to a nearby ladder that goes the way it is journeying.
bool game_Game_wanderToLadder(Game *g, double *dx, double *dy) {
    if (g->ladderCool > 0) {
        return false;
    }
    const GamePlayer *p = &g->Player;
    double j = sin(g->Wander.Journey);
    for (int cy = game_floorDiv((int)p->Y - 160, world_LadH); cy <= game_floorDiv((int)p->Y + 160, world_LadH); cy++) {
        for (int cx = game_floorDiv((int)p->X - 160, world_LadW); cx <= game_floorDiv((int)p->X + 160, world_LadW);
             cx++) {
            WorldLadder ld;
            if (!world_World_Ladder(g->World, cx, cy, &ld)) {
                continue;
            }
            double x = ld.X, y = ld.Foot;
            if (j < -0.3 && p->Y > ld.Foot) { // heading up-screen from below
            } else if (j > 0.3 && p->Y < ld.Top) {
                y = ld.Top;
            } else {
                continue;
            }
            double d = hypot(x - p->X, y - p->Y);
            if (d < 160) {
                if (d < game_ladderReach - 1) {
                    dx[0] = 0; // at the end: start up (or down) the rungs
                    dy[0] = -j;
                    return true;
                }
                dx[0] = x - p->X;
                dy[0] = y - p->Y;
                return true;
            }
        }
    }
    return false;
}
