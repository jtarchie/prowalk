#include "world_internal.h"
#include <math.h>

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
// the memo must hand back what a fresh look finds, even as cells crowd each other out of it
static void test_cell_memo_matches(void) {
    World *w = world_New(42);
    int bad = 0, things = 0;
    for (int pass = 0; pass < 3; pass++) {
        for (int cy = -20; cy < 20; cy++) {
            for (int cx = -20; cx < 20; cx++) {
                int x = pass == 1 ? -cx : cx; // another order, so slots are reused by different cells
                WorldThing a = world_World_Cell(w, x, cy), b = world_World_CellOn(w, x, cy, NULL, 0);
                bad += !world_Thing_Eq(&a, &b);
                things += a.Kind != world_None;
            }
        }
    }
    CHECK(bad == 0, "%d memoised cells differ", bad);
    CHECK(things > 0, "no cell grew anything");
    world_World_free(w);
}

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
                for (int y = floor_div(my - 40, world_CellH); y <= floor_div(my + 60, world_CellH); y++) {
                    for (int x = floor_div(mx - 40, world_CellW); x <= floor_div(mx + 40, world_CellW); x++) {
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

// test_cell_on_chunk_trails: a chunk bake hands each cell the trails it found round the chunk, which must decide the
// same as looking them up afresh; trails crossing the chunk make sure some cells are kept clear.
static void test_cell_on_chunk_trails(void) {
    World *w = world_New(7);
    int differ = 0, near = 0;
    for (int k = 0; k < 400; k++) {
        int x0 = (k % 20 - 10) * 64, y0 = (k / 20 - 10) * 64;
        WorldSegs segs = world_World_Segments(w, x0 - 8, y0 - 8, x0 + 72, y0 + 72);
        near += segs.len > 0;
        for (int cy = floor_div(y0, world_CellH); cy <= floor_div(y0 + 63, world_CellH); cy++) {
            for (int cx = floor_div(x0, world_CellW); cx <= floor_div(x0 + 63, world_CellW); cx++) {
                WorldThing a = world_World_Cell(w, cx, cy), b = world_World_CellOn(w, cx, cy, segs.data, segs.len);
                bool inside = a.WX >= x0 && a.WX < x0 + 64 && a.WY >= y0 && a.WY < y0 + 64; // the bake keeps only these
                differ += inside && !world_Thing_Eq(&a, &b);
            }
        }
        vec_free(&segs);
    }
    CHECK(near > 20, "only %d of 400 chunks had a trail near: the test proves nothing", near);
    CHECK(differ == 0, "%d cells decided differently on the chunk's trails", differ);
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
                CHECK(s.H >= world_SeaLevel || th.Dry > 0.05, "water on a highland at %d,%d", x,
                      y); // canyons run streams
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

// test_signs_point_at_places: a signpost's boards name real places that are not its own, in two different ways.
static void test_signs_point_at_places(void) {
    World *w = world_New(7);
    int two = 0, any = 0, onward = 0;
    for (int cy = -6; cy <= 6; cy++) {
        for (int cx = -6; cx <= 6; cx++) {
            WorldLandmark l = world_World_Landmark(w, cx, cy), to[2];
            if (world_LKind_Name(l.Kind)[0] == 0) {
                continue; // only named places have a post
            }
            int n = world_World_SignTo(w, &l, to), turns[2];
            onward += n == 2 && hypot(to[1].X, to[1].Y) > hypot(l.X, l.Y);
            any += n > 0;
            two += n == 2;
            CHECK(world_Sign_Arms(world_World_SignVar(w, &l), turns) == n, "cell %d,%d packs %d boards", cx, cy, n);
            for (int i = 0; i < n; i++) {
                CHECK(world_LKind_Name(to[i].Kind)[0] != 0 && (to[i].X != l.X || to[i].Y != l.Y),
                      "cell %d,%d board %d points at kind %d", cx, cy, i, to[i].Kind);
                CHECK(turns[i] == world_TurnTo(to[i].X - l.X, to[i].Y - l.Y), "cell %d,%d board %d turn", cx, cy, i);
            }
            if (n == 2) {
                int off = abs((turns[1] - turns[0] + art_Turns * 3 / 2) % art_Turns - art_Turns / 2);
                CHECK(off >= art_Turns / 8, "cell %d,%d: both boards point turn %d and %d", cx, cy, turns[0], turns[1]);
                CHECK(hypot(to[0].X - l.X, to[0].Y - l.Y) <= hypot(to[1].X - l.X, to[1].Y - l.Y) ||
                          off >= art_Turns / 8,
                      "cell %d,%d", cx, cy);
            }
        }
    }
    CHECK(onward * 10 >= two * 8, "second boards should lead further out: %d of %d", onward, two);
    CHECK(any >= 20 && two * 10 >= any * 9, "%d signs say something, %d have two boards", any, two);
    CHECK(world_TurnTo(0, 1) == 0 && world_TurnTo(1, 0) == 8 && world_TurnTo(0, -1) == 16 && world_TurnTo(-1, 0) == 24,
          "turns: toward the camera 0, right 8, away 16, left 24");
    world_World_free(w);
}

// test_rare_places: each rare place turns up, on land that suits it, and stays rarer than the ordinary landmarks.
static void test_rare_places(void) {
    int n[world_LCabin + 1] = {0}, plain = 0, rare = 0, looks[3] = {0};
    for (uint64_t seed = 7; seed <= 9; seed++) {
        World *w = world_New(seed);
        for (int cy = -20; cy < 20; cy++) {
            for (int cx = -20; cx < 20; cx++) {
                WorldLandmark l = world_World_Landmark(w, cx, cy);
                n[l.Kind]++;
                if (l.Kind == world_LNone || l.Kind == world_LCairn) {
                    continue;
                }
                plain += l.Kind < world_LRuin;
                rare += l.Kind >= world_LRuin;
                WorldTheme th;
                ArtSample sm = world_World_AtF(w, l.X, l.Y, &th);
                WorldThings ts = world_Landmark_Things(&l);
                int signs = 0, own = 0, seats = 0;
                for (int i = 0; i < ts.len; i++) {
                    WorldKind k = ts.data[i].Kind;
                    signs += k == world_Signpost;
                    seats += k == world_Bench;
                    looks[0] += k == world_Column;
                    looks[1] += k == world_Gate;
                    looks[2] += k == world_Hall;
                    own += k == world_Gate || k == world_Hall || k == world_Column || k == world_Steam ||
                           k == world_Shroom || k == world_Lighthouse || k == world_Den || k == world_Wreck ||
                           k == world_FruitTree || k == world_Arch || k == world_Cabin;
                }
                vec_free(&ts);
                CHECK(signs == 1, "kind %d at %d,%d has %d signposts", l.Kind, cx, cy, signs);
                CHECK(world_LKind_Name(l.Kind)[0] != 0 || l.Kind == world_LTracks, "kind %d has no name for a sign",
                      l.Kind); // the tracks are left for the walker to stumble on
                switch (l.Kind) {
                case world_LSpring:
                    CHECK(sm.Kind == art_KSnow && own == 1, "a hot spring off the snow at %.0f,%.0f", l.X, l.Y);
                    CHECK(seats == 1, "a hot spring with %d seats at %.0f,%.0f", seats, l.X, l.Y);
                    break;
                case world_LLighthouse:
                    CHECK(world_World_Depth(w, l.FX, l.FY) < 0 && hypot(l.FX - l.X, l.FY - l.Y) < 100 && own == 1,
                          "a lighthouse in the water or far from its landmark at %.0f,%.0f", l.FX, l.FY);
                    break;
                case world_LWreck: {
                    double d = world_World_Depth(w, l.FX, l.FY);
                    CHECK(d > 0 && d < world_WadeDepth && own == 1, "a wreck in %.1f of water at %.0f,%.0f", d, l.FX,
                          l.FY);
                    break;
                }
                case world_LLookout:
                    CHECK(th.High > 0.5 && own == 0 &&
                              world_World_Surface(w, l.X, l.Y + 90) < world_World_Surface(w, l.X, l.Y) - 60,
                          "a lookout whose bench does not face a drop at %.0f,%.0f", l.X, l.Y);
                    break;
                case world_LRuin:
                    CHECK((own >= 4 && own <= 10) || own == 1, "a ruin of %d pillars", own);
                    break;
                case world_LRing:
                    CHECK(own == 11, "a ring of %d mushrooms", own);
                    break;
                case world_LOrchard:
                    CHECK(own == 6, "an orchard of %d trees", own);
                    break;
                case world_LDen:
                    CHECK(own == 1, "%d dens", own);
                    break;
                case world_LArch:
                case world_LCabin: {
                    CHECK(own == 1 && th.Dry > 0.7, "kind %d on land %.2f dry", l.Kind, th.Dry);
                    WorldTrunk tr[world_TrunkMax];
                    int nt = world_World_Trunks(w, l.X - 50, l.Y - 50, l.X + 50, l.Y + 50, tr);
                    CHECK(nt >= (l.Kind == world_LArch ? 2 : 1),
                          "the walker would pass through kind %d's rock: %d keep-outs", l.Kind, nt);
                    break;
                }
                default:
                    CHECK(own == 0, "kind %d holds a rare place's things", l.Kind);
                }
            }
        }
        double x, y;
        world_World_Spawn(w, &x, &y);
        WorldLandmark home = world_World_Landmark(w, floor_div((int)x, world_LmW), floor_div((int)y, world_LmH));
        CHECK(home.Kind < world_LRuin, "seed %llu wakes beside rare place %d", (unsigned long long)seed, home.Kind);
        world_World_free(w);
    }
    for (int k = world_LRuin; k <= world_LCabin; k++) {
        CHECK(n[k] > 0, "no %s in three worlds", world_LKind_Name((WorldLKind)k));
        CHECK(n[k] < plain / 5, "%d of %s to %d ordinary landmarks", n[k], world_LKind_Name((WorldLKind)k), plain);
    }
    CHECK(looks[0] > 0 && looks[1] > 0 && looks[2] > 0, "ruins: %d pillars, %d gateways, %d hall corners", looks[0],
          looks[1], looks[2]);
    CHECK(rare * 2 < plain, "%d rare places to %d ordinary landmarks", rare, plain);
}

// test_bridges: a bridge only spans water a step would sink into, holds walkers on its deck, and walls in its sides.
static void test_bridges(void) {
    int n = 0, styles[3] = {0};
    for (uint64_t seed = 7; seed <= 9; seed++) {
        World *w = world_New(seed);
        WorldBridge bs[world_BridgesMax];
        for (int y = -3000; y < 3000; y += 500) {
            for (int x = -3000; x < 3000; x += 500) {
                int k = world_World_Bridges(w, x, y, x + 500, y + 500, bs, world_BridgesMax);
                for (int i = 0; i < k; i++) {
                    const WorldBridge *b = &bs[i];
                    double ux = (b->BX - b->AX) / b->L, uy = (b->BY - b->AY) / b->L, deepest = 0;
                    for (double a = 0; a <= b->L; a += 1) {
                        deepest = fmax(deepest, world_World_WaterDepth(w, b->AX + ux * a, b->AY + uy * a));
                    }
                    double mx = (b->AX + b->BX) / 2, my = (b->AY + b->BY) / 2;
                    CHECK(deepest >= 1 && b->L >= 16 && b->L <= 128, "bridge over %.1f deep, %.0f long at %.0f,%.0f",
                          deepest, b->L, mx, my);
                    if (b->Style != world_BStones) {
                        CHECK(world_World_Depth(w, mx, my) < 0 && world_World_BridgeAt(w, mx, my) == b->Style,
                              "the middle of a deck at %.0f,%.0f is not dry", mx, my);
                        double sx = mx - uy * (b->W / 2 + 1), sy = my + ux * (b->W / 2 + 1);
                        CHECK(world_World_WaterDepth(w, sx, sy) <= 0.3 ||
                                  world_World_Depth(w, sx, sy) > world_WadeDepth,
                              "the side of a deck at %.0f,%.0f lets a step off into the water", sx, sy);
                    }
                    styles[b->Style]++;
                    n++;
                }
            }
        }
        world_World_free(w);
    }
    fprintf(stderr, "  %d bridges: %d stones, %d plank, %d arch\n", n, styles[0], styles[1], styles[2]);
    CHECK(n > 50 && styles[world_BPlank] > 0 && styles[world_BArch] > 0, "too few bridges, or a style missing");
}

// test_red_rock: one dry climate field; where it is dry nothing freezes, the ground is red, and highland is cut by
// canyons down to a floor near the water; walks never start in it.
static void test_red_rock(void) {
    int dry = 0, red = 0, cold = 0, canyons = 0, starts = 0;
    for (uint64_t seed = 1; seed <= 6; seed++) {
        World *w = world_New(seed);
        for (int i = 0; i < 20000; i++) {
            double x = (double)((i * 7919) % 30000) - 15000, y = (double)((i * 104729) % 30000) - 15000;
            WorldTheme th;
            ArtSample s = world_World_AtF(w, x, y, &th);
            if (th.Dry < 0.95) {
                continue;
            }
            dry++;
            red += art_KindRed(s.Kind) || s.WaterH > s.H;
            cold += th.Cold > 0.05 || s.Kind == art_KSnow || s.Kind == art_KIce || s.Snow > 0;
            canyons += th.High > 0.95 && s.H < 6;
        }
        double sx, sy;
        WorldTheme th;
        world_World_Spawn(w, &sx, &sy);
        world_World_AtF(w, sx, sy, &th);
        starts += th.Dry < 0.05;
        world_World_free(w);
    }
    CHECK(dry > 1000, "only %d deep red rock samples", dry);
    CHECK(red == dry, "%d of %d deep red rock samples were not red ground or water", dry - red, dry);
    CHECK(cold == 0, "%d deep red rock samples were cold, snowy or frozen", cold);
    CHECK(canyons > 0, "no dry highland sample reached a canyon floor");
    CHECK(starts == 6, "%d of 6 walks started in red rock", 6 - starts);
    World *w = world_New(7), *w7 = w;
    WorldPuddles ps = world_World_Puddles(w, 600, -18200, 1200, -17600); // bare slickrock in seed 7
    int holes = 0;
    for (int i = 0; i < ps.len; i++) {
        holes += world_World_AtF(w, ps.data[i].X, ps.data[i].Y, NULL).Kind == art_KSlick;
    }
    vec_free(&ps);
    CHECK(holes > 3, "only %d potholes on a stretch of slickrock", holes);
    int cotton = 0, dryRoots = 0, ringtails = 0;
    for (int cy = -460; cy < -360; cy++) { // a red rock river in seed 7
        for (int cx = 540; cx < 640; cx++) {
            WorldThing t = world_World_Cell(w7, cx, cy);
            ringtails += t.Kind == world_Ringtail;
            if (t.Kind != world_Cottonwood) {
                continue;
            }
            cotton++;
            double wet = 0;
            for (int d = 0; d < 4; d++) {
                wet = fmax(wet, world_World_WaterDepth(w7,
                                                       t.WX + (d == 0   ? 12
                                                               : d == 1 ? -12
                                                                        : 0),
                                                       t.WY + (d == 2   ? 12
                                                               : d == 3 ? -12
                                                                        : 0)));
            }
            dryRoots += wet <= 0;
        }
    }
    CHECK(cotton > 5 && dryRoots == 0, "%d cottonwoods, %d far from water", cotton, dryRoots);
    CHECK(ringtails > 0, "no ringtails on red sand");
    WorldBridge bs[8];
    int nb = world_World_Bridges(w7, -2800, -19850, -2650, -19700, bs, 8), natural = 0;
    for (int i = 0; i < nb; i++) {
        natural += bs[i].Style == world_BNatural;
    }
    CHECK(natural > 0, "a trail over a red rock stream should cross on a span of rock");
    world_World_free(w);
}

int main(void) {
    art_init();
    RUN(test_deterministic_across_visit_order);
    RUN(test_reachable_in_all_directions);
    RUN(test_docks_stay_clear);
    RUN(test_cell_on_chunk_trails);
    RUN(test_edge_eviction);
    RUN(test_animals_keep_to_their_places);
    RUN(test_highlands_are_some_of_the_world);
    RUN(test_walks_start_in_the_lowlands);
    RUN(test_bench);
    RUN(test_signs_point_at_places);
    RUN(test_rare_places);
    RUN(test_bridges);
    RUN(test_red_rock);
    RUN(test_cell_memo_matches);
    return TEST_END();
}
