#include "world_internal.h"

#include "test.h"

// Go and C round floats differently: relative error above 1, absolute below it, where cancellation leaves tiny values.
#define FLOAT_TOL 1e-9
static long nfloat, ninexact;
static double maxerr;

static void chkf(double got, double want, const char *what, uint64_t seed, int i) {
    nfloat++;
    if (got == want) {
        return;
    }
    ninexact++;
    maxerr = fmax(maxerr, fabs(got - want) / fmax(1, fmax(fabs(got), fabs(want))));
    if (getenv("WORLD_INEXACT")) {
        fprintf(stderr, "inexact %s\n", what);
    }
    CHECK(near(got, want, FLOAT_TOL), "%s seed %llu #%d: got %.17g want %.17g", what, (unsigned long long)seed, i, got,
          want);
}

static void report_floats(const char *name) {
    fprintf(stderr, "  %s: %ld floats, %ld not bit-exact, max err %.3g\n", name, nfloat, ninexact, maxerr);
    nfloat = ninexact = 0;
    maxerr = 0;
}

static WorldThing read_thing(FILE *f) {
    WorldThing t = {0};
    t.Kind = (WorldKind)golden_i(f);
    t.Var = golden_u(f);
    t.WX = (int)golden_i(f);
    t.WY = (int)golden_i(f);
    t.Flip = golden_i(f) != 0;
    t.Shadow = golden_i(f) != 0;
    t.Autumn = golden_i(f) != 0;
    t.Snowy = golden_i(f) != 0;
    return t;
}

static void chk_thing(const WorldThing *got, const WorldThing *want, const char *what, uint64_t seed, int i) {
    CHECK(world_Thing_Eq(got, want),
          "%s seed %llu #%d: got kind %d var %llu at %d,%d flags %d%d%d%d, want kind %d var %llu at %d,%d flags "
          "%d%d%d%d",
          what, (unsigned long long)seed, i, got->Kind, (unsigned long long)got->Var, got->WX, got->WY, got->Flip,
          got->Shadow, got->Autumn, got->Snowy, want->Kind, (unsigned long long)want->Var, want->WX, want->WY,
          want->Flip, want->Shadow, want->Autumn, want->Snowy);
}

static void chk_sample(FILE *f, ArtSample s, WorldTheme th, uint64_t seed, int i) {
    chkf(s.H, golden_f(f), "H", seed, i);
    chkf(s.WaterH, golden_f(f), "WaterH", seed, i);
    int64_t k = golden_i(f);
    CHECK(s.Kind == k, "Kind seed %llu #%d: got %d want %lld", (unsigned long long)seed, i, s.Kind, (long long)k);
    chkf(s.Lush, golden_f(f), "Lush", seed, i);
    chkf(s.Gold, golden_f(f), "Gold", seed, i);
    chkf(s.Snow, golden_f(f), "Snow", seed, i);
    chkf(s.Frost, golden_f(f), "Frost", seed, i);
    chkf(th.Gold, golden_f(f), "th.Gold", seed, i);
    chkf(th.Wood, golden_f(f), "th.Wood", seed, i);
    chkf(th.Autumn, golden_f(f), "th.Autumn", seed, i);
    chkf(th.Cold, golden_f(f), "th.Cold", seed, i);
}

static bool sample_eq(ArtSample a, ArtSample b) {
    return a.H == b.H && a.WaterH == b.WaterH && a.Kind == b.Kind && a.Lush == b.Lush && a.Gold == b.Gold &&
           a.Snow == b.Snow && a.Frost == b.Frost;
}

static void test_golden_at(void) {
    FILE *f = golden_open("world/at.txt");
    for (int si = 0; si < 4; si++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        int n = (int)golden_i(f);
        for (int i = 0; i < n; i++) {
            int x = (int)golden_i(f), y = (int)golden_i(f);
            WorldTheme th;
            ArtSample s = world_World_At(w, x, y, &th);
            chk_sample(f, s, th, seed, i);
            CHECK(sample_eq(world_World_Sample(w, x, y), s), "Sample != At seed %llu #%d", (unsigned long long)seed, i);
            double fx = (double)x + 0.37, fy = (double)y - 0.61;
            s = world_World_AtF(w, fx, fy, &th);
            chk_sample(f, s, th, seed, i);
            double sf;
            double d = world_World_DepthSurface(w, fx, fy, &sf);
            chkf(world_World_Depth(w, fx, fy), golden_f(f), "Depth", seed, i);
            chkf(world_World_Surface(w, fx, fy), golden_f(f), "Surface", seed, i);
            chkf(d, golden_f(f), "DepthSurface.d", seed, i);
            chkf(sf, golden_f(f), "DepthSurface.s", seed, i);
        }
        world_World_free(w);
    }
    fclose(f);
    report_floats("At");
}

