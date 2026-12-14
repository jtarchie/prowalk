#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

enum { actorRadius = 420 }; // animals farther than this forget everything and reset to their home cell

// isAnimal is asked by the bakers on their own threads, so it must touch no shared state.
bool game_isAnimal(WorldKind k) { return world_Kind_Creature(k) != NULL; }

GameActor *game_newActor(WorldThing t) {
    GameActor *a = xcalloc(1, sizeof *a);
    a->T = t;
    a->X = (double)t.WX;
    a->Y = (double)t.WY;
    a->tx = (double)t.WX;
    a->ty = (double)t.WY;
    a->leadX = t.WX;
    a->leadY = t.WY;
    a->turn = (int)((t.Var >> 8) % art_Turns); // each starts facing its own way, so one that never walks still varies
    a->HX = a->ex = sin((double)a->turn * 2 * M_PI / art_Turns);
    a->HY = a->ey = cos((double)a->turn * 2 * M_PI / art_Turns);
    a->rng = rand_pcg(t.Var, 5);
    a->wait = (int)(t.Var % 180);
    return a;
}

static int byHome(const void *p, const void *q) {
    const GameActor *a = ((GameActor *const *)p)[0], *b = ((GameActor *const *)q)[0];
    return a->T.WY != b->T.WY ? (a->T.WY > b->T.WY) - (a->T.WY < b->T.WY) : (a->T.WX > b->T.WX) - (a->T.WX < b->T.WX);
}

// still is how long the walker has been motionless; it softens shyness and lets friendly animals come closer.
void game_Actor_Update(GameActor *a, World *w, double px, double py, int still) {
    game_actorsStep(&a, 1, w, px, py, still, 0, 0);
}

// inOrder is the animals sorted by home, so pushes add up in a fixed order whatever order the map gave; free it.
static GameActor **inOrder(GameActor *const *all, int n) {
    GameActor **as = xcalloc((size_t)(n ? n : 1), sizeof *as);
    memcpy(as, all, (size_t)n * sizeof *as);
    qsort(as, (size_t)n, sizeof *as, byHome);
    for (int i = 0; i < n; i++) {
        as[i]->turn = game_easeTurn(&as[i]->ex, &as[i]->ey, as[i]->HX, as[i]->HY, as[i]->turn);
    }
    return as;
}

// ---------- how the animals behave ----------

#define leash 150.0 // no animal goes farther than this from its home
#define gap 9.0     // two animals keep at least this far apart

typedef enum { anyTime, twilight, atNight } gameHours;
typedef enum { straight, arc, zig, uphill, tree } gameFlight;

// gameSpecies is how one kind of animal behaves: how shy, how quick, when it is about and how it leaves.
typedef struct {
    double shy, speed, stroll, bolt, range;
    int pause, herd;
    gameHours when;
    gameFlight how;
    bool watch, friendly, file, wet, water, wade, burrow;
} gameSpecies;

static const gameSpecies species[] = {
    [world_Deer] = {90, 0.9, 0.3, 70, 50, 240, 2, twilight, straight, .watch = true, .friendly = true},
    [world_Rabbit] = {60, 1.1, 0.35, 25, 30, 120, 0, anyTime, zig, .friendly = true},
    [world_Fox] = {80, 1.0, 0.4, 40, 90, 300, 0, atNight, arc, .watch = true},
    [world_Duck] = {50, 0.5, 0.15, 20, 40, 240, 3, anyTime, straight, .file = true, .wet = true, .water = true},
    [world_Goat] = {75, 1.0, 0.3, 45, 40, 240, 2, anyTime, uphill, .watch = true, .wet = true},
    [world_Bighorn] = {75, 1.0, 0.3, 45, 40, 240, 2, anyTime, uphill, .watch = true, .wet = true},
    [world_Jackrabbit] = {60, 1.3, 0.35, 25, 30, 120, 0, anyTime, zig, .friendly = true},
    [world_Coyote] = {80, 1.0, 0.4, 40, 90, 300, 0, atNight, arc, .watch = true},
    [world_Marmot] = {55, .burrow = true},
    [world_Heron] = {60, 0.5, 0.1, 15, 25, 600, 0, anyTime, straight, .wet = true, .wade = true},
    [world_Squirrel] = {70, 1.5, 0.5, 20, 25, 90, 0, anyTime, tree, .watch = false},
    [world_Ringtail] = {70, 1.5, 0.5, 30, 40, 120, 0, atNight, tree, .watch = true}, // juniper is its cover
    [world_Hare] = {35, 1.6, 0.3, 120, 40, 300, 0, anyTime, zig, .watch = false},
};

