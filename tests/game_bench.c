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
// drawUp looks up at a cloudy sky and holds the hour there: the tilt up, then the settled view.
static void drawUp(Game *g, GameRenderer *r) {
    double day = g->Sky->Day;
    game_Game_Update(g, (GameInput){.Look = !g->Up});
    g->Sky->Day = day;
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

static int byTime(const void *a, const void *b) {
    double d = *(const double *)a - *(const double *)b;
    return (d > 0) - (d < 0);
}

// report prints the middle, the slow end and the worst of n frame times, and the mean time spent on the land.
static void report(const char *name, const char *how, double *ms, int n, const GameRenderer *r) {
    qsort(ms, (size_t)n, sizeof ms[0], byTime);
    double sum = 0;
    for (int i = 0; i < n; i++) {
        sum += ms[i];
    }
    printf("%-18s %-5s mean %6.3f  p50 %6.3f  p95 %6.3f  worst %6.3f  terrain %6.3f ms\n", name, how, sum / n,
           ms[n / 2], ms[n * 95 / 100], ms[n - 1], r->stage[game_StTerrain] * 1000 / n);
}

// pair draws each frame of one walk twice, by way of the kept land and with all the land painted afresh, so the two
// are timed on the same frames and every frame of one can be checked against the other.
static void pair(const char *name, int w, int h, double day, int weather, const GameInput *ins, int nins, int steps) {
    GameRenderer *r[2];
    Game *g = warmGame(&r[0], w, h, day, weather);
    r[1] = game_NewRenderer(w, h);
    r[1]->fresh = true;
    memset(r[0]->stage, 0, sizeof r[0]->stage);
    double *ms[2] = {malloc(sizeof(double) * (size_t)steps), malloc(sizeof(double) * (size_t)steps)};
    int bad = 0, first = -1;
    for (int i = 0; i < steps; i++) {
        game_Game_Update(g, ins[i * nins / steps]);
        for (int q = 0; q < 2; q++) {
            int k = (i + q) & 1; // take turns going first
            double t0 = now();
            game_Game_Draw(g, r[k]);
            ms[k][i] = (now() - t0) * 1000;
        }
        size_t n = (size_t)w * (size_t)h;
        if (memcmp(r[0]->Img->pix, r[1]->Img->pix, n * 4) != 0 ||
            memcmp(r[0]->depth->Row, r[1]->depth->Row, n * sizeof(int32_t)) != 0) {
            bad++;
            if (first < 0) {
                first = i;
            }
        }
    }
    report(name, "kept", ms[0], steps, r[0]);
    report(name, "fresh", ms[1], steps, r[1]);
    if (bad) {
        printf("%-18s %d of %d frames DIFFER, the first at step %d\n", name, bad, steps, first);
    }
    for (int k = 0; k < 2; k++) {
        free(ms[k]);
        game_Renderer_free(r[k]);
    }
    game_Game_free(g);
}

int main(int argc, char **argv) {
    const GameInput side[] = {{.DX = 1}}, diag[] = {{.DX = 1, .DY = 0.3}}, up[] = {{.DX = 0.2, .DY = -1}},
                    round[] = {{.DX = 1},  {.DY = 1},           {0}, {.DX = -1, .DY = -0.5}, {.DX = 0.3, .DY = -1}, {0},
                               {.DX = -1}, {.DY = 1, .DX = 0.5}};
    pair("PhoneWideSide", 390, 844, 0.45, 1, side, 1, 900);
    pair("PhoneWideDiag", 390, 844, 0.45, 1, diag, 1, 900);
    pair("PhoneWideUp", 390, 844, 0.45, 1, up, 1, 900);
    pair("PhoneWideRound", 390, 844, 0.45, 1, round, 8, 1600);
    pair("PhoneWideDawn", 390, 844, 0.195, 1, round, 8, 1600);
    pair("PhoneWideNightRain", 390, 844, 0.95, 4, round, 8, 1600);
    pair("PhoneUprightRound", 292, 633, 0.45, 1, round, 8, 1600);
    pair("480Round", 480, 270, 0.45, 1, round, 8, 1600);
    if (argc > 1 && strcmp(argv[1], "walks") == 0) {
        return 0;
    }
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
    bench("Draw480UpNoon", 480, 270, 0.5, 2, drawUp);
    bench("Draw480UpSunset", 480, 270, 0.815, 2, drawUp);
    bench("DrawPhoneUpSunset", 390, 844, 0.815, 2, drawUp);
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
