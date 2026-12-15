#include "game_internal.h"

#include <stdlib.h>

#define boatHome 500   // farther than this from an empty boat and it is back at its dock
#define rowPace 0.8    // rowing speed relative to walking on the flat
#define strokeLen 14.0 // px of water per oar stroke

// mooredBoat finds a dock's boat in reach straight from the world, so it works before any chunk is baked.
static bool mooredBoat(Game *g, WorldThing *out) {
    const GamePlayer *p = &g->Player;
    for (int cy = floor_div((int)p->Y - game_boatReach, world_DockH);
         cy <= floor_div((int)p->Y + game_boatReach, world_DockH); cy++) {
        for (int cx = floor_div((int)p->X - game_boatReach, world_DockW);
             cx <= floor_div((int)p->X + game_boatReach, world_DockW); cx++) {
            WorldThing dk, bt;
            if (world_World_Dock(g->World, cx, cy, &dk, &bt) &&
                hypot((double)bt.WX - p->X, (double)bt.WY - p->Y) < game_boatReach) {
                out[0] = bt;
                return true;
            }
        }
    }
    out[0] = (WorldThing){0};
    return false;
}

// reachableBoat is a boat the walker could step into: one beached where we left it, or one moored at a dock.
bool game_Game_reachableBoat(Game *g, WorldThing *t) {
    const GamePlayer *p = &g->Player;
    WorldThing tmp;
    if (t == NULL) {
        t = &tmp;
    }
    const GameBoat *b = g->boat;
    if (b != NULL) {
        t[0] = b->home;
        return hypot(b->X - p->X, b->Y - p->Y) < game_boatReach;
    }
    return mooredBoat(g, t);
}

bool game_Game_board(Game *g) {
    WorldThing t;
    if (!game_Game_reachableBoat(g, &t)) {
        return false;
    }
    if (g->boat == NULL) {
        g->boat = xcalloc(1, sizeof *g->boat);
        g->boat->home = t;
        g->boat->X = (double)t.WX;
        g->boat->Y = (double)t.WY;
        g->boat->turn = art_Turns / 4;
    }
    GamePlayer *p = &g->Player;
    // the rower takes the boat's heading, so stepping aboard does not swing the hull round
    p->HX = p->tx = sin((double)g->boat->turn * 2 * M_PI / art_Turns);
    p->HY = p->ty = cos((double)g->boat->turn * 2 * M_PI / art_Turns);
    p->turn = g->boat->turn;
    game_Player_settle(p, g->boat->X, g->boat->Y);
    g->boat->boarded = g->boat->strokes;
    game_Game_heard(g, sound_Board, p->X, p->Y);
    p->Rowing = true;
    p->Wading = false;
    p->Moving = false;
    return true;
}

// disembark leaves the boat beached at the shore and puts the walker on the first firm ground ahead.
static void disembark(Game *g, double ux, double uy) {
    GamePlayer *p = &g->Player;
    for (int di = 8; di <= 24; di += 2) {
        double d = (double)di;
        double x = ux * d + p->X, y = uy * d + p->Y;
        if (world_World_Depth(g->World, x, y) < 0.5) {
            game_Player_settle(p, x, y); // drawn stepping across, as boarding is
            break;
        }
    }
    p->Rowing = false;
    game_Game_heard(g, sound_Ashore, p->X, p->Y);
    p->Moving = false;
    g->chose = false;
    p->pace = 0.3;
    p->Wading = world_World_Depth(g->World, p->X, p->Y) > 0;
    g->boatCool = game_boatAgain;
    if (g->boat->strokes - g->boat->boarded >= 1 && game_Game_stranded(g)) {
        g->boatCool = 0; // rowed to an islet: the idle walker may push off again; not if it never left, or it loops
    }
}

// shoreBeside finds the way to land within a short step of the boat, for E to step out there.
bool game_Game_shoreBeside(Game *g, double *ux, double *uy) {
    const GamePlayer *p = &g->Player;
    for (int di = 8; di <= 20; di += 4) {
        for (int ai = 0; ai < 16; ai++) {
            double a = (double)ai * M_PI / 8, d = (double)di;
            if (world_World_Depth(g->World, cos(a) * d + p->X, sin(a) * d + p->Y) < 0.5) {
                ux[0] = cos(a);
                uy[0] = sin(a);
                return true;
            }
        }
    }
    return false;
}

