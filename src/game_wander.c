// What of the idle walker stays in C: scripts/wander.lua steers, and asks here which landmarks it has passed.
#include "game_internal.h"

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
