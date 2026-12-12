// Hot-path timings to set beside `go test ./game -bench .`; run with `make bench`.
#include "../src/game_internal.h"
#include "test.h"

#include <time.h>
#include <unistd.h>

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// warmGame walks a little so actors and the chunk ring are set up, then lets the background bakers drain.
static Game *warmGame(GameRenderer **r, int w, int h, double day, int weather) {
    Game *g = game_New(7);
    r[0] = game_NewRenderer(w, h);
    for (int i = 0; i < 300; i++) {
        game_Game_Update(g, (GameInput){0});
        game_Game_Draw(g, r[0]);
    }
    g->Sky->Day = day;
    g->Sky->Target = weather;
    g->Sky->Now = game_weathers[weather];
    for (int i = 0; i < 200 && g->Chunks->pending.len > 0; i++) {
        game_Game_Draw(g, r[0]);
        usleep(20000);
    }
    return g;
}

// timeIt runs f for about a second, prints ms per call and says how many calls it made.
static int timeIt(const char *name, Game *g, GameRenderer *r, void (*f)(Game *g, GameRenderer *r)) {
    int n = 0;
    double t0 = now(), t = t0;
    while (t - t0 < 1.0) {
        f(g, r);
        n++;
        t = now();
    }
    printf("%-18s %8.3f ms/op  (%d ops)\n", name, (t - t0) * 1000 / n, n);
    return n;
}

static void draw(Game *g, GameRenderer *r) { game_Game_Draw(g, r); }
// drawTurned holds the camera part way round, where every cell is fetched across memory: a turn's dearest frame.
static void drawTurned(Game *g, GameRenderer *r) {
    g->yaw = M_PI / 6;
    game_Game_Draw(g, r);
}
// drawQuarter rests the camera on a quarter turn, which is how a turned view is played.
static void drawQuarter(Game *g, GameRenderer *r) {
    g->View = 1;
    g->yaw = M_PI / 2;
    game_Game_Draw(g, r);
}
// drawSpin turns the camera round and round, baking ahead and smearing each frame into the next.
static void drawSpin(Game *g, GameRenderer *r) {
    game_Game_Update(g, (GameInput){.Turn = 1});
    game_Game_Draw(g, r);
}
static void update(Game *g, GameRenderer *r) {
    (void)r;
    game_Game_Update(g, (GameInput){0});
}
static void walk(Game *g, GameRenderer *r) {
    game_Game_Update(g, (GameInput){.DX = 1, .DY = 0.3});
    game_Game_Draw(g, r);
}

static void bench(const char *name, int w, int h, double day, int weather, void (*f)(Game *g, GameRenderer *r)) {
    GameRenderer *r;
    Game *g = warmGame(&r, w, h, day, weather);
    int before = g->Chunks->SyncBakes;
    memset(r->stage, 0, sizeof r->stage);
    int n = timeIt(name, g, r, f);
    if (r->stage[game_StTerrain] > 0) {
        printf("   ");
        for (int i = 0; i < game_NStages; i++) {
            printf(" %s %.2f", game_StageNames[i], r->stage[i] * 1000 / n);
        }
        printf("\n");
    }
    if (g->Chunks->SyncBakes != before) {
        printf("%-18s %d sync bakes\n", "", g->Chunks->SyncBakes - before);
    }
    game_Renderer_free(r);
    game_Game_free(g);
}

int main(void) {
    bench("Draw480Day", 480, 270, 0.45, 1, draw);
    bench("Draw480Night", 480, 270, 0.95, 0, draw);
    bench("Draw960NightRain", 960, 540, 0.95, 4, draw);
    // a phone's views: its screen's shape upright and sideways, and the wide step of each
    bench("DrawPhoneUpright", 292, 633, 0.45, 1, draw);
    bench("DrawPhoneSideways", 633, 292, 0.45, 1, draw);
    bench("DrawPhoneWide", 390, 844, 0.45, 1, draw);
    bench("DrawPhoneWideRain", 390, 844, 0.95, 4, draw);
    bench("Draw480Turned", 480, 270, 0.45, 1, drawTurned);
    bench("Draw480Quarter", 480, 270, 0.45, 1, drawQuarter);
    bench("DrawPhoneQuarter", 292, 633, 0.45, 1, drawQuarter);
    bench("Draw480Spin", 480, 270, 0.45, 1, drawSpin);
    bench("DrawPhoneSpin", 292, 633, 0.45, 1, drawSpin);
    bench("Update", 480, 270, 0.45, 1, update);
    bench("Walk", 480, 270, 0.45, 1, walk);
    World *w = world_New(7);
    int i = 0;
    double t0 = now();
    for (; now() - t0 < 1.0; i++) {
        game_chunk_free(game_bake(w, i % 64, i / 64));
    }
    printf("%-18s %8.3f ms/op  (%d ops)\n", "Bake", (now() - t0) * 1000 / i, i);
    world_World_free(w);
    return 0;
}