static const gameSpecies *kindOf(WorldKind k) {
    static const gameSpecies none = {0};
    return (unsigned)k < sizeof species / sizeof species[0] ? &species[k] : &none;
}

// canStand says whether an animal of this kind may be at a spot: ducks out on the water, herons in the shallows.
static bool canStand(World *w, WorldKind k, double x, double y) {
    const gameSpecies *s = kindOf(k);
    double d = world_World_Depth(w, x, y);
    if (s->water) {
        return d > 3;
    }
    if (s->wade) {
        return d > 0.2 && d < 2.3;
    }
    return d < 0.5;
}

// awake is how lively a kind is at this hour and in this weather, 0.3 (mostly standing) to 1.
static double awake(const gameSpecies *s, double night, double rain) {
    double dusk = 1 - fabs(2 * night - 1), act = 1 - 0.6 * night;
    if (s->when == twilight) {
        act = 0.4 + 0.6 * dusk;
    } else if (s->when == atNight) {
        act = 0.3 + 0.7 * fmax(dusk, night);
    }
    if (!s->wet && rain > 0.4) {
        act = act * 0.5;
    }
    return act;
}

// gameSeen is another animal as it stood at the start of the tick, so the order they move in cannot matter.
typedef struct {
    double X, Y, HX, HY;
    int leadX, leadY, slot;
    bool fleeing, fixed;
} gameSeen;

// gameSenses is what an animal can tell this tick, worked out once before it picks what to do.
typedef struct {
    const gameSpecies *s;
    World *w;
    double px, py, hx, hy;
    int still;
    double night, rain;
    double shy, reach, dx, dy, d, act, range;
    double cx, cy, loose; // where it strolls round: its home, or its place beside the one it follows
    const gameSeen *mate; // a herd mate the walker has frightened
    double near, sway, pace;
    bool ran;
} gameSenses;

// flightDir bends "straight away from the walker" (ax, ay) into this kind's own way of leaving.
static void flightDir(const GameActor *a, const gameSenses *c, bool close, double ax, double ay, double *fx,
                      double *fy) {
    double rot = 0;
    if (close) {
        rot = 0; // the walker is nearly on it: no style, just away
    } else if (c->s->how == arc) {
        rot = (a->T.Var & 1) != 0 ? 0.9 : -0.9; // a fox circles off to one side, always the same side
    } else if (c->s->how == zig) {
        rot = fmod(floor(a->dist / 14), 2) != 0 ? 0.6 : -0.6;
    } else if (c->s->how == uphill) {
        double best = -1e9;
        for (int k = -2; k <= 2; k++) {
            double r = k * 0.5;
            double qx = ax * cos(r) - ay * sin(r), qy = ax * sin(r) + ay * cos(r);
            double h = world_World_AtF(c->w, a->X + qx * 30, a->Y + qy * 30, NULL).H - abs(k) * 0.01;
            if (h > best && canStand(c->w, a->T.Kind, a->X + qx * 30, a->Y + qy * 30)) {
                best = h;
                rot = r;
            }
        }
    }
    fx[0] = ax * cos(rot) - ay * sin(rot);
    fy[0] = ax * sin(rot) + ay * cos(rot);
}

// leash keeps a flight target inside the leash: at the edge it slides round the circle, and stands when cornered.
static void leashed(GameActor *a, double ax, double ay) {
    double hx = a->T.WX, hy = a->T.WY;
    double rx = a->tx - hx, ry = a->ty - hy, rl = hypot(rx, ry);
    if (rl <= leash) {
        return;
    }
    a->tx = hx + rx / rl * leash;
    a->ty = hy + ry / rl * leash;
    if ((a->tx - a->X) * ax + (a->ty - a->Y) * ay > 1) {
        return;
    }
    double ox = a->X - hx, oy = a->Y - hy, ol = fmax(hypot(ox, oy), 1e-6);
    double sx = -oy / ol, sy = ox / ol, along = sx * ax + sy * ay;
    if (fabs(along) < 0.2) { // cornered at the far side: stand
        a->tx = a->X;
        a->ty = a->Y;
        return;
    }
    double sg = along < 0 ? -1 : 1;
    double qx = ox + sx * sg * 40, qy = oy + sy * sg * 40, ql = hypot(qx, qy);
    a->tx = hx + qx / ql * leash;
    a->ty = hy + qy / ql * leash;
}