static void test_golden_cells(void) {
    FILE *f = golden_open("world/cells.txt");
    for (int si = 0; si < 4; si++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        int n = (int)golden_i(f);
        for (int i = 0; i < n; i++) {
            int cx = (int)golden_i(f), cy = (int)golden_i(f);
            WorldThing want = read_thing(f);
            WorldThing got = world_World_Cell(w, cx, cy);
            chk_thing(&got, &want, "Cell", seed, i);
        }
        world_World_free(w);
    }
    fclose(f);
}

static void test_golden_landmarks(void) {
    FILE *f = golden_open("world/landmarks.txt");
    for (int si = 0; si < 4; si++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        int n = (int)golden_i(f);
        for (int i = 0; i < n; i++) {
            int cx = (int)golden_i(f), cy = (int)golden_i(f);
            WorldLandmark l = world_World_Landmark(w, cx, cy);
            int64_t k = golden_i(f);
            CHECK(l.Kind == k, "LKind seed %llu cell %d,%d: got %d want %lld", (unsigned long long)seed, cx, cy, l.Kind,
                  (long long)k);
            chkf(l.X, golden_f(f), "L.X", seed, i);
            chkf(l.Y, golden_f(f), "L.Y", seed, i);
            chkf(l.FX, golden_f(f), "L.FX", seed, i);
            chkf(l.FY, golden_f(f), "L.FY", seed, i);
            uint64_t v = golden_u(f);
            CHECK(l.Var == v, "L.Var seed %llu #%d", (unsigned long long)seed, i);
            chkf(world_Landmark_clearing(&l), golden_f(f), "clearing", seed, i);
            WorldThings ts = world_Landmark_Things(&l);
            int nt = (int)golden_i(f);
            CHECK(ts.len == nt, "Things len seed %llu #%d: got %d want %d", (unsigned long long)seed, i, ts.len, nt);
            for (int j = 0; j < nt; j++) {
                WorldThing want = read_thing(f);
                if (j < ts.len) {
                    chk_thing(&ts.data[j], &want, "Landmark.Things", seed, i);
                }
            }
            vec_free(&ts);
        }
        world_World_free(w);
    }
    fclose(f);
    report_floats("Landmarks");
}

static void chk_segs(FILE *f, const WorldSeg *segs, int n, uint64_t seed, int i, const char *what) {
    int want = (int)golden_i(f);
    CHECK(n == want, "%s len seed %llu #%d: got %d want %d", what, (unsigned long long)seed, i, n, want);
    for (int j = 0; j < want; j++) {
        WorldSeg s = j < n ? segs[j] : (WorldSeg){0};
        chkf(s.AX, golden_f(f), what, seed, i);
        chkf(s.AY, golden_f(f), what, seed, i);
        chkf(s.BX, golden_f(f), what, seed, i);
        chkf(s.BY, golden_f(f), what, seed, i);
    }
}

static void test_golden_trails(void) {
    FILE *f = golden_open("world/trails.txt");
    for (int si = 0; si < 4; si++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        int nb = (int)golden_i(f);
        WorldSegs probe = {0};
        for (int i = 0; i < nb; i++) {
            double b[4];
            for (int j = 0; j < 4; j++) {
                b[j] = golden_f(f);
            }
            WorldSegs segs = world_World_Segments(w, b[0], b[1], b[2], b[3]);
            chk_segs(f, segs.data, segs.len, seed, i, "Segments");
            if (probe.len < 300) {
                for (int j = 0; j < segs.len; j++) {
                    vec_push(&probe, segs.data[j]);
                }
            }
            vec_free(&segs);
            WorldPuddles ps = world_World_Puddles(w, b[0], b[1], b[2], b[3]);
            int np = (int)golden_i(f);
            CHECK(ps.len == np, "Puddles len seed %llu box %d: got %d want %d", (unsigned long long)seed, i, ps.len,
                  np);
            for (int j = 0; j < np; j++) {
                WorldPuddle p = j < ps.len ? ps.data[j] : (WorldPuddle){0};
                chkf(p.X, golden_f(f), "Puddle.X", seed, i);
                chkf(p.Y, golden_f(f), "Puddle.Y", seed, i);
                chkf(p.RX, golden_f(f), "Puddle.RX", seed, i);
                chkf(p.RY, golden_f(f), "Puddle.RY", seed, i);
            }
            vec_free(&ps);
        }
        int npt = (int)golden_i(f);
        for (int i = 0; i < npt; i++) {
            double x = golden_f(f), y = golden_f(f);
            chkf(world_World_PathDist(w, x, y), golden_f(f), "PathDist", seed, i);
            chkf(world_World_PathWidth(w, x, y), golden_f(f), "PathWidth", seed, i);
            chkf(world_SegDist(probe.data, probe.len, x, y), golden_f(f), "SegDist", seed, i);
            const double rs[2] = {4, 40};
            for (int j = 0; j < 2; j++) {
                double px, py, dx, dy;
                bool ok = world_World_NearestOnTrail(w, x, y, rs[j], &px, &py, &dx, &dy);
                int64_t wok = golden_i(f);
                CHECK(ok == (wok != 0), "NearestOnTrail ok seed %llu #%d", (unsigned long long)seed, i);
                chkf(px, golden_f(f), "Nearest.px", seed, i);
                chkf(py, golden_f(f), "Nearest.py", seed, i);
                chkf(dx, golden_f(f), "Nearest.dx", seed, i);
                chkf(dy, golden_f(f), "Nearest.dy", seed, i);
            }
        }
        chk_segs(f, probe.data, probe.len, seed, 0, "probe");
        vec_free(&probe);
        world_World_free(w);
    }
    fclose(f);
    report_floats("Trails");
}

