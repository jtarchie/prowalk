#include "game_internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { idleToWander = 45 * 60 }; // long enough for shy animals to come close before the walker sets off

Game *game_New(uint64_t seed) {
    art_init();
    World *w = world_New(seed);
    Game *g = xcalloc(1, sizeof *g);
    g->viewHold = 600;
    g->World = w;
    g->Chunks = game_NewChunks(w);
    g->Wandering = true;
    g->sprites = game_newSpriteCache();
    g->Sky = game_NewSky(seed);
    map_init(&g->actors, sizeof(gameKey), sizeof(GameActor *));
    world_World_Spawn(w, &g->Player.X, &g->Player.Y);
    g->Player.Facing = 1;
    g->camX = g->Player.X;
    g->camY = g->Player.Y;
    g->camZ = world_World_Surface(w, g->Player.X, g->Player.Y);
    return g;
}

void game_Game_free(Game *g) {
    if (!g) {
        return;
    }
    game_Chunks_free(g->Chunks);
    world_World_free(g->World);
    game_spriteCache_free(g->sprites);
    free(g->Sky);
    for (size_t i = 0; i < g->actors.cap; i++) {
        if (map_used(&g->actors, i)) {
            free(((GameActor **)map_val(&g->actors, i))[0]);
        }
    }
    map_free(&g->actors);
    free(g->flock);
    vec_free(&g->route);
    game_Dog_free(g->dog);
    free(g->boat);
    vec_free(&g->prints);
    vec_free(&g->splashes);
    vec_free(&g->Steps);
    vec_free(&g->ds);
    vec_free(&g->cloudField);
    free(g->view.rows);
    vec_free(&g->view.hits);
    vec_free(&g->lights);
    vec_free(&g->cols);
    for (int i = 0; i < 3; i++) {
        art_Sprite_free(g->rowboats[i]);
    }
    free(g);
}

void game_Game_Update(Game *g, GameInput in) {
    g->Tick++;
    vec_clear(&g->Steps);
    game_Game_usePointer(g, &in);
    game_Player_easeSlide(&g->Player);
    if (in.CycleTime) {
        double s = g->Sky->Speed;
        g->Sky->Speed = s == 1 ? 20 : s == 20 ? 100 : s == 100 ? 1 : 0; // Go's map lookup: a missing key is 0
    }
    if (in.NextWeather) {
        game_Sky_Next(g->Sky);
    }
    game_Sky_Update(g->Sky);
    bool manual = hypot(in.DX, in.DY) > 0.01;
    if (in.ToggleWander) {
        g->Wandering = !g->Wandering;
        g->idle = 0;
    } else if (manual) {
        g->Wandering = false;
        g->idle = 0;
    } else {
        g->idle++;
        if (g->idle > idleToWander && !game_Game_animalComing(g)) {
            g->Wandering = true;
        }
    }
    if (g->ladderCool > 0) {
        g->ladderCool--;
    }
    if (g->dockCool > 0) {
        g->dockCool--;
    }
    if (g->noteT > 0) {
        g->noteT--;
    }
    if (game_Game_updateBoat(g, in)) {
        in.Sit = false; // E was spent stepping into the boat
    }
    if (g->Player.Rowing) {
        double dx = in.DX, dy = in.DY;
        if (g->Wandering && !manual) {
            // the idle walker rows a steady course, easing toward its journey, until a shore takes it
            g->rowDir = remainder(g->Wander.Journey - g->rowDir, 2 * M_PI) * 0.002 + g->rowDir;
            dx = cos(g->rowDir);
            dy = sin(g->rowDir);
        }
        game_Game_row(g, dx, dy);
    } else if (g->Player.Climbing) {
        double dy = in.DY;
        if (g->Wandering && !manual) {
            dy = -g->climbDir;
        }
        game_Game_climb(g, dy);
    } else {
        game_Game_updateRest(g, in, manual);
        double dx = in.DX, dy = in.DY;
        bool run = in.Run;
        g->Player.hurry = in.Hurry;
        if (g->Wandering && !manual) {
            game_Wander_Dir(&g->Wander, g->World, &g->Player, &dx, &dy);
            if (g->Wander.Stalled) {
                // a dock or ladder across water too deep to wade pinned us: forget them for a while
                g->dockCool = game_boatAgain;
                g->ladderCool = game_ladderAgain;
                g->Wander.Stalled = false;
            }
            double tx, ty;
            if (game_Game_wanderToDock(g, &tx, &ty)) {
                dx = tx;
                dy = ty;
            }
            if (game_Game_wanderToLadder(g, &tx, &ty)) {
                dx = tx;
                dy = ty;
            }
            run = false;
        }
        if (manual && !g->Player.Sitting) {
            game_Game_detour(g, &dx, &dy);
        }
        if (g->Player.Sitting) {
            dx = 0;
            dy = 0;
        }
        if (!game_Game_tryLadder(g, dx, dy)) {
            double before = g->Player.dist;
            game_Player_Step(&g->Player, g->World, dx, dy, run);
            game_Game_footstep(g, before);
            game_Game_walkerPrints(g, before);
        }
    }
    if (g->Player.Moving) {
        g->still = 0;
    } else {
        g->still++;
    }
    if (g->Tick % 15 == 0) {
        WorldTheme th;
        world_World_AtF(g->World, g->Player.X, g->Player.Y, &th);
        g->cold = th.Cold;
        game_Game_prunePrints(g, 0);
    }
    game_Game_updateWet(g);
    game_Game_updateView(g);
    game_Chunks_Evict(g->Chunks);
    game_Game_updateActors(g);
    game_Game_updateDog(g);
    game_Game_updateFlock(g);
    // soft camera: trails the walker so motion feels unhurried
    g->camX = (g->Player.X - g->camX) * 0.08 + g->camX;
    g->camY = (g->Player.Y - g->camY) * 0.08 + g->camY;
    g->camZ = (world_World_Surface(g->World, g->Player.X, g->Player.Y) - g->camZ) * 0.04 + g->camZ;
}