// apart nudges (x, y) away from any other animal that was closer than gap at the start of the tick.
static bool apart(const GameActor *a, const gameSeen *seen, int n, int self, double *x, double *y) {
    bool pushed = false;
    for (int j = 0; j < n; j++) {
        const gameSeen *o = &seen[j];
        bool mate = o->leadX == a->leadX && o->leadY == a->leadY;
        // in a herd the one in front has right of way while it walks, or its own followers box it in
        if (j == self || (mate && o->slot > a->slot && a->moving)) {
            continue;
        }
        double ox = x[0] - o->X, oy = y[0] - o->Y, ol = hypot(ox, oy);
        if (ol >= gap) {
            continue;
        }
        if (ol < 1e-3) { // exactly on top of each other: part along each one's own facing
            ox = sin((double)(a->T.Var % 628) / 100);
            oy = cos((double)(a->T.Var % 628) / 100);
            ol = 1;
        }
        double push = fmin(0.6, (gap - ol) * ((o->fixed || (mate && o->slot < a->slot)) ? 1.0 : 0.5));
        x[0] = x[0] + ox / ol * push;
        y[0] = y[0] + oy / ol * push;
        pushed = true;
    }
    return pushed;
}

// sense works out what an animal can tell this tick: how near the walker is, how lively it feels, where its herd is.
static void sense(GameActor *a, gameSenses *c, const gameSeen *seen, int n, int self) {
    const gameSpecies *s = c->s;
    double calm = fmax(0.3, 1 - c->still / 600.0); // stillness softens shyness and lets friendly animals come closer
    c->shy = s->shy * calm;
    c->reach = (s->shy + s->bolt) * calm;
    c->dx = a->X - c->px;
    c->dy = a->Y - c->py;
    c->d = hypot(c->dx, c->dy);
    c->hx = a->T.WX;
    c->hy = a->T.WY;
    c->act = awake(s, c->night, c->rain);
    c->range = s->range * (0.5 + 0.5 * c->act);
    // a follower strolls round its place beside its leader instead of round its own home
    c->cx = c->hx, c->cy = c->hy, c->loose = 1e9;
    c->mate = NULL;
    const gameSeen *lead = NULL;
    int ahead = s->file ? a->slot - 1 : 0;
    for (int j = 0; j < n; j++) {
        const gameSeen *o = &seen[j];
        if (j == self || o->leadX != a->leadX || o->leadY != a->leadY) {
            continue;
        }
        if (o->fleeing) {
            c->mate = o;
        }
        if (a->slot > 0 && o->slot == ahead) {
            lead = o;
        }
    }
    if (lead != NULL && s->file) {
        double bx = a->X - lead->X, by = a->Y - lead->Y, bl = fmax(hypot(bx, by), 1e-6);
        c->cx = lead->X + bx / bl * 11; // trail the one ahead, so the line bends where the leader turned
        c->cy = lead->Y + by / bl * 11;
        c->loose = 3;
        c->range = 0;
    } else if (lead != NULL) {
        double ang = a->slot * 2.4 + (double)(a->T.Var % 7);
        c->cx = lead->X + cos(ang) * 16;
        c->cy = lead->Y + sin(ang) * 16;
        c->loose = 26;
        c->range = 12;
    }
    c->near = 30 + 10 * a->slot; // a herd stops in ranks, or the ones behind shove the first into a fright
    // a follower runs a little off the line and at its own pace, or a herd in flight moves like one animal copied
    c->sway = a->slot > 0 ? 0.3 * sin(a->dist / 11 + (double)(a->T.Var % 628) / 100) : 0;
    c->pace = a->slot > 0 ? 0.92 + 0.12 * (double)((a->T.Var >> 10) % 100) / 100 : 1;
    c->ran = a->startled;
    a->startled = false;
    a->fleeing = c->d > 0.1 && (c->d < c->shy || (a->fleeing && c->d < c->reach));
}

