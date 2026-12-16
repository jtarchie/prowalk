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
    game_Game_settleCamera(g);
    return g;
}

void game_Game_free(Game *g) {
    if (!g) {
        return;
    }
    image_free(g->dreamLast);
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
    vec_free(&g->ptr.path);
    game_Dog_free(g->dog);
    game_look_free(g->look);
    free(g->boat);
    vec_free(&g->prints);
    vec_free(&g->splashes);
    vec_free(&g->Steps);
    vec_free(&g->Calls);
    vec_free(&g->ds);
    vec_free(&g->cloudField);
    free(g->view.rows);
    vec_free(&g->view.hits);
    vec_free(&g->lights);
    vec_free(&g->cols);
    free(g);
}

// spin swings the camera between quarter views; while it turns the world holds still, so input waits too.
static bool spin(Game *g, int turn) {
    if (g->spinT == 0 && turn != 0) {
        g->spinDir = turn > 0 ? 1 : -1;
        g->spinT = g->Calm ? 1 : game_spinTicks;
        g->spinWarm = true;
    }
    if (g->spinT == 0) {
        return false;
    }
    g->spinT--;
    double from = (double)g->View * M_PI / 2, u = 1 - (double)g->spinT / game_spinTicks;
    g->yaw = from + (double)g->spinDir * u * u * (3 - 2 * u) * M_PI / 2; // eased: quick through the middle
    if (g->spinT == 0) {
        g->View = (g->View + g->spinDir + 4) % 4;
        g->yaw = (double)g->View * M_PI / 2; // exactly 0 back home, so the original view's fast path returns
    }
    return true;
}

