#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

enum { actorRadius = 420 }; // animals farther than this forget everything and reset to their home cell

// isAnimal is asked by the bakers on their own threads, so it must not reach the script.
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

// actorsStep moves these animals one tick, by scripts/animals.lua; with no working script they stand where they are.
void game_actorsStep(GameActor *const *all, int n, World *w, double px, double py, int still, double night,
                     double rain) {
    GameActor **as = inOrder(all, n);
    GamePlayer p = {.X = px, .Y = py};
    gameTick t = {.w = w, .p = &p, .still = still, .night = night, .rain = rain, .actors = as, .n = n, .animals = true};
    game_Script_tick(&t);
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
    if (map_get(&g->actors, &k) != NULL || (slot > 0 && !game_Script_canStand(g->World, t.Kind, t.WX, t.WY))) {
        return;
    }
    GameActor *a = game_newActor(t);
    a->leadX = lead.x;
    a->leadY = lead.y;
    a->slot = slot;
    double best =
        70; // ponytail: only trees in the squirrel's own chunk count; search neighbours if squirrels ignore near trees
    for (int i = 0; game_Script_species(t.Kind).tree && i < ch->things.len; i++) {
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

// updateCharacters wakes animals near the walker, drops those far away, and gives every character its tick.
void game_Game_updateCharacters(Game *g) {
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
                int n = (int)(art_Hash(t.Var, 3, 0) % (uint64_t)(game_Script_species(t.Kind).herd + 1));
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
    GameActor **as = inOrder(live.data, live.len);
    gameTick t = {.w = g->World,
                  .g = g,
                  .p = &g->Player,
                  .still = g->still,
                  .night = night,
                  .rain = g->Sky->Now.Rain,
                  .actors = as,
                  .n = live.len,
                  .animals = true};
    if (game_Game_dogBefore(g)) {
        t.dog = g->dog;
    }
    if (g->Wandering && !g->Player.Rowing) {
        // the wanderer plans its next step now, in the same call; game_Game_Update checks the plan still holds
        g->wanderWas = g->Wander;
        g->wanderX = px, g->wanderY = py, g->wanderSat = g->Player.Sitting;
        g->wanderAhead = true;
        t.wander = &g->Wander;
    }
    game_Script_tick(&t);
    if (t.dogGone) {
        game_Game_dropDog(g);
    }
    free(as);
    vec_free(&live);
    for (int i = 0; i < gone.len; i++) {
        free(((GameActor **)map_get(&g->actors, &gone.data[i]))[0]);
        map_del(&g->actors, &gone.data[i]);
    }
    vec_free(&gone);
    const char *err = game_Script_Error();
    if (err[0] != 0 && g->noteT <= 0) {
        game_Game_say(g, err); // the card is where someone editing a script is looking
    }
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
            f->life = game_flockLife;
            f->Z = world_World_Surface(g->World, f->X, f->Y) + 60; // drawn once before its first tick sets it
            g->flock = f;
        }
        return;
    }
    GameFlock *f = g->flock;
    f->X = f->X + f->VX;
    f->Y = f->Y + f->VY;
    int age = game_flockLife - f->life;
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
        gameSpecies sp = game_Script_species(a->T.Kind); // the same distance it starts its approach from
        if (sp.friendly && a->moving && g->still > 300 &&
            hypot(a->X - g->Player.X, a->Y - g->Player.Y) < sp.shy + sp.bolt + 60) {
            return true;
        }
    }
    return false;
}