// swayed points the animal along (x, y) turned by its sway, 40 px out.
static void swayed(GameActor *a, const gameSenses *c, double x, double y) {
    a->tx = (x * cos(c->sway) - y * sin(c->sway)) * 40 + a->X;
    a->ty = (x * sin(c->sway) + y * cos(c->sway)) * 40 + a->Y;
}

// decide is the first behaviour below that fits, so their order is the priority: it sets where the animal heads and
// returns the speed to go there, or -1 to stay put this tick.
static double decide(GameActor *a, const gameSenses *c) {
    const gameSpecies *s = c->s;
    double d = c->d;
    if (a->fleeing && s->how == tree && a->hasCover) { // hide behind its tree
        double ux = a->coverX - c->px, uy = a->coverY - c->py, ul = fmax(hypot(ux, uy), 1e-6);
        a->tx = a->coverX + ux / ul * 7; // round the back of its trunk
        a->ty = a->coverY + uy / ul * 7;
        a->wait = 0;
        a->startled = true;
        return s->speed;
    }
    if (a->fleeing) { // flee
        double fx, fy;
        flightDir(a, c, d < c->shy * 0.75, c->dx / d, c->dy / d, &fx, &fy);
        swayed(a, c, fx, fy);
        leashed(a, c->dx / d, c->dy / d);
        a->wait = 0;
        a->startled = true;
        return s->speed * c->pace;
    }
    if (c->mate != NULL && d < c->reach * 1.5) { // run with the herd, leaning its own way out
        swayed(a, c, c->dx / d * 0.3 + c->mate->HX, c->dy / d * 0.3 + c->mate->HY);
        leashed(a, c->mate->HX, c->mate->HY);
        a->wait = 0;
        a->startled = true;
        return s->speed * c->pace;
    }
    if (c->ran) { // look back: the fright is over, so stop where it is
        a->tx = a->X;
        a->ty = a->Y;
        a->wait = 90 + rand_intn(&a->rng, 120);
        a->watch = s->watch ? a->wait : 0;
        return s->stroll;
    }
    if (s->friendly && c->still > 300 && d > 1 && d < s->shy + s->bolt + 60 &&
        hypot(c->dx / d * c->near + c->px - c->hx, c->dy / d * c->near + c->py - c->hy) < leash) { // come up to you
        if (d < c->near + (a->moving ? 4 : 10)) {
            a->moving = false; // beside the still walker it keeps them company; strolling off only brings it back
            return -1;
        }
        a->tx = c->dx / d * c->near + c->px;
        a->ty = c->dy / d * c->near + c->py;
        return s->stroll * 0.7;
    }
    if (hypot(c->cx - a->X, c->cy - a->Y) > c->loose) { // catch up: left behind
        a->tx = c->cx;
        a->ty = c->cy;
        a->wait = 0;
        return fmin(s->speed, s->stroll * 1.5);
    }
    if (a->wait > 0) { // stand
        a->wait--;
        a->moving = false;
        if (a->watch > 1 && d > 0.1) {
            a->watch--;
            a->HX = -c->dx / d;
            a->HY = -c->dy / d;
        }
        return -1;
    }
    if (hypot(a->tx - a->X, a->ty - a->Y) < 2) { // pick a stroll
        for (int i = 0; i < 4; i++) {            // never into the walker's reach, which only starts the next fright
            double r = rand_float64(&a->rng) * c->range;
            double ang = rand_float64(&a->rng) * 2 * M_PI;
            a->tx = cos(ang) * r + c->cx;
            a->ty = sin(ang) * r * 0.7 + c->cy;
            if (hypot(a->tx - c->px, a->ty - c->py) > c->reach + 10) {
                break;
            }
            a->tx = a->X;
            a->ty = a->Y;
        }
        a->wait = f2i(floor((60 + rand_intn(&a->rng, s->pause)) / c->act));
        a->moving = false;
        return -1;
    }
    return s->stroll; // stroll
}