void game_Game_Update(Game *g, GameInput in) {
    vec_clear(&g->Steps);
    vec_clear(&g->Calls);
    if (g->spinT > 0 || in.Turn != 0) { // the world holds still while the view turns: these presses wait for it
        g->spinSit |= in.Sit, g->spinWander |= in.ToggleWander, g->spinLook |= in.Look;
        in.Sit = in.ToggleWander = in.Look = false;
    } else {
        in.Sit |= g->spinSit, in.ToggleWander |= g->spinWander, in.Look |= g->spinLook;
        g->spinSit = g->spinWander = g->spinLook = false;
    }
    if (in.Turn || in.Sit || in.Look || in.Down || in.CycleTime || in.NextWeather) {
        g->idle = 0; // any choice the player makes is play, not just walking
    }
    game_Game_look(g, &in);
    if (in.CycleTime) { // before the turn's early return, so a press during a turn still lands
        double s = g->Sky->Speed;
        g->Sky->Speed = s == 1 ? 20 : s == 20 ? 100 : s == 100 ? 1 : 0; // Go's map lookup: a missing key is 0
    }
    if (in.NextWeather) {
        game_Sky_Pick(g->Sky);
    }
    if (spin(g, in.Turn)) {
        game_Game_settleCamera(g); // the walker's row on screen changes as the world turns under it
        return;
    }
    if (g->yaw != 0) { // keys say where on screen; the world turns under a turned camera
        double c = cos(g->yaw), s = sin(g->yaw), dx = in.DX;
        in.DX = c * dx - s * in.DY;
        in.DY = s * dx + c * in.DY;
    }
    g->Tick++;
    game_Game_usePointer(g, &in);
    game_Player_easeSlide(&g->Player);
    game_Player_easeTurn(&g->Player);
    if (g->Player.Rowing) {
        g->boat->turn = g->Player.turn; // the boat points where its rower does
    }
    game_Sky_Update(g->Sky);
    bool manual = hypot(in.DX, in.DY) > 0.01;
    if (in.ToggleWander) {
        g->Wandering = !g->Wandering;
        g->idle = 0;
        if (g->Wandering && g->Player.Sitting) {
            game_Game_stand(g); // a chosen rest has no end of its own: auto on means walk on
        }
    } else if (manual) {
        g->Wandering = false;
        g->idle = 0;
    } else {
        g->idle++;
        if (g->idle > idleToWander && !game_Game_animalComing(g) &&
            !((g->Player.Rowing || g->Player.Sitting) && g->chose)) {
            g->Wandering = true;
        }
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
    } else {
        game_Game_updateRest(g, in, manual);
        double dx = in.DX, dy = in.DY;
        bool run = in.Run;
        g->Player.hurry = in.Hurry;
        if (g->Wandering && !manual) {
            game_Wander_tick(&g->Wander, g->World, &g->Player);
            dx = cos(g->Wander.Heading);
            dy = sin(g->Wander.Heading);
            if (g->Wander.Stalled) {
                // a dock across water too deep to wade pinned us: forget it for a while
                g->dockCool = game_boatAgain;
                g->Wander.Stalled = false;
            }
            double tx, ty;
            if (game_Game_wanderToDock(g, &tx, &ty)) {
                dx = tx;
                dy = ty;
            }
            run = false;
        }
        if (manual && !g->Player.Sitting && !game_Game_bridgePull(g, &dx, &dy) && !g->ptr.routed) {
            game_Game_detour(g, &dx, &dy);
        } else if (!manual) {
            g->pull = 0; // let go of the keys or the goal, and the bridge is forgotten
        }
        if (g->Player.Sitting) {
            dx = 0;
            dy = 0;
        }
        double before = g->Player.dist;
        g->Player.yaw = g->yaw;
        game_Player_Step(&g->Player, g->World, dx, dy, run);
        game_Game_footstep(g, before);
        game_Game_walkerPrints(g, before);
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
        g->wood = th.Wood;
        g->dry = th.Dry;
        double here = world_World_Surface(g->World, g->Player.X, g->Player.Y), rise = 0;
        for (int k = 0; k < 8 && g->dry > 0.3; k++) {
            double a = k * M_PI / 4;
            rise =
                fmax(rise, world_World_Surface(g->World, g->Player.X + cos(a) * 40, g->Player.Y + sin(a) * 40) - here);
        }
        g->wall = g->dry * fmax(0, fmin(1, (rise - 25) / 40)); // a canyon wall, not a slope
        game_Game_prunePrints(g, 0);
    }
    game_Game_updateWet(g);
    game_Game_updateView(g);
    game_Chunks_Evict(g->Chunks);
    game_Game_updateCharacters(g);
    game_Game_updateFlock(g);
    game_Game_moments(g);
    game_Game_dream(g);
    // soft camera: trails the walker so motion feels unhurried
    g->camX = (g->Player.X - g->camX) * 0.08 + g->camX;
    g->camY = (g->Player.Y - g->camY) * 0.08 + g->camY;
    g->camZ = (world_World_Surface(g->World, g->Player.X, g->Player.Y) - g->camZ) * 0.04 + g->camZ;
    game_Game_settleCamera(g);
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
    if (th.Dry > 0.5) {
        return th.High > 0.5 ? "canyon country" : "red rock";
    }
    if (th.High > 0.5) {
        return "highlands";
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

// say shows a brief card, for things worth a word: the dog going home, a toggle key.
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
    if (g->Player.Sitting && !g->Player.Rowing) {
        return g->Up ? "L  look down" : "L  look up";
    }
    if (g->Player.Rowing) {
        double ux, uy;
        return game_Game_shoreBeside(g, &ux, &uy) ? "E  step ashore" : "";
    }
    if (game_Game_reachableBoat(g, NULL)) {
        return "E  take the rowboat";
    }
    if (game_Game_greeting(g)) {
        return "E  walk with the dog";
    }
    if (game_Game_homeDog(g, NULL)) {
        return "E  invite the dog along";
    }
    if (game_Game_nearestSeat(g, 24, NULL) && !g->Player.Wading) {
        return "E  sit and rest";
    }
    return "";
}

int game_Game_Sign(Game *g, const char *lines[2]) {
    static const char *const way[8] = {"south", "south-east", "east", "north-east",
                                       "north", "north-west", "west", "south-west"};
    const GamePlayer *p = &g->Player;
    WorldLandmark l = world_World_Landmark(g->World, floor_div((int)p->X, world_LmW), floor_div((int)p->Y, world_LmH));
    if (world_LKind_Name(l.Kind)[0] == 0 || p->Sitting || p->Rowing || // a cairn is only a junction: it has no post
        hypot(l.X + world_SignDX - p->X, l.Y + world_SignDY - p->Y) > game_signReach) {
        return 0;
    }
    WorldLandmark to[2];
    int n = world_World_SignTo(g->World, &l, to);
    for (int i = 0; i < n; i++) {
        // north is up the screen, so the words turn with the view and always agree with the boards
        int t = game_Game_viewTurn(g, world_TurnTo(to[i].X - l.X, to[i].Y - l.Y));
        snprintf(g->sign[i], sizeof g->sign[i], "%s  %s", world_LKind_Name(to[i].Kind), way[(t + 2) / 4 % 8]);
        lines[i] = g->sign[i];
    }
    return n;
}
