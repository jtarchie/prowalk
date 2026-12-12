#include "game_internal.h"

// Pace maps grade (height gained per px walked) to a speed multiplier: climbs slow, descents help a little.
double game_Pace(double grade) {
    if (grade < 0) {
        return 0.25 * fmin(1, -grade / 0.6) + 1;
    }
    return -0.65 * fmin(1, grade / 0.9) + 1;
}

static double groundPace(ArtSample s) {
    switch (s.Kind) {
    case art_KSnow:
        if (s.H - s.Base > 60) {
            return 0.7; // deep snow up high
        }
        return 0.8;
    case art_KSand:
        return 0.85;
    case art_KMeadow:
        return 0.92;
    }
    return 1;
}

// sectorSide is which way each of the 8 sectors (0 = down-screen, then round by the right) leans: 1 right, -1 left.
const int game_sectorSide[8] = {0, 1, 1, 1, 0, -1, -1, -1};

#define sectorHold                                                                                                     \
    (10.0 / 45) // how far past a sector's edge a heading must swing before the view changes, as a fraction of 45°

// well under half a turn, so an eased heading settles on its own turn promptly and never one short
#define turnHold 0.3
#define turnEase 0.1 // per tick: a quarter turn sweeps through in about a third of a second, and path wiggles settle

// nearest is the heading's step out of n round the compass; prev holds until the heading is hold past its edge.
static int nearest(double ux, double uy, int prev, int n, double hold) {
    double a = atan2(ux, uy); // 0 = down-screen, π/2 = right
    if (a < 0) {
        a += 2 * M_PI;
    }
    double f = a / (2 * M_PI / (double)n);
    int s = (int)round(f) % n;
    if (s != prev && prev >= 0 && fabs(remainder(f - (double)prev, (double)n)) < 0.5 + hold) {
        return prev;
    }
    return s;
}

// Sector holds prev until clearly past the edge, because wander and detours steer at every angle.
int game_Sector(double ux, double uy, int prev) { return nearest(ux, uy, prev, 8, sectorHold); }

// Turn is Sector at the walker sprite's finer step.
int game_Turn(double ux, double uy, int prev) { return nearest(ux, uy, prev, art_Turns, turnHold); }

// face heads the walker toward (ux,uy); the 8-way sector steadies Facing, and easeTurn brings the sprite round.
void game_Player_face(GamePlayer *p, double ux, double uy) {
    p->HX = ux;
    p->HY = uy;
    p->sector = game_Sector(ux, uy, p->sector);
    int side = game_sectorSide[p->sector];
    if (side != 0) {
        p->Facing = side;
    } else if (fabs(ux) > 0.05) {
        p->Facing = copysign(1, ux);
    }
}

// easeTurn swings the sprite toward the heading over a few ticks: key turns sweep, a jittery heading settles.
int game_easeTurn(double *ex, double *ey, double hx, double hy, int turn) {
    *ex += (hx - *ex) * turnEase;
    *ey += (hy - *ey) * turnEase;
    return game_Turn(*ex, *ey, turn);
}

void game_Player_easeTurn(GamePlayer *p) { p->turn = game_easeTurn(&p->tx, &p->ty, p->HX, p->HY, p->turn); }

// Turn is the turn to draw: seated or stepping across to a seat the walker is side-on, by Facing.
// Posed is whether the walker faces the screen's left or right (seated, or sliding onto a seat) rather than a heading.
bool game_Player_Posed(const GamePlayer *p) { return p->Sitting || (!p->Rowing && hypot(p->SlideX, p->SlideY) > 2); }

int game_Player_Turn(const GamePlayer *p) {
    if (game_Player_Posed(p)) {
        return p->Facing < 0 ? art_Turns * 3 / 4 : art_Turns / 4;
    }
    return p->turn;
}

#define trunkR 2.5 // a trunk's foot: inside game_arrive, so a tap on a tree still ends beside it