// move has the animal choose what to do, then walks it there: kept on its leash and off ground it cannot stand on.
static void move(GameActor *a, gameSenses *c, const gameSeen *seen, int n, int self) {
    sense(a, c, seen, n, self);
    double speed = decide(a, c);
    if (speed < 0) {
        return;
    }
    double d = c->d;
    if (!a->startled && hypot(a->tx - c->hx, a->ty - c->hy) > leash) {
        a->tx = c->hx;
        a->ty = c->hy;
    }
    double mx = a->tx - a->X, my = a->ty - a->Y, ml = hypot(mx, my);
    if (ml < 0.5) {
        a->moving = false;
        if (a->fleeing && d > 0.1) {
            a->HX = -c->dx / d; // cornered or behind its tree: it watches
            a->HY = -c->dy / d;
        }
        return;
    }
    double st = fmin(speed, ml);
    double nx = mx / ml * st + a->X, ny = my / ml * st + a->Y;
    if (!canStand(c->w, a->T.Kind, nx, ny)) {
        // turned back by water or shore: head home, or stand if that is toward the walker
        a->tx = a->fleeing ? a->X : c->hx;
        a->ty = a->fleeing ? a->Y : c->hy;
        a->moving = false;
        return;
    }
    a->dist = a->dist + speed;
    a->X = nx;
    a->Y = ny;
    a->moving = true;
    a->HX = mx / ml;
    a->HY = my / ml;
}

static void step(GameActor *a, gameSenses *c, const gameSeen *seen, int n, int self) {
    c->s = kindOf(a->T.Kind);
    if (c->s->burrow) {
        double calm = fmax(0.3, 1 - c->still / 600.0);
        // sit still nearby and it comes back up
        a->hiding = c->night > 0.6 || c->rain > 0.5 || hypot(a->X - c->px, a->Y - c->py) < c->s->shy * calm;
        return;
    }
    double x0 = a->X, y0 = a->Y;
    move(a, c, seen, n, self);
    double x = a->X, y = a->Y;
    if (!apart(a, seen, n, self, &x, &y) || !canStand(c->w, a->T.Kind, x, y)) {
        return;
    }
    a->X = x;
    a->Y = y;
    // someone stands in the way of a stroll: settle here rather than walk on the spot against them
    if (a->moving && !a->startled && hypot(a->tx - x, a->ty - y) > hypot(a->tx - x0, a->ty - y0) - 0.05) {
        a->tx = x;
        a->ty = y;
        a->moving = false;
        a->wait = a->wait > 30 ? a->wait : 30;
    }
}

// actorsStep moves these animals one tick; each sees the others as they were, so their order cannot matter.
void game_actorsStep(GameActor *const *all, int n, World *w, double px, double py, int still, double night,
                     double rain) {
    GameActor **as = inOrder(all, n);
    gameSeen *seen = xcalloc((size_t)(n ? n : 1), sizeof *seen);
    for (int i = 0; i < n; i++) {
        const GameActor *a = as[i];
        seen[i] =
            (gameSeen){a->X, a->Y, a->HX, a->HY, a->leadX, a->leadY, a->slot, a->fleeing, kindOf(a->T.Kind)->burrow};
    }
    gameSenses c = {.w = w, .px = px, .py = py, .still = still, .night = night, .rain = rain};
    for (int i = 0; i < n; i++) {
        step(as[i], &c, seen, n, i);
    }
    free(seen);
    free(as);
}

const char *game_Actor_Frame(const GameActor *a) {
    if (a->hiding) {
        return "burrow";
    }
    if (!a->moving) {
        return "idle";
    }
    switch (a->T.Kind) {
    case world_Rabbit:
    case world_Hare:
    case world_Jackrabbit:
        return ((int)(a->dist / 6) % 2) ? "idle" : "hop";
    case world_Heron:
        return ((int)(a->dist / 5) % 2) ? "idle" : "step";
    case world_Squirrel:
    case world_Ringtail:
        return "run";
    case world_Duck:
        return "idle";
    }
    static const char *const cycle[4] = {"walkA", "idle", "walkB", "idle"};
    return cycle[(int)(a->dist / 5) % 4];
}

const ArtSprite *game_Actor_Sprite(const GameActor *a) {
    return art_Turned(world_Kind_Creature(a->T.Kind), game_Actor_Frame(a), a->turn);
}

