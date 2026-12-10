#include "game_internal.h"

#include <stdlib.h>

#define dogForget 500   // farther than this from the walker and a homeward dog is simply home
#define dogLost 480     // farther than this and the dog has lost you: it comes running in from out of sight
#define dogBack 22.0    // how far back along the walker's trail the dog keeps
#define dogOffscr 400.0 // where a lost dog reappears: past the edge of even the wide view, inside dogLost
#define swimIn 1.4      // deeper than this a dog starts to swim…
#define swimOut 0.8     // …and shallower than this it stands again, so a ford's edge can't toggle it
#define dogSwim 1.1     // top swimming speed: a little quicker than rowing, so it keeps up with the boat
#define dogHold 12      // ticks a dog keeps a view before it may turn again

// dryNear is the dry spot nearest (x,y) within r, or (x,y) itself if there is none.
static bool dryNear(Game *g, double x, double y, double r, double *ox, double *oy) {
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
    d->rng = rand_pcg(t.Var, (uint64_t)(int64_t)g->Tick);
    g->dog = d;
}

// follow aims at one path only (catch-up point or dogBack px back), so the target never jumps sideways.
static void follow(GameDog *d, const GamePlayer *p, double *tx, double *ty) {
    double back = 0.0;
    int i = d->trail.len - 1;
    double px = p->X, py = p->Y;
    for (; i >= 0; i--) {
        double qx = d->trail.data[i].x, qy = d->trail.data[i].y;
        double l = hypot(px - qx, py - qy);
        if (l > 0 && back + l >= dogBack) {
            // slide along this step, so the target glides with the walker instead of hopping crumb to crumb
            double k = (dogBack - back) / l;
            px = (qx - px) * k + px;
            py = (qy - py) * k + py;
            break;
        }
        back += l;
        px = qx;
        py = qy;
    }
    if (i < 0) {
        // trail too short to have a point that far back: heel behind the walker's real heading
        tx[0] = (-p->HX) * dogBack + p->X;
        ty[0] = (-p->HY) * dogBack + p->Y;
        return;
    }
    while (d->next < i && hypot(d->trail.data[d->next].x - d->X, d->trail.data[d->next].y - d->Y) < 5) {
        d->next++;
    }
    if (d->next < i) {
        tx[0] = d->trail.data[d->next].x;
        ty[0] = d->trail.data[d->next].y;
        return;
    }
    d->next = i;
    tx[0] = px;
    ty[0] = py;
}

// lost puts the dog behind the walker, out of view, so it runs in rather than popping up beside you.
static void lost(Game *g, GameDog *d) {
    const GamePlayer *p = &g->Player;
    double hx = p->HX, hy = p->HY;
    if (hx == 0 && hy == 0) {
        hx = p->Facing;
    }
    d->X = -hx * dogOffscr + p->X;
    d->Y = -hy * dogOffscr + p->Y;
    vec_clear(&d->trail);
    d->next = 0;
}

// turn faces the dog along (x,y) with the walker's 8-way steadying, and holds each view a moment.
static void turn(GameDog *d, double x, double y) {
    if (d->hold < dogHold) {
        return;
    }
    int s = game_Sector(x, y, d->sector);
    if (s != d->sector) {
        d->sector = s;
        d->hold = 0;
    }
    if (game_sectorViews[s].side == 1) {
        d->left = false;
    } else if (game_sectorViews[s].side == -1) {
        d->left = true;
    }
}

static void dropDog(Game *g) {
    game_Dog_free(g->dog);
    g->dog = NULL;
}

