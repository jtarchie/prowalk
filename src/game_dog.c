#include "game_internal.h"

#include <stdlib.h>

#define dogHold 12              // ticks a dog keeps a view before it may turn again
#define greetSee 90.0           // a dog that knows you comes out when you pass this close to its home
#define greetWait (10 * 60)     // and waits this long for you to say yes
#define greetRest (2 * 60 * 60) // after any dog goes home, this long before one comes out again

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

// greeting is a dog that knows us, close enough that E takes it along.
bool game_Game_greeting(const Game *g) {
    const GameDog *d = g->dog;
    return d != NULL && d->greet && !d->homeward && hypot(d->X - g->Player.X, d->Y - g->Player.Y) < 40;
}

bool game_Game_invite(Game *g) {
    if (game_Game_greeting(g)) {
        g->dog->greet = false;
        g->dog->t = 0; // a full walk from here
        game_Game_heard(g, sound_Huff, g->dog->X, g->dog->Y);
        return true;
    }
    WorldThing t;
    if (!game_Game_homeDog(g, &t)) {
        return false;
    }
    game_Game_adopt(g, t);
    game_Game_heard(g, sound_Huff, g->dog->X, g->dog->Y);
    return true;
}

void game_Dog_free(GameDog *d) {
    if (d) {
        vec_free(&d->trail);
        free(d);
    }
}

// remember puts a dog's home first among the ones that know us, dropping the oldest when full.
static void remember(Game *g, WorldThing t) {
    int i = 0;
    while (i < g->nknown && !game_same(g->known[i], t)) {
        i++;
    }
    if (i == g->nknown && g->nknown < game_knownDogs) {
        g->nknown++;
    }
    for (i = imin(i, game_knownDogs - 1); i > 0; i--) {
        g->known[i] = g->known[i - 1];
    }
    g->known[0] = t;
}

static bool knows(const Game *g, WorldThing t) {
    for (int i = 0; i < g->nknown; i++) {
        if (game_same(g->known[i], t)) {
            return true;
        }
    }
    return false;
}

void game_Game_adopt(Game *g, WorldThing t) {
    remember(g, t);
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
    g->greetCool = greetRest;
}

