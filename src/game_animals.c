#include "game_internal.h"

#include <stdlib.h>

enum {
    actorRadius = 420, // animals farther than this forget everything and reset to their home cell
    leash = 150,
};

typedef struct {
    double shy, speed, stroll;
    bool water;
    bool wade;   // lives in the shallows, neither on land nor out deep
    bool burrow; // stays by its hole and ducks into it instead of running
    bool friendly;
    bool ok;
} species;

static species kinds(WorldKind k) {
    switch (k) {
    case world_Deer:
        return (species){.shy = 90, .speed = 0.9, .stroll = 0.3, .friendly = true, .ok = true};
    case world_Rabbit:
        return (species){.shy = 60, .speed = 1.1, .stroll = 0.35, .friendly = true, .ok = true};
    case world_Fox:
        return (species){.shy = 80, .speed = 1.0, .stroll = 0.4, .ok = true};
    case world_Duck:
        return (species){.shy = 50, .speed = 0.5, .stroll = 0.15, .water = true, .ok = true};
    case world_Goat:
        return (species){.shy = 75, .speed = 1.0, .stroll = 0.3, .ok = true};
    case world_Marmot:
        return (species){.shy = 55, .burrow = true, .ok = true};
    case world_Heron:
        return (species){.shy = 60, .speed = 0.5, .stroll = 0.1, .wade = true, .ok = true};
    case world_Squirrel:
        return (species){.shy = 70, .speed = 1.5, .stroll = 0.5, .ok = true};
    case world_Hare:
        return (species){.shy = 35, .speed = 1.6, .stroll = 0.3, .ok = true};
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
    a->FacingLeft = t.Flip;
    a->HX = a->ex = t.Flip ? -1 : 1;
    a->turn = t.Flip ? art_Turns * 3 / 4 : art_Turns / 4;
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

// still is how long the walker has been motionless; it softens shyness and lets friendly animals come closer.
void game_Actor_Update(GameActor *a, World *w, double px, double py, int still) {
    species sp = kinds(a->T.Kind);
    a->turn = game_easeTurn(&a->ex, &a->ey, a->HX, a->HY, a->turn);
    double calm = fmax(0.3, 1 - (double)still / 600);
    double shy = sp.shy * calm;
    double dx = a->X - px, dy = a->Y - py;
    double d = hypot(dx, dy);
    double hx = (double)a->T.WX, hy = (double)a->T.WY;
    if (sp.burrow) {
        a->hiding = d < shy; // sit still nearby and it comes back up
        return;
    }
    double speed = sp.stroll;
    if (d < shy && d > 0.1) {
        a->tx = dx / d * 40 + a->X;
        a->ty = dy / d * 40 + a->Y;
        speed = sp.speed;
        a->wait = 0;
    } else if (sp.friendly && still > 300 && d < 160 && d > 34) {
        a->tx = dx / d * 30 + px;
        a->ty = dy / d * 30 + py;
        speed = sp.stroll * 0.7;
    } else if (a->wait > 0) {
        a->wait--;
        a->moving = false;
        return;
    } else if (hypot(a->tx - a->X, a->ty - a->Y) < 2) {
        double r = rand_float64(&a->rng) * 50;
        double ang = rand_float64(&a->rng) * 2 * M_PI;
        a->tx = cos(ang) * r + hx;
        a->ty = sin(ang) * r * 0.7 + hy;
        a->wait = 60 + rand_intn(&a->rng, 240);
        a->moving = false;
        return;
    }
    if (hypot(a->tx - hx, a->ty - hy) > (double)leash) {
        a->tx = hx;
        a->ty = hy;
    }
    double mx = a->tx - a->X, my = a->ty - a->Y;
    double ml = hypot(mx, my);
    if (ml < 0.5) {
        a->moving = false;
        return;
    }
    double nx = mx / ml * speed + a->X, ny = my / ml * speed + a->Y;
    if (!okAt(w, nx, ny, sp)) {
        a->tx = hx; // turned back by water or shore: head home
        a->ty = hy;
        a->moving = false;
        return;
    }
    a->dist += speed;
    a->X = nx;
    a->Y = ny;
    a->moving = true;
    a->HX = mx / ml;
    a->HY = my / ml;
    if (fabs(mx) > 0.2) {
        a->FacingLeft = mx < 0;
    }
}

// Pose is the frame for animals drawn by turn (the fox so far): the same four-beat walk as the named frames.
int game_Actor_Pose(const GameActor *a) {
    static const int cycle[4] = {art_FoxStepA, art_FoxStand, art_FoxStepB, art_FoxStand};
    return a->moving ? cycle[(int)(a->dist / 5) % 4] : art_FoxStand;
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

// updateActors wakes animals near the walker and drops those far away.
void game_Game_updateActors(Game *g) {
    double px = g->Player.X, py = g->Player.Y;
    int r = actorRadius;
    for (int cy = game_floorDiv((int)py - r, game_CS); cy <= game_floorDiv((int)py + r, game_CS); cy++) {
        for (int cx = game_floorDiv((int)px - r, game_CS); cx <= game_floorDiv((int)px + r, game_CS); cx++) {
            const gameChunk *ch = game_Chunks_peek(g->Chunks, cx, cy);
            if (ch == NULL) {
                continue;
            }
            for (int i = 0; i < ch->things.len; i++) {
                WorldThing t = ch->things.data[i];
                if (!game_isAnimal(t.Kind)) {
                    continue;
                }
                gameKey k = {t.WX, t.WY};
                if (map_get(&g->actors, &k) == NULL && hypot((double)t.WX - px, (double)t.WY - py) < (double)r) {
                    GameActor **slot = map_put(&g->actors, &k, NULL);
                    slot[0] = game_newActor(t);
                }
            }
        }
    }
    // each actor moves on its own state alone, so Go's random map order can't change the outcome; deleting first keeps
    // the map stable while iterating
    VEC(gameKey) gone = {0};
    for (size_t i = 0; i < g->actors.cap; i++) {
        if (!map_used(&g->actors, i)) {
            continue;
        }
        GameActor *a = ((GameActor **)map_val(&g->actors, i))[0];
        if (hypot((double)a->T.WX - px, (double)a->T.WY - py) > (double)r + 80) {
            vec_push(&gone, ((const gameKey *)map_key(&g->actors, i))[0]);
            continue;
        }
        game_Actor_Update(a, g->World, px, py, g->still);
    }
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
        if (kinds(a->T.Kind).friendly && a->moving && hypot(a->X - g->Player.X, a->Y - g->Player.Y) < 160 &&
            g->still > 300) {
            return true;
        }
    }
    return false;
}
