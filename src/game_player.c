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
        if (s.H > 60) {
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

const char *game_View_String(GameView v) {
    static const char *const names[] = {"front", "back", "side", "front3", "back3"};
    return names[v];
}

// sectorViews maps the 8 sectors (0 = down-screen, then down-right, right… round to down-left) to a view and a side.
const gameSectorView game_sectorViews[8] = {
    {game_Front, 0}, {game_FrontSide, 1}, {game_Side, 1},  {game_BackSide, 1},
    {game_Back, 0},  {game_BackSide, -1}, {game_Side, -1}, {game_FrontSide, -1},
};

#define sectorHold                                                                                                     \
    (10.0 / 45) // how far past a sector's edge a heading must swing before the view changes, as a fraction of 45°

// Sector holds prev until clearly past the edge, because wander and detours steer at every angle.
int game_Sector(double ux, double uy, int prev) {
    double a = atan2(ux, uy); // 0 = down-screen, π/2 = right
    if (a < 0) {
        a += 2 * M_PI;
    }
    double f = a / (M_PI / 4);
    int s = (int)round(f) % 8;
    if (s != prev && prev >= 0 && fabs(remainder(f - (double)prev, 8)) < 0.5 + sectorHold) {
        return prev;
    }
    return s;
}

// face turns the walker toward (ux,uy): one of 8 views, steadied so diagonals never flicker.
void game_Player_face(GamePlayer *p, double ux, double uy) {
    p->HX = ux;
    p->HY = uy;
    p->sector = game_Sector(ux, uy, p->sector);
    gameSectorView sv = game_sectorViews[p->sector];
    p->View = sv.v;
    if (sv.side != 0) {
        p->Facing = sv.side;
    } else if (fabs(ux) > 0.05) {
        p->Facing = copysign(1, ux);
    }
}

// Flip reports whether the walker's sprite is mirrored to face left.
bool game_Player_Flip(const GamePlayer *p) {
    if (hypot(p->SlideX, p->SlideY) > 2) {
        return p->Facing < 0;
    }
    return p->View != game_Front && p->View != game_Back && p->Facing < 0;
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

// Frame picks the walker sprite frame from the view and walk cycle.
const char *game_Player_Frame(const GamePlayer *p) {
    double l = hypot(p->SlideX, p->SlideY);
    if (l > 2) {
        static const char *const step[] = {"walkA", "side", "walkB", "side"};
        return step[(int)(l / 4) % 4]; // stepping over to the seat or into the boat
    }
    if (p->Sitting || p->Rowing) {
        return "sit";
    }
    if (p->Climbing) {
        static const char *const climb[] = {"climb", "climbA"};
        return climb[(int)(p->dist / 6) % 2];
    }
    static const char *const still[] = {"front", "back", "side", "front3", "back3"};
    if (!p->Moving) {
        return still[p->View];
    }
    double stride = 9.0;
    if (p->Climb > 0.2) {
        stride = 7; // shorter steps uphill
    }
    int step = (int)(p->dist / stride) % 4;
    static const char *const cycle[5][4] = {
        {"frontA", "front", "frontB", "front"}, {"backA", "back", "backB", "back"},
        {"walkA", "side", "walkB", "side"},     {"front3A", "front3", "front3B", "front3"},
        {"back3A", "back3", "back3B", "back3"},
    };
    return cycle[p->View][step];
}
