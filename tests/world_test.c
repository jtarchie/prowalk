#include "world_internal.h"

#include "test.h"

static bool sample_eq(ArtSample a, ArtSample b) {
    return a.H == b.H && a.WaterH == b.WaterH && a.Kind == b.Kind && a.Lush == b.Lush && a.Gold == b.Gold &&
           a.Snow == b.Snow && a.Frost == b.Frost;
}

// ---------- world_test.go ----------

static void test_deterministic_across_visit_order(void) {
    World *a = world_New(7), *b = world_New(7);
    const int pts[4][2] = {{0, 0}, {-1000000, 3}, {512, -777}, {13, 1 << 20}};
    for (int i = 0; i < 4; i++) {
        world_World_At(a, pts[i][0], pts[i][1], NULL);
    }
    for (int i = 3; i >= 0; i--) {
        WorldTheme ta, tb;
        ArtSample sa = world_World_At(a, pts[i][0], pts[i][1], &ta);
        ArtSample sb = world_World_At(b, pts[i][0], pts[i][1], &tb);
        CHECK(sample_eq(sa, sb) && memcmp(&ta, &tb, sizeof ta) == 0, "point %d differs", i);
        WorldThing ca = world_World_Cell(a, pts[i][0] / world_CellW, pts[i][1] / world_CellH);
        WorldThing cb = world_World_Cell(b, pts[i][0] / world_CellW, pts[i][1] / world_CellH);
        CHECK(world_Thing_Eq(&ca, &cb), "cell at %d differs", i);
    }
    world_World_free(a);
    world_World_free(b);
}

// The world must never trap the walker: flood-fill walkable ground and reach far in every direction.
static void test_reachable_in_all_directions(void) {
    const uint64_t seeds[3] = {1, 7, 42};
    enum { step = 8, radius = 2400, n = radius / step, side = 2 * n + 1 };
    for (int si = 0; si < 3; si++) {
        World *w = world_New(seeds[si]);
        double sx, sy;
        world_World_Spawn(w, &sx, &sy);
        uint8_t *seen = xcalloc((size_t)side * side, 1);
        int (*queue)[2] = xmalloc(sizeof(int[2]) * (size_t)side * side);
        int qh = 0, qt = 0;
        bool reached[8] = {0};
        seen[n * side + n] = 1;
        queue[qt][0] = 0;
        queue[qt++][1] = 0;
        while (qh < qt) {
            int c0 = queue[qh][0], c1 = queue[qh][1];
            qh++;
            if (c0 * c0 + c1 * c1 > (n - 2) * (n - 2)) {
                reached[(int)floor((atan2((double)c1, (double)c0) + M_PI) / (M_PI / 4)) % 8] = true;
                continue;
            }
            const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (int k = 0; k < 4; k++) {
                int n0 = c0 + d[k][0], n1 = c1 + d[k][1];
                uint8_t *sp = &seen[(n1 + n) * side + (n0 + n)];
                if (sp[0] ||
                    world_World_Depth(w, sx + (double)(n0 * step), sy + (double)(n1 * step)) >= world_WadeDepth) {
                    continue;
                }
                sp[0] = 1;
                queue[qt][0] = n0;
                queue[qt++][1] = n1;
            }
        }
        for (int i = 0; i < 8; i++) {
            CHECK(reached[i], "seed %llu: octant %d unreachable from spawn (%.0f,%.0f)", (unsigned long long)seeds[si],
                  i, sx, sy);
        }
        free(queue);
        free(seen);
        world_World_free(w);
    }
}

// No tree or bush grows over a dock, where its canopy would hide the planks and the boat.
static void test_docks_stay_clear(void) {
    const uint64_t seeds[2] = {7, 42};
    for (int si = 0; si < 2; si++) {
        World *w = world_New(seeds[si]);
        for (int cy = -6; cy <= 6; cy++) {
            for (int cx = -6; cx <= 6; cx++) {
                WorldThing dk, bt;
                if (!world_World_Dock(w, cx, cy, &dk, &bt)) {
                    continue;
                }
                int mx = (dk.WX + bt.WX) / 2, my = (dk.WY + bt.WY) / 2;
                for (int y = world_floorDiv(my - 40, world_CellH); y <= world_floorDiv(my + 60, world_CellH); y++) {
                    for (int x = world_floorDiv(mx - 40, world_CellW); x <= world_floorDiv(mx + 40, world_CellW); x++) {
                        WorldThing c = world_World_Cell(w, x, y);
                        // trees reach up-screen: a trunk up to ~50 rows in front of the dock puts its canopy over it
                        CHECK(!((c.Kind == world_Broadleaf || c.Kind == world_Conifer || c.Kind == world_Bush) &&
                                abs(c.WX - mx) < 24 && c.WY - my > -12 && c.WY - my < 50),
                              "seed %llu: kind %d at %d,%d over the dock at %d,%d", (unsigned long long)seeds[si],
                              c.Kind, c.WX, c.WY, mx, my);
                    }
                }
            }
        }
        world_World_free(w);
    }
}

// The edge memo is dropped past 1<<14 entries, freeing every trail; answers must not change across that.
static void test_edge_eviction(void) {
    World *a = world_New(7), *b = world_New(7);
    WorldSegs before = world_World_Segments(a, 0, 0, 256, 256);
    WorldSegs wide = world_World_Segments(a, -45000, -40000, 45000, 40000);
    CHECK(a->edges.len < 1 << 14, "edge memo should have been cleared, len %zu", a->edges.len);
    WorldSegs after = world_World_Segments(a, 0, 0, 256, 256);
    WorldSegs fresh = world_World_Segments(b, 0, 0, 256, 256);
    CHECK(before.len == after.len && after.len == fresh.len, "segs %d %d %d", before.len, after.len, fresh.len);
    for (int i = 0; i < after.len && i < fresh.len && i < before.len; i++) {
        CHECK(memcmp(&after.data[i], &fresh.data[i], sizeof(WorldSeg)) == 0 &&
                  memcmp(&before.data[i], &fresh.data[i], sizeof(WorldSeg)) == 0,
              "seg %d differs", i);
    }
    vec_free(&before);
    vec_free(&wide);
    vec_free(&after);
    vec_free(&fresh);
    world_World_free(a);
    world_World_free(b);
}