static void test_golden_docks_ladders(void) {
    FILE *f = golden_open("world/docks.txt");
    for (int si = 0; si < 4; si++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        int i = 0;
        for (int cy = -14; cy <= 14; cy++) {
            for (int cx = -14; cx <= 14; cx++, i++) {
                WorldThing dk, bt;
                bool ok = world_World_Dock(w, cx, cy, &dk, &bt);
                CHECK(ok == (golden_i(f) != 0), "Dock ok seed %llu cell %d,%d", (unsigned long long)seed, cx, cy);
                WorldThing want = read_thing(f);
                chk_thing(&dk, &want, "Dock", seed, i);
                want = read_thing(f);
                chk_thing(&bt, &want, "Boat", seed, i);
                WorldLadder l;
                bool lok = world_World_Ladder(w, cx, cy, &l);
                CHECK(lok == (golden_i(f) != 0), "Ladder ok seed %llu cell %d,%d", (unsigned long long)seed, cx, cy);
                chkf(l.X, golden_f(f), "Ladder.X", seed, i);
                chkf(l.Foot, golden_f(f), "Ladder.Foot", seed, i);
                chkf(l.Top, golden_f(f), "Ladder.Top", seed, i);
                int64_t h = golden_i(f);
                CHECK(l.H == h, "Ladder.H seed %llu #%d: got %d want %lld", (unsigned long long)seed, i, l.H,
                      (long long)h);
                WorldThing lt = world_Ladder_Thing(&l);
                want = read_thing(f);
                chk_thing(&lt, &want, "Ladder.Thing", seed, i);
            }
        }
        int npt = (int)golden_i(f);
        for (int j = 0; j < npt; j++) {
            double x = golden_f(f), y = golden_f(f);
            bool nd = golden_i(f) != 0, nl = golden_i(f) != 0;
            CHECK(world_World_nearDock(w, x, y, 30) == nd, "nearDock seed %llu %g,%g", (unsigned long long)seed, x, y);
            CHECK(world_World_nearLadder(w, x, y, 18) == nl, "nearLadder seed %llu %g,%g", (unsigned long long)seed, x,
                  y);
        }
        world_World_free(w);
    }
    fclose(f);
    report_floats("Docks/Ladders");
}

static void test_golden_spawn(void) {
    FILE *f = golden_open("world/spawn.txt");
    int n = (int)golden_i(f);
    for (int i = 0; i < n; i++) {
        uint64_t seed = golden_u(f);
        World *w = world_New(seed);
        double x, y;
        world_World_Spawn(w, &x, &y);
        chkf(x, golden_f(f), "Spawn.x", seed, i);
        chkf(y, golden_f(f), "Spawn.y", seed, i);
        world_World_free(w);
    }
    fclose(f);
    report_floats("Spawn");
}

// A rounding flip at a dither threshold moves a pixel one ramp step, so the largest such step bounds a pixel's delta.
static int rampStep(void) {
    const ArtRamp *const rs[] = {&art_Grass, &art_GoldGrass, &art_Leaf, &art_Autumn, &art_Pine, &art_Bark,
                                 &art_Dirt,  &art_Stone,     &art_Sand, &art_Water,  &art_Snow, &art_Ice};
    int step = 0;
    for (size_t r = 0; r < sizeof rs / sizeof rs[0]; r++) {
        for (int i = 1; i < rs[r]->len; i++) {
            Color a = rs[r]->data[i - 1], b = rs[r]->data[i];
            step = imax(step, imax(abs(a.r - b.r), imax(abs(a.g - b.g), abs(a.b - b.b))));
        }
    }
    return step;
}

static const char *const goldenFrames[] = {"", "idle", "walkA", "hop", "lit", "0", "1", "2", "3"};

