#include "game_internal.h"

#include <stdlib.h>

#define dogHold 12 // ticks a dog keeps a view before it may turn again

// dryNear is the dry spot nearest (x,y) within r, or (x,y) itself if there is none.
bool game_Game_dryNear(Game *g, double x, double y, double r, double *ox, double *oy) {
    ox[0] = x;
    oy[0] = y;
    if (world_World_Depth(g->World, x, y) < 0) {
        return true;
    }
    for (int rri = 4; rri <= r; rri += 4) {
        double rr = (double)rri;
        for (int ai = 0; (double)ai * (3 / rr) < 2 * M_PI; ai++) {
            double a = (double)ai * (3 / rr);
            double px = cos(a) * rr + x, py = sin(a) * rr + y;
            if (world_World_Depth(g->World, px, py) < 0) {
                ox[0] = px;
                oy[0] = py;
                return true;
            }
        }
    }
    return false;
}

static bool isDog(const WorldThing *t) { return t->Kind == world_Dog; }

// homeDog is a dozing dog within reach of the walker, unless one is already with us.
bool game_Game_homeDog(Game *g, WorldThing *t) {
    if (g->dog != NULL) {
        if (t) {
            t[0] = (WorldThing){0};
        }
        return false;
    }
    return game_Game_nearest(g, 28, isDog, t);
}

bool game_Game_invite(Game *g) {
    WorldThing t;
    if (!game_Game_homeDog(g, &t)) {
        return false;
    }
    game_Game_adopt(g, t);
    return true;
}

void game_Dog_free(GameDog *d) {
    if (d) {
        vec_free(&d->trail);
        free(d);
    }
}

void game_Game_adopt(Game *g, WorldThing t) {
    game_Dog_free(g->dog);
    GameDog *d = xcalloc(1, sizeof *d);
    d->home = t;
    d->X = (double)t.WX;
    d->Y = (double)t.WY;
    d->tx = (double)t.WX;
    d->ty = (double)t.WY;
    d->wait = 40;
    d->sector = 2;
    d->HX = d->ex = 1;
    d->turn = art_Turns / 4;
    d->rng = rand_pcg(t.Var, (uint64_t)(int64_t)g->Tick);
    g->dog = d;
}

// turn faces the dog along (x,y) with the walker's 8-way steadying, and holds each view a moment.
void game_Dog_face(GameDog *d, double x, double y) {
    double l = hypot(x, y);
    if (l > 0) {
        d->HX = x / l;
        d->HY = y / l;
    }
    if (d->hold < dogHold) {
        return;
    }
    int s = game_Sector(x, y, d->sector);
    if (s != d->sector) {
        d->sector = s;
        d->hold = 0;
    }
    if (game_sectorSide[s] != 0) {
        d->left = game_sectorSide[s] < 0;
    }
}

void game_Game_dropDog(Game *g) {
    game_Dog_free(g->dog);
    g->dog = NULL;
}

// dogBefore does the dog's part that stays in C, before its script runs; false when there is no dog to step.
bool game_Game_dogBefore(Game *g) {
    GameDog *d = g->dog;
    if (d == NULL) {
        // the idle walker befriends about half the dogs it passes
        if (g->Wandering && g->Tick % 30 == 0 && !g->Player.Rowing) {
            WorldThing t;
            if (game_Game_nearest(g, 60, isDog, &t) && (t.Var >> 20) % 2 == 0) {
                game_Game_adopt(g, t);
            }
        }
        return false;
    }
    const GamePlayer *p = &g->Player;
    d->t++;
    d->hold++;
    d->turn = game_easeTurn(&d->ex, &d->ey, d->HX, d->HY, d->turn);
    int n = d->trail.len;
    if (p->Moving && (n == 0 || hypot(p->X - d->trail.data[n - 1].x, p->Y - d->trail.data[n - 1].y) >= 2)) {
        vec_push(&d->trail, ((gameXY){p->X, p->Y}));
    }
    if (g->still > 30) {
        vec_clear(&d->trail); // a real stop: start a fresh trail when the walker sets off again
        d->next = 0;
    }
    if (d->next > 400) {
        int keep = d->trail.len - d->next; // forget footsteps the dog has passed
        for (int i = 0; i < keep; i++) {
            d->trail.data[i] = d->trail.data[d->next + i];
        }
        d->trail.len = keep;
        d->next = 0;
    }
    return true;
}

// Frame picks the dog's pose, and reports whether it faces left (for its wake).
const char *game_Dog_Frame(const GameDog *d, int tick, const GamePlayer *p, bool *left) {
    left[0] = d->left;
    if (d->Swimming) {
        return (tick / 10 % 2) ? "swimB" : "swim";
    }
    if (d->bye > 0) {
        return (tick / 6 % 2) ? "wag" : "idle";
    }
    if (d->shake > 0) {
        return (tick / 3 % 2) ? "shakeB" : "shakeA";
    }
    if (d->moving) {
        int step = (int)(d->dist / 5) % 4;
        static const char *const cycle[4] = {"walkA", "idle", "walkB", "idle"};
        return cycle[step];
    }
    if (p->Sitting && !d->homeward) {
        return "lie";
    }
    if (d->sniffing) {
        return "sniff";
    }
    if (hypot(p->X - d->X, p->Y - d->Y) < 30) {
        return (tick / 8 % 2) ? "wag" : "idle";
    }
    return "sit";
}