// bench_test.go as a timing printout: the hot paths a chunk bake leans on.
static void test_bench(void) {
    World *w = world_New(7);
    enum { N = 200000 };
    double t0 = now_seconds();
    for (int i = 0; i < N; i++) {
        world_World_At(w, i % 4096, i / 4096, NULL);
    }
    double t1 = now_seconds();
    for (int i = 0; i < N / 10; i++) {
        world_World_Cell(w, i % 512, i / 512);
    }
    double t2 = now_seconds();
    for (int i = 0; i < N / 10; i++) {
        double x = (double)(i % 64 * 64), y = (double)(i / 64 * 64);
        WorldSegs s = world_World_Segments(w, x - 8, y - 8, x + 72, y + 72);
        vec_free(&s);
    }
    double t3 = now_seconds();
    fprintf(stderr, "  At %.0f ns/op, Cell %.0f ns/op, Segments %.0f ns/op\n", (t1 - t0) / (double)N * 1e9,
            (t2 - t1) / (double)(N / 10) * 1e9, (t3 - t2) / (double)(N / 10) * 1e9);
    world_World_free(w);
}

// test_animals_keep_to_their_places: each of the newer animals turns up, and only where it belongs.
static void test_animals_keep_to_their_places(void) {
    World *w = world_New(7);
    int goats = 0, marmots = 0, herons = 0, squirrels = 0, hares = 0;
    for (int cy = -900; cy < 900; cy++) {
        for (int cx = -900; cx < 900; cx++) {
            WorldThing t = world_World_Cell(w, cx, cy);
            if (t.Kind < world_Goat) {
                continue;
            }
            WorldTheme th;
            ArtSample s = world_World_At(w, t.WX, t.WY, &th);
            double depth = s.WaterH - s.H;
            switch (t.Kind) {
            case world_Goat:
            case world_Marmot:
                goats += t.Kind == world_Goat;
                marmots += t.Kind == world_Marmot;
                CHECK(th.High > 0.6 && depth <= 0, "highland animal at %d,%d: high %.2f depth %.1f", t.WX, t.WY,
                      th.High, depth);
                break;
            case world_Heron:
                herons++;
                CHECK(depth > 0.4 && depth < 2 && !t.Shadow, "heron at %d,%d in water %.1f deep", t.WX, t.WY, depth);
                break;
            case world_Squirrel:
                squirrels++;
                CHECK((th.Wood > 0.4 || th.Autumn > 0.4) && depth <= 0, "squirrel at %d,%d out of the woods", t.WX,
                      t.WY);
                break;
            case world_Hare:
                hares++;
                CHECK(s.Kind == art_KSnow, "snow hare at %d,%d off the snow", t.WX, t.WY);
                break;
            }
        }
    }
    CHECK(goats > 0 && marmots > 0 && herons > 0 && squirrels > 0 && hares > 0,
          "goats %d marmots %d herons %d squirrels %d hares %d", goats, marmots, herons, squirrels, hares);
    world_World_free(w);
}

// test_highlands_are_some_of_the_world: a clear minority, tall enough to climb, with rock and snow measured from
// their own floor.
static void test_highlands_are_some_of_the_world(void) {
    World *w = world_New(7);
    int n = 0, high = 0, rock = 0;
    double top = 0;
    for (int y = -40000; y < 40000; y += 250) {
        for (int x = -40000; x < 40000; x += 250) {
            WorldTheme th;
            ArtSample s = world_World_At(w, x, y, &th);
            n++;
            top = fmax(top, s.H);
            if (th.High > 0.9) {
                high++;
                rock += s.Kind == art_KRock || s.Kind == art_KSnow;
                CHECK(s.H >= world_SeaLevel, "water on a highland at %d,%d", x, y);
            }
        }
    }
    double share = (double)high / n, bare = (double)rock / imax(high, 1);
    CHECK(share > 0.05 && share < 0.25, "highlands cover %.0f%% of the world", share * 100);
    CHECK(top > world_HighRise + 40 && top < 270, "tallest ground is %.0f px", top);
    CHECK(bare < 0.5, "%.0f%% of highland is bare rock or snow", bare * 100);
    world_World_free(w);
}

// test_walks_start_in_the_lowlands: the first highland should be something you climb to.
static void test_walks_start_in_the_lowlands(void) {
    for (uint64_t seed = 1; seed <= 20; seed++) {
        World *w = world_New(seed);
        double x, y;
        world_World_Spawn(w, &x, &y);
        WorldTheme th;
        world_World_At(w, (int)x, (int)y, &th);
        CHECK(th.High < 0.2, "seed %llu starts on a highland (%.2f) at %.0f,%.0f", (unsigned long long)seed, th.High, x,
              y);
        world_World_free(w);
    }
}

int main(void) {
    art_init();
    RUN(test_deterministic_across_visit_order);
    RUN(test_reachable_in_all_directions);
    RUN(test_docks_stay_clear);
    RUN(test_edge_eviction);
    RUN(test_animals_keep_to_their_places);
    RUN(test_highlands_are_some_of_the_world);
    RUN(test_walks_start_in_the_lowlands);
    RUN(test_bench);
    return TEST_END();
}
