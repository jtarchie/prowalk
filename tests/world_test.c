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

int main(void) {
    art_init();
    RUN(test_deterministic_across_visit_order);
    RUN(test_reachable_in_all_directions);
    RUN(test_docks_stay_clear);
    RUN(test_edge_eviction);
    RUN(test_bench);
    return TEST_END();
}