// wake brings one animal to life if it is not already; lead is the home of the one it keeps company with.
static void wake(Game *g, const gameChunk *ch, WorldThing t, gameKey lead, int slot) {
    gameKey k = {t.WX, t.WY};
    if (map_get(&g->actors, &k) != NULL || (slot > 0 && !canStand(g->World, t.Kind, t.WX, t.WY))) {
        return;
    }
    GameActor *a = game_newActor(t);
    a->leadX = lead.x;
    a->leadY = lead.y;
    a->slot = slot;
    double best =
        70; // ponytail: only trees in the squirrel's own chunk count; search neighbours if squirrels ignore near trees
    for (int i = 0; kindOf(t.Kind)->how == tree && i < ch->things.len; i++) {
        WorldThing c = ch->things.data[i];
        double cd = hypot((double)(c.WX - t.WX), (double)(c.WY - t.WY));
        bool cover = c.Kind == world_Broadleaf || c.Kind == world_Conifer ||
                     (t.Kind == world_Ringtail && (c.Kind == world_Juniper || c.Kind == world_Hoodoo ||
                                                   c.Kind == world_Boulder)); // in a canyon, rock is cover too
        if (cover && cd < best) {
            best = cd;
            a->hasCover = true;
            a->coverX = c.WX;
            a->coverY = c.WY;
        }
    }
    GameActor **slotp = map_put(&g->actors, &k, NULL);
    slotp[0] = a;
}

// updateCharacters wakes animals near the walker, drops those far away, and gives every character its tick.
void game_Game_updateCharacters(Game *g) {
    double px = g->Player.X, py = g->Player.Y;
    int r = actorRadius;
    static const int off[3][2] = {{9, 5}, {-8, 6}, {3, -9}};
    for (int cy = floor_div((int)py - r, game_CS); cy <= floor_div((int)py + r, game_CS); cy++) {
        for (int cx = floor_div((int)px - r, game_CS); cx <= floor_div((int)px + r, game_CS); cx++) {
            const gameChunk *ch = game_Chunks_peek(g->Chunks, cx, cy);
            if (ch == NULL) {
                continue;
            }
            for (int i = 0; i < ch->things.len; i++) {
                WorldThing t = ch->things.data[i];
                if (!game_isAnimal(t.Kind) || hypot((double)t.WX - px, (double)t.WY - py) >= (double)r) {
                    continue;
                }
                gameKey lead = {t.WX, t.WY};
                wake(g, ch, t, lead, 0);
                // company is made here, not in the world, so the scatter of things stays as it was
                int n = (int)(art_Hash(t.Var, 3, 0) % (uint64_t)(kindOf(t.Kind)->herd + 1));
                for (int c = 1; c <= n; c++) {
                    WorldThing m = t;
                    m.WX += off[c - 1][0];
                    m.WY += off[c - 1][1];
                    m.Var = art_Hash(t.Var, c, 1);
                    wake(g, ch, m, lead, c);
                }
            }
        }
    }
    VEC(gameKey) gone = {0};
    VEC(GameActor *) live = {0};
    for (size_t i = 0; i < g->actors.cap; i++) {
        if (!map_used(&g->actors, i)) {
            continue;
        }
        GameActor *a = ((GameActor **)map_val(&g->actors, i))[0];
        if (hypot((double)a->leadX - px, (double)a->leadY - py) > (double)r + 80) {
            vec_push(&gone, ((const gameKey *)map_key(&g->actors, i))[0]);
            continue;
        }
        vec_push(&live, a);
    }
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    game_actorsStep(live.data, live.len, g->World, px, py, g->still, night, g->Sky->Now.Rain);
    if (game_Game_dogBefore(g) && game_Dog_tick(g)) {
        game_Game_dropDog(g);
    }
    vec_free(&live);
    for (int i = 0; i < gone.len; i++) {
        free(((GameActor **)map_get(&g->actors, &gone.data[i]))[0]);
        map_del(&g->actors, &gone.data[i]);
    }
    vec_free(&gone);
}

