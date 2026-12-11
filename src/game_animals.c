#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

enum {
    actorRadius = 420, // animals farther than this forget everything and reset to their home cell
    leash = 150,
    actorGap = 9, // two animals keep at least this far apart
};

typedef enum { fleeAway, fleeArc, fleeZig, fleeTree, fleeUp } escape;
typedef enum { byDay, byTwilight, byNight } hours;

typedef struct {
    double shy, speed, stroll;
    double bolt;  // how far past its shy distance a fright carries it
    double range; // how far from home it strolls
    int pause;    // longest stand between strolls, in ticks
    escape how;
    hours when;
    int herd;   // most companions; 0 keeps to itself
    bool file;  // companions follow in a line, not a loose group
    bool watch; // stops and looks back at the walker after running
    bool wet;   // does not mind rain
    bool water;
    bool wade;   // lives in the shallows, neither on land nor out deep
    bool burrow; // stays by its hole and ducks into it instead of running
    bool friendly;
    bool ok;
} species;

static species kinds(WorldKind k) {
    switch (k) {
    case world_Deer:
        return (species){.shy = 90,
                         .speed = 0.9,
                         .stroll = 0.3,
                         .bolt = 70,
                         .range = 50,
                         .pause = 240,
                         .when = byTwilight,
                         .herd = 2,
                         .watch = true,
                         .friendly = true,
                         .ok = true};
    case world_Rabbit:
        return (species){.shy = 60,
                         .speed = 1.1,
                         .stroll = 0.35,
                         .bolt = 25,
                         .range = 30,
                         .pause = 120,
                         .how = fleeZig,
                         .friendly = true,
                         .ok = true};
    case world_Fox:
        return (species){.shy = 80,
                         .speed = 1.0,
                         .stroll = 0.4,
                         .bolt = 40,
                         .range = 90,
                         .pause = 300,
                         .how = fleeArc,
                         .when = byNight,
                         .watch = true,
                         .ok = true};
    case world_Duck:
        return (species){.shy = 50,
                         .speed = 0.5,
                         .stroll = 0.15,
                         .bolt = 20,
                         .range = 40,
                         .pause = 240,
                         .herd = 3,
                         .file = true,
                         .wet = true,
                         .water = true,
                         .ok = true};
    case world_Goat:
        return (species){.shy = 75,
                         .speed = 1.0,
                         .stroll = 0.3,
                         .bolt = 45,
                         .range = 40,
                         .pause = 240,
                         .how = fleeUp,
                         .herd = 2,
                         .watch = true,
                         .wet = true,
                         .ok = true};
    case world_Marmot:
        return (species){.shy = 55, .burrow = true, .ok = true};
    case world_Heron:
        return (species){.shy = 60,
                         .speed = 0.5,
                         .stroll = 0.1,
                         .bolt = 15,
                         .range = 25,
                         .pause = 600,
                         .wet = true,
                         .wade = true,
                         .ok = true};
    case world_Squirrel:
        return (species){
            .shy = 70, .speed = 1.5, .stroll = 0.5, .bolt = 20, .range = 25, .pause = 90, .how = fleeTree, .ok = true};
    case world_Hare:
        return (species){
            .shy = 35, .speed = 1.6, .stroll = 0.3, .bolt = 120, .range = 40, .pause = 300, .how = fleeZig, .ok = true};
    default:
        return (species){0};
    }
}

bool game_isAnimal(WorldKind k) { return kinds(k).ok; }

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

static bool okAt(World *w, double x, double y, species sp) {
    double d = world_World_Depth(w, x, y);
    if (sp.water) {
        return d > 3;
    }
    if (sp.wade) {
        return d > 0.2 && d < 2.3;
    }
    return d < 0.5;
}