// roundTrunk bends a step into a tree round the trunk at the same pace; one it cannot bend goes through, as all did.
// ponytail: scattered trees only. A landmark's own trees (giant oak, maples, orchard) need world_Landmark_Things.
static void roundTrunk(World *w, const GamePlayer *p, double deep, double *nx, double *ny) {
    double v = hypot(nx[0] - p->X, ny[0] - p->Y);
    int cx0 = game_floorDiv((int)floor(nx[0] - trunkR), world_CellW),
        cx1 = game_floorDiv((int)floor(nx[0] + trunkR), world_CellW);
    int cy0 = game_floorDiv((int)floor(ny[0] - trunkR), world_CellH),
        cy1 = game_floorDiv((int)floor(ny[0] + trunkR), world_CellH);
    double tx = 0, ty = 0, sx = 0, sy = 0;
    int hits = 0;
    uint64_t var = 0;
    for (int cy = cy0; cy <= cy1; cy++) {
        for (int cx = cx0; cx <= cx1; cx++) {
            WorldThing t = world_World_Cell(w, cx, cy);
            if ((t.Kind != world_Broadleaf && t.Kind != world_Conifer) ||
                hypot(nx[0] - (double)t.WX, ny[0] - (double)t.WY) >= trunkR) {
                continue;
            }
            hits++;
            tx = (double)t.WX;
            ty = (double)t.WY;
            var = t.Var;
        }
    }
    double ox = p->X - tx, oy = p->Y - ty, d0 = hypot(ox, oy);
    if (hits != 1 || d0 < trunkR - 0.25 || v <= 0) {
        return; // no trunk, two at once, or already inside one (a walk that starts there walks out)
    }
    double cross = ox * (ny[0] - p->Y) - oy * (nx[0] - p->X);
    double side = fabs(cross) < 0.05 * d0 * v ? (var & 1 ? 1.0 : -1.0) : copysign(1, cross); // head-on: the tree picks
    double a = atan2(oy, ox) + side * v / trunkR;
    sx = cos(a) * trunkR + tx;
    sy = sin(a) * trunkR + ty;
    if (world_World_Depth(w, sx, sy) >= deep) {
        return;
    }
    for (int cy = game_floorDiv((int)floor(sy - trunkR), world_CellH);
         cy <= game_floorDiv((int)floor(sy + trunkR), world_CellH); cy++) {
        for (int cx = game_floorDiv((int)floor(sx - trunkR), world_CellW);
             cx <= game_floorDiv((int)floor(sx + trunkR), world_CellW); cx++) {
            WorldThing t = world_World_Cell(w, cx, cy);
            if ((t.Kind == world_Broadleaf || t.Kind == world_Conifer) && ((double)t.WX != tx || (double)t.WY != ty) &&
                hypot(sx - (double)t.WX, sy - (double)t.WY) < trunkR) {
                return;
            }
        }
    }
    nx[0] = sx;
    ny[0] = sy;
}