// dogBefore keeps the walker's trail for the dog and eases its turn; false when there is no dog to step.
bool game_Game_dogBefore(Game *g) {
    GameDog *d = g->dog;
    if (d == NULL) {
        // the idle walker befriends about half the dogs it passes
        g->greetCool -= g->greetCool > 0;
        if (g->Wandering && g->Tick % 30 == 0 && !g->Player.Rowing) {
            WorldThing t;
            if (game_Game_nearest(g, 60, isDog, &t) && (t.Var >> 20) % 2 == 0) {
                game_Game_adopt(g, t);
            }
        } else if (!g->Wandering && g->greetCool == 0 && g->Tick % 30 == 0 && !g->Player.Rowing) {
            WorldThing t;
            if (game_Game_nearest(g, greetSee, isDog, &t) && knows(g, t)) {
                game_Game_adopt(g, t);
                g->dog->greet = true;
                game_Game_heard(g, sound_Bark, g->dog->X, g->dog->Y); // it has seen us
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

// ---------- how the dog behaves ----------

#define forget 500      // farther than this from the walker and a homeward dog is simply home
#define lostAt 480      // farther than this and the dog has lost you: it comes running in from out of sight
#define back 22.0       // how far back along the walker's trail the dog keeps
#define offscreen 400.0 // where a lost dog reappears: past the edge of even the wide view, inside lostAt
#define swimIn 1.4      // deeper than this a dog starts to swim
#define swimOut 0.8     // and shallower than this it stands again, so a ford's edge can't toggle it
#define swimSpeed 1.1   // top swimming speed: a little quicker than rowing, so it keeps up with the boat
#define trot 2.6        // the fastest it runs to catch up along your trail
#define amble 0.8       // its speed to the spot where it lies down or waits ashore
#define potter 0.5      // and nosing about while you stand
#define homeSpeed 1.0   // and heading home
#define heelPause 60    // ticks it stands by you after you stop, before it potters off

// follow aims at one path only (catch-up point or back px behind), so the target never jumps sideways.
static void follow(GameDog *d, const GamePlayer *p) {
    double gone = 0, px = p->X, py = p->Y;
    int i = d->trail.len - 1;
    for (; i >= 0; i--) {
        gameXY q = d->trail.data[i];
        double l = hypot(px - q.x, py - q.y);
        if (l > 0 && gone + l >= back) {
            // slide along this step, so the target glides with the walker instead of hopping crumb to crumb
            double k = (back - gone) / l;
            px = (q.x - px) * k + px;
            py = (q.y - py) * k + py;
            break;
        }
        gone = gone + l;
        px = q.x, py = q.y;
    }
    if (i < 0) { // trail too short to have a point that far back: heel behind the walker's real heading
        d->tx = -p->HX * back + p->X;
        d->ty = -p->HY * back + p->Y;
        return;
    }
    while (d->next < i && hypot(d->trail.data[d->next].x - d->X, d->trail.data[d->next].y - d->Y) < 5) {
        d->next++;
    }
    if (d->next < i) {
        d->tx = d->trail.data[d->next].x;
        d->ty = d->trail.data[d->next].y;
        return;
    }
    d->next = i;
    d->tx = px, d->ty = py;
}

// lost puts the dog behind the walker, out of view, so it runs in rather than popping up beside you.
static void lost(GameDog *d, const GamePlayer *p) {
    double hx = p->HX, hy = p->HY;
    if (hx == 0 && hy == 0) {
        hx = p->Facing;
    }
    d->X = -hx * offscreen + p->X;
    d->Y = -hy * offscreen + p->Y;
    vec_clear(&d->trail);
    d->next = 0;
    d->sniffing = false;
}

// move takes the dog toward its target at up to speed: slower up a bank, swimming where it is deep.
static void move(Game *g, GameDog *d, double toP, double speed, bool following) {
    const GamePlayer *p = &g->Player;
    double mx = d->tx - d->X, my = d->ty - d->Y, ml = hypot(mx, my);
    d->moving = following; // trotting at heel even on a tick it has nothing to close, so the gait never stutters
    if (speed == 0 || ml < 0.05) {
        if (g->still > 30 && !d->homeward && toP > 4) {
            game_Dog_face(d, p->X - d->X, p->Y - d->Y); // at rest it keeps an eye on you
        }
        return;
    }
    if (d->Swimming) {
        speed = fmin(speed, swimSpeed);
    } else {
        double here = world_World_Surface(g->World, d->X, d->Y); // scrambles up banks, like the walker
        speed = speed * game_Pace((world_World_Surface(g->World, mx / ml * 4 + d->X, my / ml * 4 + d->Y) - here) / 4);
    }
    double v = fmin(speed, ml);
    double nx = mx / ml * v + d->X, ny = my / ml * v + d->Y, dep = world_World_Depth(g->World, nx, ny);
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
        game_Game_stamp(g, nx, ny + fmod(floor(d->dist / 5), 2), 1); // paw prints, a little line beside your boots
    }
    d->dist = d->dist + v;
    d->X = nx;
    d->Y = ny;
    d->moving = true;
    if (ml > 1) {
        game_Dog_face(d, mx, my); // a dog nudging the last pixel onto its spot keeps the way it faces
    }
}

// decide is the first behaviour below that fits, so their order is the priority: it sets the target and returns the
// speed to head there (and whether it is at heel, whether its nose is down), or -1 when it has done all it will.
static double decide(Game *g, GameDog *d, double toP, bool *following, bool *sniffing) {
    const GamePlayer *p = &g->Player;
    if (d->bye > 0) { // goodbye
        d->bye--;
        d->moving = false;
        game_Dog_face(d, p->X - d->X, p->Y - d->Y); // a last look back
        return -1;
    }
    if (d->homeward) { // home; out of sight it is already there, curled up where it started
        d->tx = d->home.WX;
        d->ty = d->home.WY;
        return toP > forget || hypot(d->tx - d->X, d->ty - d->Y) < 2 ? -2 : homeSpeed;
    }
    if (toP > lostAt) {
        lost(d, p);
        return -1;
    }
    if (d->greet) { // come up to say hello, and go home again if you don't stop for it
        if (d->t > greetWait || toP > greetSee * 2) {
            d->homeward = true;
            return 0;
        }
        if (d->t % 30 == 1) {
            game_Game_dryNear(g, -p->Facing * 13 + p->X, p->Y + 3, 40, &d->tx, &d->ty);
        }
        return trot;
    }
    if (p->Sitting) { // lie down beside the walker, on whichever side is dry
        if (d->t % 30 == 0) {
            game_Game_dryNear(g, -p->Facing * 13 + p->X, p->Y + 3, 40, &d->tx, &d->ty);
        }
        return amble;
    }
    if (p->Rowing && g->still > 180) { // the boat has stopped out on the water: paddle ashore and wait there
        double x, y;
        if (!d->hasShore && game_Game_dryNear(g, d->X, d->Y, 240, &x, &y)) {
            d->hasShore = true;
            d->shore = (gameXY){x, y};
        }
        if (!d->hasShore) {
            return 0;
        }
        d->tx = d->shore.x, d->ty = d->shore.y;
        return amble;
    }
    if (p->Moving || d->trail.len > 0) { // follow the walker's own footsteps, the same way round water and up banks
        d->hasShore = false;
        follow(d, p);
        d->wait = heelPause;
        following[0] = p->Moving;
        // pace by the gap to the walker too: the next footprint is always close, so it alone never lets the dog trot
        return fmin(trot, fmax(hypot(d->tx - d->X, d->ty - d->Y), toP - back) * 0.12 + 0.3);
    }
    if (d->wait > 0) { // pause
        d->wait--;
        return 0;
    }
    // potter about nearby while the walker stands, nose down at each spot
    if (hypot(d->tx - d->X, d->ty - d->Y) >= 2) {
        return potter;
    }
    for (int i = 0; i < 4; i++) { // sniff about on dry ground, not out in the shallows
        double a = rand_float64(&d->rng) * 2 * M_PI;
        double ax = rand_float64(&d->rng) * 20 + 14;
        double ay = rand_float64(&d->rng) * 14 + 10;
        d->tx = cos(a) * ax + p->X;
        d->ty = sin(a) * ay + p->Y;
        if (world_World_Depth(g->World, d->tx, d->ty) < 0) {
            break;
        }
    }
    d->wait = 90 + rand_intn(&d->rng, 180);
    sniffing[0] = true;
    return potter;
}

// Dog_tick moves the dog one tick, after dogBefore; true when it has gone home and should be dropped.
bool game_Dog_tick(Game *g) {
    GameDog *d = g->dog;
    const GamePlayer *p = &g->Player;
    double toP = hypot(p->X - d->X, p->Y - d->Y);
    if (!d->homeward && d->t > game_dogStay && !p->Sitting && !p->Rowing) {
        d->homeward = true;
        d->bye = game_dogBye;
        game_Game_say(g, "the dog heads home");
    }
    bool following = false, sniffing = false;
    double speed = decide(g, d, toP, &following, &sniffing);
    if (speed < 0) {
        return speed < -1;
    }
    d->sniffing = sniffing;
    if (d->wait > 0 && !p->Moving && !d->homeward && !p->Sitting && d->trail.len == 0) {
        d->sniffing = toP > 20; // beside the walker it wags instead
    }
    if (d->shake > 0) {
        d->shake--;
        if (toP < 60) {
            speed = 0; // stops to shake off, unless it would fall behind
        }
    }
    move(g, d, toP, speed, following);
    return false;
}