// Status is the one-glance info card text; plain ASCII because the card font has nothing else.
const char *game_Game_Status(Game *g) {
    int h, m;
    game_Sky_Clock(g->Sky, &h, &m);
    const char *mode = "walking";
    if (g->Player.Sitting) {
        mode = "resting";
    } else if (g->Wandering) {
        mode = "wandering";
    }
    snprintf(g->status, sizeof g->status,
             "day %d  %02d:%02d  %s\n%s, %s\nwind %.1f  time %.0fx\nseed %" PRIu64 "  at %.0f, %.0f",
             (int)g->Sky->Day + 1, h, m, game_weathers[g->Sky->Target].Name, game_Game_Region(g), mode,
             game_Sky_Wind(g->Sky), g->Sky->Speed * g->Sky->Boost, g->World->Seed, g->Player.X, g->Player.Y);
    return g->status;
}

// Region names the strongest theme underfoot; standing on snow always reads as the snowy uplands.
const char *game_Game_Region(Game *g) {
    WorldTheme th;
    ArtSample s = world_World_AtF(g->World, g->Player.X, g->Player.Y, &th);
    if (s.Kind == art_KSnow || s.Kind == art_KIce) {
        return "snowy uplands";
    }
    const char *name = "meadow";
    double best = 0.5;
    const struct {
        const char *n;
        double v;
    } cs[4] = {
        {"golden hills", th.Gold}, {"woodland", th.Wood}, {"autumn woods", th.Autumn}, {"snowy uplands", th.Cold}};
    for (int i = 0; i < 4; i++) {
        if (cs[i].v > best) {
            name = cs[i].n;
            best = cs[i].v;
        }
    }
    return name;
}

// say shows a brief card, for things worth a word: the dog going home.
void game_Game_say(Game *g, const char *s) {
    snprintf(g->note, sizeof g->note, "%s", s);
    g->noteT = 4 * 60;
}

// Note is the brief card's text while it shows, or "".
const char *game_Game_Note(Game *g) {
    if (g->noteT <= 0) {
        return "";
    }
    return g->note;
}

// Prompt is the hint for what E would do right here, or "" when nothing.
const char *game_Game_Prompt(Game *g) {
    const char *pr = game_Game_pointerPrompt(g);
    if (pr[0] != 0) {
        return pr;
    }
    if (g->Player.Sitting || g->Player.Rowing) {
        return "";
    }
    if (game_Game_reachableBoat(g, NULL)) {
        return "E  take the rowboat";
    }
    if (game_Game_homeDog(g, NULL)) {
        return "E  invite the dog along";
    }
    if (game_Game_nearestSeat(g, 24, NULL) && !g->Player.Wading) {
        return "E  sit and rest";
    }
    return "";
}