// Step moves the walker one tick; dx, dy is the wanted direction (any length).
void game_Player_Step(GamePlayer *p, World *w, double dx, double dy, bool run) {
    double l = hypot(dx, dy);
    p->Wading = world_World_Depth(w, p->X, p->Y) > 0;
    ArtSample s = world_World_AtF(w, p->X, p->Y, NULL);
    bool ice = s.Kind == art_KIce;
    double ease = 0.08;
    if (ice) {
        ease = 0.015; // ice: slow to get going, slower to stop
    }
    bool gliding = false;
    if (l < 0.01) {
        p->Moving = false;
        if (!ice || p->pace < 0.08 || (p->ux == 0 && p->uy == 0)) {
            p->pace = (0 - p->pace) * 0.2 + p->pace;
            return;
        }
        dx = p->ux; // glide on in the last direction
        dy = p->uy;
        l = 1;
        gliding = true;
        p->pace = (0 - p->pace) * ease + p->pace;
    }
    double ux = dx / l, uy = dy / l;
    game_Player_face(p, ux, uy); // face the intended way even when the shore blocks the step
    double here = world_World_Surface(w, p->X, p->Y);
    p->Climb = (world_World_Surface(w, ux * 4 + p->X, uy * 4 + p->Y) - here) / 4;
    double target = game_Pace(p->Climb);
    if (p->Wading) {
        target *= 0.5;
    } else if (world_World_PathDist(w, p->X, p->Y) < world_World_PathWidth(w, p->X, p->Y) + 1) {
        target *= 1.1; // trails are a little quicker underfoot
    } else {
        target *= groundPace(s);
    }
    if (run) {
        target *= 2;
    } else {
        target *= 1 + p->hurry;
    }
    // ease toward the target so pace changes feel like breathing, not gear shifts
    if (!gliding) {
        p->pace = (target - p->pace) * ease + p->pace;
    }
    p->ux = ux;
    p->uy = uy;
    double v = game_baseSpeed * p->pace;
    double nx = ux * v + p->X, ny = uy * v + p->Y;
    // a step that leaves the water shallower is always allowed, so a shelf right at the wading limit can't trap the
    // walker
    double deep = fmax(game_stepDeep, world_World_Depth(w, p->X, p->Y)); // stop short of the wading limit
    if (world_World_Depth(w, nx, ny) < deep) {
    } else if (world_World_Depth(w, nx, p->Y) < deep) { // slide along the shore instead of stopping dead
        ny = p->Y;
    } else if (world_World_Depth(w, p->X, ny) < deep) {
        nx = p->X;
    } else if (p->Wading) {
        // blocked in water: feet find the shallows, so no shelf can hold the walker
        double best = world_World_Depth(w, p->X, p->Y);
        nx = p->X;
        ny = p->Y;
        for (int ai = 0; (double)ai * (M_PI / 8) < 2 * M_PI; ai++) {
            double a = (double)ai * (M_PI / 8);
            double x = cos(a) * v + p->X, y = sin(a) * v + p->Y;
            double d = world_World_Depth(w, x, y);
            if (d < best) {
                best = d;
                nx = x;
                ny = y;
            }
        }
    } else {
        p->Moving = false;
        return;
    }
    roundTrunk(w, p, deep, &nx, &ny);
    if (!gliding) { // gliding: feet still, no steps
        p->dist += hypot(nx - p->X, ny - p->Y);
    }
    p->X = nx;
    p->Y = ny;
    p->Moving = !gliding;
}

// settle moves the walker to (x,y) at once but draws them stepping across from where they were.
void game_Player_settle(GamePlayer *p, double x, double y) {
    p->SlideX = p->SlideX + p->X - x;
    p->SlideY = p->SlideY + p->Y - y;
    if (fabs(p->SlideX) > 0.5) {
        p->Facing = copysign(1, -p->SlideX);
    }
    p->X = x;
    p->Y = y;
}

// easeSlide closes the gap between where the walker is drawn and where they are, about a stride per few ticks.
void game_Player_easeSlide(GamePlayer *p) {
    double l = hypot(p->SlideX, p->SlideY);
    if (l > 1.2) {
        p->SlideX = p->SlideX * (l - 1.2) / l;
        p->SlideY = p->SlideY * (l - 1.2) / l;
    } else {
        p->SlideX = 0;
        p->SlideY = 0;
    }
}

// Pose picks the walker's pose from what they are doing and the walk cycle.
int game_Player_Pose(const GamePlayer *p) {
    static const int cycle[4] = {art_WalkerStepA, art_WalkerStand, art_WalkerStepB, art_WalkerStand};
    double l = hypot(p->SlideX, p->SlideY);
    if (l > 2) {
        return cycle[(int)(l / 4) % 4]; // stepping over to the seat or into the boat
    }
    if (p->Sitting || p->Rowing) {
        return art_WalkerSit;
    }
    if (!p->Moving) {
        return art_WalkerStand;
    }
    double stride = 9.0;
    if (p->Climb > 0.2) {
        stride = 7; // shorter steps uphill
    }
    return cycle[(int)(p->dist / stride) % 4];
}