// awake is how lively a kind is at this hour and in this weather, 0.3 (mostly standing) to 1.
static double awake(species sp, double night, double rain) {
    double twilight = 1 - fabs(2 * night - 1);
    double act = 1 - 0.6 * night;
    if (sp.when == byTwilight) {
        act = 0.4 + 0.6 * twilight;
    } else if (sp.when == byNight) {
        act = 0.3 + 0.7 * fmax(twilight, night);
    }
    if (!sp.wet && rain > 0.4) {
        act *= 0.5;
    }
    return act;
}

// flightDir bends "straight away from the walker" (ax, ay) into this kind's own way of leaving.
static void flightDir(const GameActor *a, World *w, species sp, bool close, double ax, double ay, double *ox,
                      double *oy) {
    double rot = 0;
    if (close) {
        // the walker is nearly on it: no style, just away
    } else if (sp.how == fleeArc) {
        rot = (a->T.Var & 1) ? 0.9 : -0.9; // a fox circles off to one side, always the same side
    } else if (sp.how == fleeZig) {
        rot = ((int)(a->dist / 14) % 2) ? 0.6 : -0.6;
    } else if (sp.how == fleeUp) {
        double best = -1e9;
        for (int k = -2; k <= 2; k++) {
            double r = k * 0.5;
            double qx = ax * cos(r) - ay * sin(r), qy = ax * sin(r) + ay * cos(r);
            double h = world_World_AtF(w, a->X + qx * 30, a->Y + qy * 30, NULL).H - abs(k) * 0.01;
            if (h > best && okAt(w, a->X + qx * 30, a->Y + qy * 30, sp)) {
                best = h;
                rot = r;
            }
        }
    }
    *ox = ax * cos(rot) - ay * sin(rot);
    *oy = ax * sin(rot) + ay * cos(rot);
}

// leashed keeps a flight target inside the leash: at the edge it slides round the circle, and stands when cornered,
// where the old rule sent it home through the walker.
static void leashed(const GameActor *a, double ax, double ay, double *tx, double *ty) {
    double hx = (double)a->T.WX, hy = (double)a->T.WY;
    double rx = *tx - hx, ry = *ty - hy, rl = hypot(rx, ry);
    if (rl <= (double)leash) {
        return;
    }
    *tx = hx + rx / rl * (double)leash;
    *ty = hy + ry / rl * (double)leash;
    if ((*tx - a->X) * ax + (*ty - a->Y) * ay > 1) {
        return;
    }
    double ox = a->X - hx, oy = a->Y - hy, ol = fmax(hypot(ox, oy), 1e-6);
    double sx = -oy / ol, sy = ox / ol;
    double along = sx * ax + sy * ay;
    if (fabs(along) < 0.2) {
        *tx = a->X; // cornered at the far side: stand
        *ty = a->Y;
        return;
    }
    double sg = along < 0 ? -1 : 1;
    double qx = ox + sx * sg * 40, qy = oy + sy * sg * 40, ql = hypot(qx, qy);
    *tx = hx + qx / ql * (double)leash;
    *ty = hy + qy / ql * (double)leash;
}

// apart nudges a spot away from any other animal's last position that is closer than actorGap.
static bool apart(const GameActor *a, const GameActorEnv *env, double *x, double *y) {
    bool pushed = false;
    for (int j = 0; env != NULL && j < env->n; j++) {
        const GameActorSeen *o = &env->seen[j];
        bool mate = o->leadX == a->leadX && o->leadY == a->leadY;
        if (j == env->self || (mate && o->slot > a->slot && a->moving)) {
            continue; // in a herd the one in front has right of way while it walks, or its own followers box it in
        }
        double ox = *x - env->seen[j].X, oy = *y - env->seen[j].Y, ol = hypot(ox, oy);
        if (ol >= (double)actorGap) {
            continue;
        }
        if (ol < 1e-3) { // exactly on top of each other: part along each one's own facing
            ox = sin((double)(a->T.Var % 628) / 100);
            oy = cos((double)(a->T.Var % 628) / 100);
            ol = 1;
        }
        double push = fmin(0.6, ((double)actorGap - ol) * (o->fixed || (mate && o->slot < a->slot) ? 1.0 : 0.5));
        *x += ox / ol * push;
        *y += oy / ol * push;
        pushed = true;
    }
    return pushed;
}