static void test_golden_sprites(void) {
    FILE *f = golden_open("world/sprites.txt");
    FILE *bin = golden_open("world/sprites.bin");
    int nsprites = 0, nbad = 0;
    long npix = 0, badpix = 0;
    int maxd = 0;
    // Flips are rare (0 seen on arm64); 0.5% per sprite leaves headroom for other libms while a broken sprite fails.
    const double maxFrac = 0.005;
    const int maxDelta = rampStep();
    for (int i = 0;; i++) {
        int nf = (int)golden_i(f);
        if (nf == -2) {
            break;
        }
        WorldThing t = read_thing(f);
        CHECK(world_Thing_Seat(&t) == (golden_i(f) != 0), "Seat kind %d", t.Kind);
        int nfr;
        const char *const *frs = world_Thing_Frames(&t, &nfr);
        bool extra = t.Kind == world_Torch || t.Kind == world_Campfire || t.Kind == world_Lantern;
        CHECK(extra || nfr == nf, "Frames len kind %d: got %d want %d", t.Kind, nfr, nf);
        for (int j = 0; j < nf; j++) {
            const char *frame = goldenFrames[golden_i(f)];
            CHECK(extra || strcmp(frs[j], frame) == 0, "Frames[%d] kind %d: got %s want %s", j, t.Kind, frs[j], frame);
            ArtSprite *s = world_Thing_Sprite(&t, frame);
            int64_t dxw = golden_i(f);
            if (dxw == -1) {
                CHECK(s == NULL, "kind %d frame '%s' should have no sprite", t.Kind, frame);
                if (s && !world_Thing_SpriteShared(&t)) {
                    art_Sprite_free(s);
                }
                continue;
            }
            int want[7] = {(int)dxw};
            for (int k = 1; k < 7; k++) {
                want[k] = (int)golden_i(f);
            }
            size_t n = (size_t)want[0] * (size_t)want[1] * 4;
            uint8_t *wp = xmalloc(n ? n : 1);
            CHECK(fread(wp, 1, n, bin) == n, "sprites.bin short");
            nsprites++;
            if (!s) {
                CHECK(false, "kind %d frame '%s': no sprite", t.Kind, frame);
                nbad++;
                free(wp);
                continue;
            }
            int got[7] = {rect_dx(s->Img->rect), rect_dy(s->Img->rect), s->AX,      s->AY,
                          s->ShadowRX,           s->ShadowRY,           s->ShadowOX};
            bool same = memcmp(got, want, sizeof got) == 0;
            CHECK(same, "kind %d var %llu frame '%s' #%d: geometry %dx%d@%d,%d vs %dx%d@%d,%d", t.Kind,
                  (unsigned long long)t.Var, frame, i, got[0], got[1], got[2], got[3], want[0], want[1], want[2],
                  want[3]);
            if (same) {
                int diff = 0, sd = 0;
                for (int y = 0; y < want[1]; y++) {
                    for (int x = 0; x < want[0]; x++) {
                        Color c = image_at(s->Img, s->Img->rect.min.x + x, s->Img->rect.min.y + y);
                        const uint8_t *p = wp + ((size_t)y * (size_t)want[0] + (size_t)x) * 4;
                        int d = imax(imax(abs(c.r - p[0]), abs(c.g - p[1])), imax(abs(c.b - p[2]), abs(c.a - p[3])));
                        diff += d != 0;
                        sd = imax(sd, d);
                    }
                }
                maxd = imax(maxd, sd);
                npix += (long)want[0] * want[1];
                badpix += diff;
                if (diff) {
                    nbad++;
                }
                CHECK((double)diff <= maxFrac * want[0] * want[1] && sd <= maxDelta,
                      "kind %d var %llu snowy %d frame '%s': %d pixels differ, worst %d", t.Kind,
                      (unsigned long long)t.Var, t.Snowy, frame, diff, sd);
            } else {
                nbad++;
            }
            free(wp);
            if (!world_Thing_SpriteShared(&t)) {
                art_Sprite_free(s);
            }
        }
    }
    fprintf(stderr,
            "  sprites: %d compared, %d differ; %ld/%ld pixels differ, max channel diff %d (bound %.1f%%, %d)\n",
            nsprites, nbad, badpix, npix, maxd, 100 * maxFrac, maxDelta);
    fclose(bin);
    fclose(f);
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
    RUN(test_golden_at);
    RUN(test_golden_cells);
    RUN(test_golden_landmarks);
    RUN(test_golden_trails);
    RUN(test_golden_docks_ladders);
    RUN(test_golden_spawn);
    RUN(test_golden_sprites);
    RUN(test_reachable_in_all_directions);
    RUN(test_docks_stay_clear);
    RUN(test_edge_eviction);
    RUN(test_bench);
    return TEST_END();
}