void game_Game_updateFlock(Game *g) {
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    if (g->flock == NULL) {
        if (night < 0.3 && g->Sky->Now.Rain < 0.4 && art_Rand01(g->World->Seed + 71, g->Tick / 60, 0) < 0.012 &&
            g->Tick % 60 == 0) {
            double a = art_Rand01(g->World->Seed + 72, g->Tick, 0) * 2 * M_PI;
            GameFlock *f = xcalloc(1, sizeof *f);
            f->X = -cos(a) * 420 + g->Player.X;
            f->Y = -sin(a) * 420 + g->Player.Y;
            f->VX = cos(a) * 1.6;
            f->VY = sin(a) * 1.6;
            f->N = 3 + (int)(art_Hash(g->World->Seed + 73, g->Tick, 0) % 5);
            if (g->dry > 0.5) {
                f->N = 2; // ravens keep to pairs
                f->ravens = true;
            }
            if (g->wall > 0.2 && art_Hash(g->World->Seed + 74, g->Tick, 0) % 6 == 0) {
                f->N = 1;
                f->ravens = false;
                f->condor = true;
                f->X = g->Player.X - cos(a) * 160; // it rides a thermal over the canyon, so it starts near
                f->Y = g->Player.Y - sin(a) * 160;
            }
            f->life = f->condor ? game_flockLife * 3 : game_flockLife;
            f->Z = world_World_Surface(g->World, f->X, f->Y) + 60; // drawn once before its first tick sets it
            g->flock = f;
        }
        return;
    }
    GameFlock *f = g->flock;
    if (f->condor) {
        double a = atan2(f->VY, f->VX) + 0.007, v = 1.1; // a slow wheel about 300 px across
        f->VX = cos(a) * v;
        f->VY = sin(a) * v;
    }
    f->X = f->X + f->VX;
    f->Y = f->Y + f->VY;
    int age = (f->condor ? game_flockLife * 3 : game_flockLife) - f->life;
    if (f->condor) {
        // circling, it looks ahead nowhere in particular: one height for the whole wheel, clear of all of it
        if (age == 0) {
            double r = 1.1 / 0.007, cx = f->X - f->VY / 1.1 * r, cy = f->Y + f->VX / 1.1 * r, top = -HUGE_VAL;
            for (int i = 0; i < 24; i++) {
                double a = i * M_PI / 12;
                top = fmax(top, world_World_Surface(g->World, cx + cos(a) * r, cy + sin(a) * r));
            }
            f->Z = top + 60;
        }
        if (--f->life <= 0) {
            free(g->flock);
            g->flock = NULL;
        }
        return;
    }
    if (age % 8 == 0) {
        // one new sample at the far end; a new flock reads its whole line
        memmove(f->land, f->land + 1, sizeof f->land - sizeof f->land[0]);
        for (int i = age == 0 ? 0 : game_flockLook - 1; i < game_flockLook; i++) {
            double t = (double)(i - 4) * 8;
            f->land[i] = (float)world_World_Surface(g->World, f->VX * t + f->X, f->VY * t + f->Y);
        }
    }
    double top = (double)f->land[0], here = world_World_Surface(g->World, f->X, f->Y);
    for (int i = 1; i < game_flockLook; i++) {
        top = fmax(top, (double)f->land[i]);
    }
    // 60 px over the highest land coming, but never so far above the land below that the flock leaves the screen
    double want = fmin(top + 60, here + 120);
    f->Z = age == 0 ? want : f->Z + fmax(-0.3, fmin(0.5, want - f->Z));
    f->Z = fmax(f->Z, here + 20); // a cliff the easing was too slow for
    if (--f->life <= 0) {
        free(g->flock);
        g->flock = NULL;
    }
}

// animalComing is true while a friendly animal is walking up to the still walker, so the idle walk waits for it.
bool game_Game_animalComing(Game *g) {
    for (size_t i = 0; i < g->actors.cap; i++) {
        if (!map_used(&g->actors, i)) {
            continue;
        }
        const GameActor *a = ((GameActor **)map_val(&g->actors, i))[0];
        const gameSpecies *sp = kindOf(a->T.Kind); // the same distance it starts its approach from
        if (sp->friendly && a->moving && g->still > 300 &&
            hypot(a->X - g->Player.X, a->Y - g->Player.Y) < sp->shy + sp->bolt + 60) {
            return true;
        }
    }
    return false;
}