void game_Game_updateDog(Game *g) {
    GameDog *d = g->dog;
    if (d == NULL) {
        // the idle walker befriends about half the dogs it passes
        if (g->Wandering && g->Tick % 30 == 0 && !g->Player.Rowing) {
            WorldThing t;
            if (game_Game_nearest(g, 60, isDog, &t) && (t.Var >> 20) % 2 == 0) {
                game_Game_adopt(g, t);
            }
        }
        return;
    }
    const GamePlayer *p = &g->Player;
    d->t++;
    d->hold++;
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
    double toP = hypot(p->X - d->X, p->Y - d->Y);
    if (!d->homeward && d->t > game_dogStay && !p->Sitting && !p->Rowing) {
        d->homeward = true;
        d->bye = game_dogBye;
        game_Game_say(g, "the dog heads home");
    }
    if (d->bye > 0) {
        d->bye--;
        d->moving = false;
        turn(d, p->X - d->X, p->Y - d->Y); // a last look back
        return;
    }
    double speed = 0.0;
    bool following = false;
    d->sniffing = false;
    if (d->homeward) {
        if (toP > dogForget) {
            dropDog(g); // out of sight it is already home, curled up where it started
            return;
        }
        d->tx = (double)d->home.WX;
        d->ty = (double)d->home.WY;
        speed = 1.0;
        if (hypot(d->tx - d->X, d->ty - d->Y) < 2) {
            dropDog(g);
            return;
        }
    } else if (toP > dogLost) {
        lost(g, d);
        return;
    } else if (p->Sitting) {
        // lie down beside the walker, on whichever side is dry
        if (d->t % 30 == 0) {
            dryNear(g, (-p->Facing) * 13 + p->X, p->Y + 3, 40, &d->tx, &d->ty);
        }
        speed = 0.8;
    } else if (p->Rowing && g->still > 180) {
        // the boat has stopped out on the water: rather than tread water, paddle ashore and wait there
        if (!d->hasShore) {
            double x, y;
            if (dryNear(g, d->X, d->Y, 240, &x, &y)) {
                d->hasShore = true;
                d->shore = (gameXY){x, y};
            }
        }
        if (d->hasShore) {
            d->tx = d->shore.x;
            d->ty = d->shore.y;
            speed = 0.8;
        }
    } else if (p->Moving || d->trail.len > 0) {
        d->hasShore = false;
        // follow the walker's own footsteps, so it goes the same way round water and up the same bank
        follow(d, p, &d->tx, &d->ty);
        following = p->Moving;
        speed = fmin(2.6, hypot(d->tx - d->X, d->ty - d->Y) * 0.12 + 0.3);
        d->wait = 60;
    } else if (d->wait > 0) {
        d->wait--;
    } else {
        // the walker has stopped: potter about nearby, nose down at each spot
        if (hypot(d->tx - d->X, d->ty - d->Y) < 2) {
            for (int k = 0; k < 4; k++) { // sniff about on dry ground, not out in the shallows
                double a = rand_float64(&d->rng) * 2 * M_PI;
                double r1 = rand_float64(&d->rng);
                double ax = r1 * 20 + 14;
                double r2 = rand_float64(&d->rng);
                double ay = r2 * 14 + 10;
                d->tx = cos(a) * ax + p->X;
                d->ty = sin(a) * ay + p->Y;
                if (world_World_Depth(g->World, d->tx, d->ty) < 0) {
                    break;
                }
            }
            d->wait = 90 + rand_intn(&d->rng, 180);
            d->sniffing = true;
        }
        speed = 0.5;
    }
    if (d->wait > 0 && !p->Moving && !d->homeward && !p->Sitting && d->trail.len == 0) {
        d->sniffing = toP > 20; // beside the walker it wags instead
    }
    if (d->shake > 0) {
        d->shake--;
        if (toP < 60) {
            speed = 0; // stops to shake off, unless it would fall behind
        }
    }
    double mx = d->tx - d->X, my = d->ty - d->Y;
    double ml = hypot(mx, my);
    d->moving = following; // trotting at heel even on a tick it has nothing to close, so the gait never stutters
    if (speed == 0 || ml < 0.05) {
        if (g->still > 30 && !d->homeward && toP > 4) {
            turn(d, p->X - d->X, p->Y - d->Y); // at rest it keeps an eye on you
        }
        return;
    }
    if (d->Swimming) {
        speed = fmin(speed, dogSwim);
    } else {
        double here = world_World_Surface(g->World, d->X, d->Y);
        // scrambles up banks, like the walker
        speed *= game_Pace((world_World_Surface(g->World, mx / ml * 4 + d->X, my / ml * 4 + d->Y) - here) / 4);
    }
    double v = fmin(speed, ml);
    double nx = mx / ml * v + d->X, ny = my / ml * v + d->Y;
    double dep = world_World_Depth(g->World, nx, ny);
    if (!d->Swimming && dep > swimIn) {
        d->Swimming = true;
        d->swum = 0;
    } else if (d->Swimming && dep < swimOut) {
        d->Swimming = false;
        if (d->swum > 60) {
            d->shake = 40; // only a real swim earns a shake
        }
    }
    d->swum++;
    if (!d->Swimming && floor((d->dist + v) / 5) != floor(d->dist / 5)) {
        game_Game_stamp(g, nx, ny + (double)((int)(d->dist / 5) % 2), 1); // paw prints, a little line beside your boots
    }
    d->dist += v;
    d->X = nx;
    d->Y = ny;
    d->moving = true;
    if (ml > 1) {
        turn(d, mx, my); // a dog nudging the last pixel onto its spot keeps the way it faces
    }
}

// Frame picks the dog's sprite frame and whether it is mirrored to face left.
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
        static const char *const cycle[5][4] = {
            {"frontA", "front", "frontB", "front"}, {"backA", "back", "backB", "back"},
            {"walkA", "idle", "walkB", "idle"},     {"front3A", "front3", "front3B", "front3"},
            {"back3A", "back3", "back3B", "back3"},
        };
        return cycle[game_sectorViews[d->sector].v][step];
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