// still is how long the walker has been motionless; it softens shyness and lets friendly animals come closer.
void game_Actor_Update(GameActor *a, World *w, double px, double py, int still) {
    game_Actor_Step(a, w, px, py, still, NULL);
}

static void actorMove(GameActor *a, World *w, double px, double py, int still, const GameActorEnv *env, species sp) {
    double night = env != NULL ? env->Night : 0, rain = env != NULL ? env->Rain : 0;
    double calm = fmax(0.3, 1 - (double)still / 600);
    double shy = sp.shy * calm, reach = (sp.shy + sp.bolt) * calm;
    double dx = a->X - px, dy = a->Y - py;
    double d = hypot(dx, dy);
    double hx = (double)a->T.WX, hy = (double)a->T.WY;
    double act = awake(sp, night, rain);
    double range = sp.range * (0.5 + 0.5 * act);
    // a follower strolls round its place beside its leader instead of round its own home
    double cx = hx, cy = hy, loose = 1e9;
    const GameActorSeen *mate = NULL, *lead = NULL; // a herd mate the walker has frightened; the one it follows
    int ahead = sp.file ? a->slot - 1 : 0;
    for (int j = 0; env != NULL && j < env->n; j++) {
        const GameActorSeen *o = &env->seen[j];
        if (j == env->self || o->leadX != a->leadX || o->leadY != a->leadY) {
            continue;
        }
        if (o->fleeing) {
            mate = o;
        }
        if (a->slot > 0 && o->slot == ahead) {
            lead = o;
        }
    }
    if (lead != NULL) {
        if (sp.file) {
            double bx = a->X - lead->X, by = a->Y - lead->Y, bl = fmax(hypot(bx, by), 1e-6);
            cx = lead->X + bx / bl * 11; // trail the one ahead, so the line bends where the leader turned
            cy = lead->Y + by / bl * 11;
            loose = 3;
            range = 0;
        } else {
            double ang = a->slot * 2.4 + (double)(a->T.Var % 7);
            cx = lead->X + cos(ang) * 16;
            cy = lead->Y + sin(ang) * 16;
            loose = 26;
            range = 12;
        }
    }
    double near = 30 + 10 * a->slot; // a herd stops in ranks, or the ones behind shove the first into a fright
    // a follower runs a little off the line and at its own pace, or a herd in flight moves like one animal copied
    double sway = a->slot > 0 ? 0.3 * sin(a->dist / 11 + (double)(a->T.Var % 628) / 100) : 0;
    double pace = a->slot > 0 ? 0.92 + 0.12 * (double)((a->T.Var >> 10) % 100) / 100 : 1;
    double speed = sp.stroll;
    bool ran = a->startled;
    a->startled = false;
    a->fleeing = d > 0.1 && (d < shy || (a->fleeing && d < reach));
    if (a->fleeing && sp.how == fleeTree && a->hasCover) {
        double ux = a->coverX - px, uy = a->coverY - py, ul = fmax(hypot(ux, uy), 1e-6);
        a->tx = a->coverX + ux / ul * 7; // round the back of its trunk
        a->ty = a->coverY + uy / ul * 7;
        speed = sp.speed;
        a->wait = 0;
        a->startled = true;
    } else if (a->fleeing) {
        double fx, fy;
        flightDir(a, w, sp, d < shy * 0.75, dx / d, dy / d, &fx, &fy);
        a->tx = (fx * cos(sway) - fy * sin(sway)) * 40 + a->X;
        a->ty = (fx * sin(sway) + fy * cos(sway)) * 40 + a->Y;
        leashed(a, dx / d, dy / d, &a->tx, &a->ty);
        speed = sp.speed * pace;
        a->wait = 0;
        a->startled = true;
    } else if (mate != NULL && d < reach * 1.5) {
        double lx = dx / d * 0.3 + mate->HX, ly = dy / d * 0.3 + mate->HY; // with the herd, leaning its own way out
        a->tx = (lx * cos(sway) - ly * sin(sway)) * 40 + a->X;
        a->ty = (lx * sin(sway) + ly * cos(sway)) * 40 + a->Y;
        leashed(a, mate->HX, mate->HY, &a->tx, &a->ty);
        speed = sp.speed * pace;
        a->wait = 0;
        a->startled = true;
    } else if (ran) {
        a->tx = a->X; // the fright is over: stop where it is and look back
        a->ty = a->Y;
        a->wait = 90 + rand_intn(&a->rng, 120);
        a->watch = sp.watch ? a->wait : 0;
    } else if (sp.friendly && still > 300 && d > 1 && d < sp.shy + sp.bolt + 60 &&
               hypot(dx / d * near + px - hx, dy / d * near + py - hy) < (double)leash) {
        if (d < near + (a->moving ? 4 : 10)) {
            a->moving = false; // beside the still walker it keeps them company; strolling off only brings it back
            return;
        }
        a->tx = dx / d * near + px;
        a->ty = dy / d * near + py;
        speed = sp.stroll * 0.7;
    } else if (hypot(cx - a->X, cy - a->Y) > loose) {
        a->tx = cx; // left behind: catch up
        a->ty = cy;
        speed = fmin(sp.speed, sp.stroll * 1.5);
        a->wait = 0;
    } else if (a->wait > 0) {
        a->wait--;
        a->moving = false;
        if (a->watch > 1 && d > 0.1) {
            a->watch--;
            a->HX = -dx / d;
            a->HY = -dy / d;
        }
        return;
    } else if (hypot(a->tx - a->X, a->ty - a->Y) < 2) {
        for (int k = 0; k < 4; k++) { // a stroll never heads into the walker's reach, which only starts the next fright
            double r = rand_float64(&a->rng) * range;
            double ang = rand_float64(&a->rng) * 2 * M_PI;
            a->tx = cos(ang) * r + cx;
            a->ty = sin(ang) * r * 0.7 + cy;
            if (hypot(a->tx - px, a->ty - py) > reach + 10) {
                break;
            }
            a->tx = a->X;
            a->ty = a->Y;
        }
        a->wait = (int)((60 + rand_intn(&a->rng, sp.pause)) / act);
        a->moving = false;
        return;
    }
    if (!a->startled && hypot(a->tx - hx, a->ty - hy) > (double)leash) {
        a->tx = hx;
        a->ty = hy;
    }
    double mx = a->tx - a->X, my = a->ty - a->Y;
    double ml = hypot(mx, my);
    if (ml < 0.5) {
        a->moving = false;
        if (a->fleeing && d > 0.1) {
            a->HX = -dx / d; // cornered or behind its tree: it watches
            a->HY = -dy / d;
        }
        return;
    }
    double nx = mx / ml * fmin(speed, ml) + a->X, ny = my / ml * fmin(speed, ml) + a->Y;
    if (!okAt(w, nx, ny, sp)) {
        a->tx =
            a->fleeing ? a->X : hx; // turned back by water or shore: head home, or stand if that is toward the walker
        a->ty = a->fleeing ? a->Y : hy;
        a->moving = false;
        return;
    }
    a->dist += speed;
    a->X = nx;
    a->Y = ny;
    a->moving = true;
    a->HX = mx / ml;
    a->HY = my / ml;
}