// row moves the boat one tick; running aground on a shore steps the walker out onto it.
void game_Game_row(Game *g, double dx, double dy) {
    GamePlayer *p = &g->Player;
    GameBoat *b = g->boat;
    double l = hypot(dx, dy);
    if (l < 0.01) {
        p->Moving = false;
        p->pace = (0 - p->pace) * 0.05 + p->pace; // the boat glides to a stop
        if (p->pace < 0.05) {
            return;
        }
        dx = cos(g->rowDir);
        dy = sin(g->rowDir);
        l = 1;
    } else {
        g->rowDir = atan2(dy, dx);
        p->pace = (rowPace - p->pace) * 0.04 + p->pace;
        p->Moving = true;
    }
    double ux = dx / l, uy = dy / l;
    game_Player_face(p, ux, uy);
    double v = game_baseSpeed * p->pace;
    double nx = ux * v + p->X, ny = uy * v + p->Y;
    if (world_World_Depth(g->World, ux * 8 + nx, uy * 8 + ny) < game_shoreDepth) {
        if (p->Moving) {
            disembark(g, ux, uy);
        }
        return;
    }
    double before = b->strokes;
    b->strokes += v / strokeLen;
    if (floor(b->strokes) != floor(before)) {
        vec_push(&g->Steps, sound_Oar);
    }
    p->X = nx;
    p->Y = ny;
    b->X = nx;
    b->Y = ny;
}

// updateBoat sends an empty boat home once it is out of sight, and lets the idle walker take a boat across open water
// now and then.
bool game_Game_updateBoat(Game *g, GameInput in) {
    GamePlayer *p = &g->Player;
    if (g->boatCool > 0) {
        g->boatCool--;
    }
    if (g->boat != NULL && !p->Rowing && hypot(g->boat->X - p->X, g->boat->Y - p->Y) > boatHome) {
        free(g->boat);
        g->boat = NULL;
    }
    double sux, suy;
    if (in.Sit && p->Rowing && game_Game_shoreBeside(g, &sux, &suy)) {
        disembark(g, sux, suy); // E by a shore steps out, without running the boat aground
        return true;
    }
    if (in.Sit && !p->Rowing && !p->Sitting && game_Game_board(g)) {
        g->Wandering = false;
        g->chose = true; // like a seat they chose: the idle walker won't row it off
        return true;
    }
    if (g->Wandering && !p->Rowing && g->boatCool == 0 && !(p->Sitting && g->chose)) { // a chosen rest is theirs
        WorldThing t;
        if (game_Game_reachableBoat(g, &t)) {
            double fx = p->X, fy = p->Y;
            if (game_Game_board(g)) {
                double sx, sy, ux, uy;
                game_dockShore(t, &sx, &sy, &ux, &uy);
                const GameBoat *b = g->boat;
                if (!game_same(t, b->home) || hypot(b->X - (double)t.WX, b->Y - (double)t.WY) > 2) {
                    ux = b->X - fx; // a beached boat: push off away from the shore we stood on
                    uy = b->Y - fy;
                }
                g->rowDir = atan2(uy, ux); // straight out, then ease onto the journey
                return true;
            }
        }
    }
    return false;
}

// dockShore is where a dock meets the land, and the way it points out over the water.
void game_dockShore(WorldThing t, double *x, double *y, double *ux, double *uy) {
    static const double d[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    x[0] = (double)t.WX;
    y[0] = (double)t.WY;
    if (t.Var % 4 == 1) {
        y[0] -= art_DockLen;
    }
    ux[0] = d[t.Var % 4][0];
    uy[0] = d[t.Var % 4][1];
}

// wanderToDock steers the idle walker to a nearby dock that points the way it is journeying, so now and then it takes
// the boat.
bool game_Game_wanderToDock(Game *g, double *dx, double *dy) {
    if (g->boatCool > 0 || g->dockCool > 0 || g->boat != NULL) {
        return false;
    }
    double j = g->Wander.Journey;
    const GamePlayer *p = &g->Player;
    WorldThing t = {0};
    bool found = false;
    double best = 200.0;
    for (int cy = floor_div((int)(p->Y - 200), world_DockH); cy <= floor_div((int)(p->Y + 200), world_DockH); cy++) {
        for (int cx = floor_div((int)(p->X - 200), world_DockW); cx <= floor_div((int)(p->X + 200), world_DockW);
             cx++) {
            WorldThing dk, bt;
            if (!world_World_Dock(g->World, cx, cy, &dk, &bt)) {
                continue;
            }
            double x, y, ux, uy;
            game_dockShore(dk, &x, &y, &ux, &uy);
            double d = hypot(x - p->X, y - p->Y);
            if (d < best && (uy * sin(j) + ux * cos(j)) > 0.3) {
                t = dk;
                found = true;
                best = d;
            }
        }
    }
    if (!found) {
        return false;
    }
    double x, y, ux, uy;
    game_dockShore(t, &x, &y, &ux, &uy);
    dx[0] = x - g->Player.X;
    dy[0] = y - g->Player.Y;
    return true;
}
