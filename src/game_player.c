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
#define turnEase 0.15 // of the angle left, per tick: path wiggles settle and a quarter turn takes a third of a second
#define turnRate 0.25 // radians per tick at most: an about-turn sweeps round in a fifth of a second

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
    if (hx == 0 && hy == 0) {
        return game_Turn(*ex, *ey, turn);
    }
    double b = atan2(hx, hy), a = *ex == 0 && *ey == 0 ? b : atan2(*ex, *ey);
    double d = remainder(b - a, 2 * M_PI);
    if (fabs(d) > M_PI - 0.05) { // an about-turn swings round through the side facing the camera
        d = (cos(a + M_PI / 2) >= cos(a - M_PI / 2) ? 1 : -1) * fabs(d);
    }
    a += fmax(
        -turnRate,
        fmin(turnRate,
             d * (fabs(d) < 0.5 ? 0.1
                                : turnEase))); // small corrections ease slower, so a wobbling heading never flickers
                                               // the sprite // eased by angle: never through a vanishing in-between
    *ex = sin(a);
    *ey = cos(a);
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

#define trunkFeet 3.0 // beside a trunk the walker's feet, not its whole body, are what must not overlap the bark
#define trunkDeep 3.0 // nearer or farther, the walker sorts in front of the tree or behind it, so only its feet count

// keepOut says how far inside a trunk's keep-out (x,y) lies, under 1 being inside: an ellipse as wide across the screen
// as the trunk plus the walker's feet, and shallow in depth.
static double keepOut(const WorldTrunk *t, double c, double s, double x, double y) {
    double dx = x - t->X, dy = y - t->Y;
    double a = (c * dx + s * dy) / (t->R + trunkFeet), b = (-s * dx + c * dy) / trunkDeep;
    return a * a + b * b;
}

// clearOf reports (x,y) outside every listed keep-out but skip, and above water too deep to step into.
static bool clearOf(World *w, const WorldTrunk *ts, int n, int skip, double c, double s, double deep, double x,
                    double y) {
    for (int j = 0; j < n; j++) {
        if (j != skip && keepOut(&ts[j], c, s, x, y) < 1) {
            return false;
        }
    }
    return world_World_Depth(w, x, y) < deep;
}

// roundTrunk bends a step into a tree round its keep-out at the same pace; if another trunk or deep water shuts that
// way, the step goes on through.
static void roundTrunk(World *w, const GamePlayer *p, double deep, double *nx, double *ny) {
    double v = hypot(nx[0] - p->X, ny[0] - p->Y);
    if (v <= 0) {
        return;
    }
    double reach = 8 + trunkFeet + 2; // the widest keep-out (the giant oak's) round the step
    WorldTrunk ts[world_TrunkMax];
    int n = world_World_Trunks(w, nx[0] - reach, ny[0] - reach, nx[0] + reach, ny[0] + reach, ts);
    double c = cos(p->yaw), s = sin(p->yaw), least = HUGE_VAL;
    int hit = -1;
    for (int i = 0; i < n; i++) {
        if (keepOut(&ts[i], c, s, nx[0], ny[0]) >= 1) {
            continue;
        }
        double here = keepOut(&ts[i], c, s, p->X, p->Y);
        if (here < 0.95) {
            return; // already inside one: a walk that starts there walks out
        }
        if (here < least) {
            least = here;
            hit = i;
        }
    }
    if (hit < 0) {
        return;
    }
    const WorldTrunk *t = &ts[hit];
    double rx = t->R + trunkFeet, ry = trunkDeep;
    double ox = p->X - t->X, oy = p->Y - t->Y, a = c * ox + s * oy, b = -s * ox + c * oy;
    double sx0 = nx[0] - p->X, sy0 = ny[0] - p->Y, ua = c * sx0 + s * sy0, ub = -s * sx0 + c * sy0;
    double cross = a * ub - b * ua, th = atan2(b / ry, a / rx);
    double side = fabs(cross) < 0.05 * hypot(a, b) * v ? (t->Var & 1 ? 1.0 : -1.0) : copysign(1, cross); // head-on
    double th2 = th + side * v / fmax(0.5, hypot(rx * sin(th), ry * cos(th))); // an arc of v round the ellipse
    double ea = rx * cos(th2) * 1.001, eb = ry * sin(th2) * 1.001; // a hair outside, so the next step starts clear
    double ex = t->X + c * ea - s * eb, ey = t->Y + s * ea + c * eb;
    // turning back when that way is shut would pace to and fro along a thicket; through it, as every step once went
    if (clearOf(w, ts, n, hit, c, s, deep, ex, ey)) {
        nx[0] = ex;
        ny[0] = ey;
    }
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
    p->Moving =
        !gliding && (nx != p->X || ny != p->Y); // wading with no shallower step, it stands: the wander must see that
    p->X = nx;
    p->Y = ny;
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