void game_Actor_Step(GameActor *a, World *w, double px, double py, int still, const GameActorEnv *env) {
    species sp = kinds(a->T.Kind);
    a->turn = game_easeTurn(&a->ex, &a->ey, a->HX, a->HY, a->turn);
    if (sp.burrow) {
        double calm = fmax(0.3, 1 - (double)still / 600);
        bool weather = env != NULL && (env->Night > 0.6 || env->Rain > 0.5);
        a->hiding = weather || hypot(a->X - px, a->Y - py) < sp.shy * calm; // sit still nearby and it comes back up
        return;
    }
    double x0 = a->X, y0 = a->Y;
    actorMove(a, w, px, py, still, env, sp);
    double x = a->X, y = a->Y;
    if (apart(a, env, &x, &y) && okAt(w, x, y, sp)) {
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
}

static int byHome(const void *p, const void *q) {
    const GameActor *a = ((GameActor *const *)p)[0], *b = ((GameActor *const *)q)[0];
    return a->T.WY != b->T.WY ? (a->T.WY > b->T.WY) - (a->T.WY < b->T.WY) : (a->T.WX > b->T.WX) - (a->T.WX < b->T.WX);
}

// actorsStep moves every animal one tick; each sees the others as they were, so the order they come in cannot matter.
void game_actorsStep(GameActor *const *all, int n, World *w, double px, double py, int still, double night,
                     double rain) {
    GameActor **as = xcalloc((size_t)(n ? n : 1), sizeof *as);
    memcpy(as, all, (size_t)n * sizeof *as);
    qsort(as, (size_t)n, sizeof *as, byHome); // pushes add up in a fixed order, whatever order the map gave
    GameActorSeen *seen = xcalloc((size_t)(n ? n : 1), sizeof *seen);
    for (int i = 0; i < n; i++) {
        const GameActor *a = as[i];
        seen[i] =
            (GameActorSeen){a->X, a->Y, a->HX, a->HY, a->leadX, a->leadY, a->slot, a->fleeing, kinds(a->T.Kind).burrow};
    }
    for (int i = 0; i < n; i++) {
        GameActorEnv env = {night, rain, seen, n, i};
        game_Actor_Step(as[i], w, px, py, still, &env);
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
        return ((int)(a->dist / 6) % 2) ? "idle" : "hop";
    case world_Heron:
        return ((int)(a->dist / 5) % 2) ? "idle" : "step";
    case world_Squirrel:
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
    if (map_get(&g->actors, &k) != NULL || (slot > 0 && !okAt(g->World, t.WX, t.WY, kinds(t.Kind)))) {
        return;
    }
    GameActor *a = game_newActor(t);
    a->leadX = lead.x;
    a->leadY = lead.y;
    a->slot = slot;
    double best =
        70; // ponytail: only trees in the squirrel's own chunk count; search neighbours if squirrels ignore near trees
    for (int i = 0; kinds(t.Kind).how == fleeTree && i < ch->things.len; i++) {
        WorldThing c = ch->things.data[i];
        double cd = hypot((double)(c.WX - t.WX), (double)(c.WY - t.WY));
        if ((c.Kind == world_Broadleaf || c.Kind == world_Conifer) && cd < best) {
            best = cd;
            a->hasCover = true;
            a->coverX = c.WX;
            a->coverY = c.WY;
        }
    }
    GameActor **slotp = map_put(&g->actors, &k, NULL);
    slotp[0] = a;
}

// updateActors wakes animals near the walker and drops those far away.
void game_Game_updateActors(Game *g) {
    double px = g->Player.X, py = g->Player.Y;
    int r = actorRadius;
    static const int off[3][2] = {{9, 5}, {-8, 6}, {3, -9}};
    for (int cy = game_floorDiv((int)py - r, game_CS); cy <= game_floorDiv((int)py + r, game_CS); cy++) {
        for (int cx = game_floorDiv((int)px - r, game_CS); cx <= game_floorDiv((int)px + r, game_CS); cx++) {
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
                int n = (int)(art_Hash(t.Var, 3, 0) % (uint64_t)(kinds(t.Kind).herd + 1));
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
            f->life = 600;
            g->flock = f;
        }
        return;
    }
    GameFlock *f = g->flock;
    f->X = f->X + f->VX;
    f->Y = f->Y + f->VY;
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
        species sp = kinds(a->T.Kind); // the same distance it starts its approach from
        if (sp.friendly && a->moving && g->still > 300 &&
            hypot(a->X - g->Player.X, a->Y - g->Player.Y) < sp.shy + sp.bolt + 60) {
            return true;
        }
    }
    return false;
}
