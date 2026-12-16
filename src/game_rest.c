#include "game_internal.h"

#include <stdio.h>

enum {
    restBoost = 8,             // time runs this much faster while sitting
    wanderAgain = 5 * 60 * 60, // and how long before it will sit again, so it walks on
};

static bool isSeat(const WorldThing *t) { return world_Thing_Seat(t); }

// nearestSeat finds a bench or stone within r of the walker among baked chunks.
bool game_Game_nearestSeat(Game *g, double r, WorldThing *t) { return game_Game_nearest(g, r, isSeat, t); }

// nearest finds the closest baked thing within r of the walker that matches ok.
bool game_Game_nearest(Game *g, double r, bool (*ok)(const WorldThing *t), WorldThing *out) {
    const GamePlayer *p = &g->Player;
    WorldThing best = {0};
    double bd = r;
    for (int cy = floor_div((int)(p->Y - r), game_CS); cy <= floor_div((int)(p->Y + r), game_CS); cy++) {
        for (int cx = floor_div((int)(p->X - r), game_CS); cx <= floor_div((int)(p->X + r), game_CS); cx++) {
            const gameChunk *ch = game_Chunks_peek(g->Chunks, cx, cy);
            if (ch == NULL) {
                continue;
            }
            for (int i = 0; i < ch->things.len; i++) {
                const WorldThing *t = &ch->things.data[i];
                double d = hypot((double)t->WX - p->X, (double)t->WY - p->Y);
                if (ok(t) && d < bd) {
                    best = *t;
                    bd = d;
                }
            }
        }
    }
    if (out) {
        out[0] = best;
    }
    return bd < r;
}

// acrossLog is which way the walker faces sitting across a trunk: of the two sides, the one nearer the camera.
static int acrossLog(int turn) {
    int a = (turn + art_Turns / 4) % art_Turns, b = (turn + art_Turns * 3 / 4) % art_Turns;
    int da = imin(a, art_Turns - a), db = imin(b, art_Turns - b);
    return da <= db ? a : b;
}

// restLonger is how many rests' worth the idle walker sits here: longer at a view or a rare place, and in low sun.
static int restLonger(Game *g) {
    const GamePlayer *p = &g->Player;
    WorldLandmark l = world_World_Landmark(g->World, floor_div((int)p->X, world_LmW), floor_div((int)p->Y, world_LmH));
    bool fine = (l.Kind == world_LBench || l.Kind >= world_LRuin) &&
                fmin(hypot(l.X - p->X, l.Y - p->Y), hypot(l.FX - p->X, l.FY - p->Y)) < 80;
    double sa, sz;
    game_Sky_Sun(g->Sky, &sa, &sz);
    const gameWeather *n = &g->Sky->Now;
    bool golden = sa > -2 * M_PI / 180 && sa < 15 * M_PI / 180 && n->Cloud < 0.5 && n->Rain < 0.05;
    return fine || golden ? 2 : 1; // at most twice a rest, or the walk reads as idling
}

// sit settles onto a nearby seat, or the grass where the walker stands.
void game_Game_sit(Game *g) {
    GamePlayer *p = &g->Player;
    p->Sitting = true;
    p->Lift = 0;
    p->Moving = false;
    p->Seat = -1;
    WorldThing t;
    if (game_Game_nearestSeat(g, 24, &t)) {
        // on the seat's own spot: the walker is drawn after it in the same row, so in front from every side
        double x = (double)t.WX, y = (double)t.WY;
        int turn;
        game_Game_heard(g,
                        t.Kind == world_Bench       ? sound_Creak
                        : t.Kind == world_HollowLog ? sound_Knock
                                                    : sound_Rustle,
                        x, y);
        switch (t.Kind) {
        case world_Bench:
            p->Lift = 4;
            world_Thing_Model(&t, &turn);
            p->Seat = turn;
            break;
        case world_HollowLog:
            p->Lift = 6;
            world_Thing_Model(&t, &turn);
            p->Seat = acrossLog(turn);
            break;
        default:
            y += 4; // lean against stones rather than perch on them
        }
        game_Player_settle(p, x, y);
    } else {
        game_Game_heard(g, sound_Rustle, p->X, p->Y);
    }
}

void game_Game_stand(Game *g) {
    g->Player.Sitting = false;
    g->Player.Lift = 0;
    g->rest = 0;
    g->chose = false;
}

// updateRest handles sitting: the E key, the idle walker pausing at seats, and time hurrying while at rest.
void game_Game_updateRest(Game *g, GameInput in, bool manual) {
    GamePlayer *p = &g->Player;
    if (g->restCool > 0) {
        g->restCool--;
    }
    if (in.Sit && !p->Sitting && game_Game_invite(g)) {
        return; // E beside a dozing dog invites it along instead of sitting
    }
    if ((in.Sit && p->Sitting) || (manual && p->Sitting)) {
        game_Game_stand(g);
    } else if (in.Sit && p->Wading) {
        // nowhere to sit in the water
    } else if (in.Sit) {
        game_Game_sit(g);
        g->Wandering = false;
        g->chose = true;
    } else if (g->Wandering && !p->Sitting && g->restCool == 0) {
        if (game_Game_nearestSeat(g, 16, NULL)) {
            game_Game_sit(g);
            g->rest = game_wanderRest * restLonger(g);
            game_Game_lookIdle(g);
        }
    } else if (g->rest == 1) {
        g->rest = 0;
        game_Game_stand(g);
        g->restCool = wanderAgain;
    } else if (g->rest > 1) {
        g->rest--;
    }
    double boost = 1.0;
    if (p->Sitting && g->chose && !g->Up && !g->Calm) { // the sky is watched at the day's own pace
        boost = restBoost; // only a rest the player chose hurries time; the idle walker's pauses keep the day steady
    }
    if (p->Sitting) {
        g->still++; // sitting calms animals faster than standing
    }
    g->Sky->Boost = (boost - g->Sky->Boost) * 0.01 + g->Sky->Boost;
}

// footstep reports the ground under a foot each time a foot lands (every other walk frame), for the sound engine.
void game_Game_footstep(Game *g, double before) {
    const GamePlayer *p = &g->Player;
    if (!p->Moving || floor(p->dist / 18) == floor(before / 18)) {
        return;
    }
    SoundGround gr = sound_Grass;
    ArtSample s = world_World_AtF(g->World, p->X, p->Y, NULL);
    int bridge = world_World_BridgeAt(g->World, p->X, p->Y);
    bool puddle = bridge < 0 && !p->Wading && game_Game_inPuddle(g, p->X, p->Y);
    if (bridge >= 0) {
        gr = bridge == world_BPlank ? sound_Plank : sound_Stone; // a deck sounds of what it is made of
    } else if (p->Wading || puddle) {
        if (puddle) {
            vec_push(&g->splashes, ((gameSplash){p->X, p->Y, g->Tick}));
        }
        return; // wading is silent: a splash every step was more noise than water
    } else if (s.Kind == art_KSnow) {
        gr = sound_Crunch; // a path under snow still crunches
    } else if (s.Kind == art_KIce || s.Kind == art_KRock || s.Kind == art_KSlick) {
        gr = sound_Stone; // hard ground clacks
    } else if (world_World_PathDist(g->World, p->X, p->Y) < world_World_PathWidth(g->World, p->X, p->Y) + 1) {
        gr = sound_Path;
    } else if (s.Kind == art_KSand || s.Kind == art_KRedSand) {
        gr = sound_Sand;
    }
    vec_push(&g->Steps, gr);
}

// heard queues a sound from a spot in the world, panned by where it lies and fainter with distance; silent past 400 px.
void game_Game_heard(Game *g, uint8_t kind, double x, double y) {
    double dx = x - g->Player.X, d = hypot(dx, y - g->Player.Y);
    if (d < 400) {
        vec_push(&g->Calls, ((SoundCall){kind, fmin(1, fmax(0, 0.5 + dx / 400)), 1 - d / 400}));
    }
}

// Audio is the world as the sound engine hears it.
SoundParams game_Game_Audio(Game *g) {
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    if (g->Tick % 10 == 0) {
        g->falls = 0;
        g->fallsPan = 0;
        g->fire = 0;
        if (night > 0.1) {
            g->fire = game_Game_nearFire(g);
        }
        double dx;
        bool ok;
        double d = game_Game_nearFalls(g, &dx, &ok);
        if (ok) {
            g->falls = pow(1 - d / 300, 2);
            g->fallsPan = fmax(-1, fmin(1, dx / 150));
        }
    }
    double sn = game_Game_snowing(g), owlPan = 0.5;
    bool owl = game_Game_owlHeard(g, &owlPan);
    return (SoundParams){
        .Wind = fmin(1, game_Sky_Wind(g->Sky) / 2),
        .Rain = g->Sky->Now.Rain - sn,
        .Night = night,
        .Snow = sn,
        .Falls = g->falls,
        .FallsPan = g->fallsPan,
        .Fire = g->fire,
        .Cold = g->cold,
        .Wood = g->wood,
        .Wall = g->wall,
        .Fog = fmin(1, g->Sky->Now.Fog),
        .Dream = g->dream,
        .Dawn = fmax(0, 1 - fabs(game_Sky_TimeOfDay(g->Sky) - 0.175) / 0.035), // sunrise is 0.17
        .Place = art_Hash(g->World->Seed + 95, floor_div((int)g->Player.X, 200), floor_div((int)g->Player.Y, 200)),
        .Owl = owl,
        .OwlPan = owlPan};
}

// prominence is how far the walker stands above the land around them; high means a view worth widening for.
static double prominence(Game *g) {
    const GamePlayer *p = &g->Player;
    double here = world_World_Surface(g->World, p->X, p->Y), sum = 0.0;
    for (int i = 0; i < 8; i++) {
        double a = (double)i * M_PI / 4;
        sum += world_World_Surface(g->World, cos(a) * 140 + p->X, sin(a) * 110 + p->Y);
    }
    return here - sum / 8;
}

// updateView widens the view on hilltops and while resting; a zoom is a big change on screen, so it needs a smoothed
// reading, a wish that lasts a few seconds, and a long hold after each switch, or rolling hills make it pump.
void game_Game_updateView(Game *g) {
    if (g->Up || g->tilt > 0) {
        return; // a zoom would swap the picture in the middle of the sky
    }
    g->viewHold++;
    if (g->Tick % 15 != 0) {
        return;
    }
    g->prom = (prominence(g) - g->prom) * 0.1 + g->prom;
    bool want = g->Wide;
    if ((g->Player.Sitting && g->chose) || g->Player.Rowing || g->prom > 12) {
        want = true; // a hilltop, out on the water, or a rest you chose (the idle walker's pauses don't zoom)
    } else if (g->prom < 4) {
        want = false;
    }
    if (want == g->Wide) {
        g->viewWant = 0;
        return;
    }
    // sitting down zooms promptly; hills must persuade for 6 s and wait 30 s after the last switch, so it rarely pumps
    bool sat = g->Player.Sitting && g->chose;
    g->viewWant += 15;
    if ((sat && g->viewHold >= 300) || (g->viewWant >= 360 && g->viewHold >= 1800)) {
        g->Wide = want;
        g->viewWant = 0;
        g->viewHold = 0;
    }
}
