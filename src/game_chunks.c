// The chunk cache: baked terrain pixels and things, filled by background bakers so walking never stalls a frame.
#include "game_internal.h"

#include <limits.h>

#include <sched.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    GameChunks *c;
    World *w;
} baker;

static void bakeLoop(void *ctx) {
    baker *b = ctx;
    for (;;) {
        gameBakeReq r;
        chan_recv(b->c->req, &r);
        if (r.quit) {
            break;
        }
        gameBaked out = {{r.k[0], r.k[1]}, game_bake(b->w, r.k[0], r.k[1])};
        chan_send(b->c->done, &out);
    }
    world_World_free(b->w);
    Chan *exited = b->c->exited;
    free(b);
    int one = 1;
    chan_send(exited, &one);
}

// NewChunks starts background bakers; each owns a private World, which is safe because the world is a pure function of
// the seed.
GameChunks *game_NewChunks(World *w) { return game_NewChunksThreaded(w, threads_available()); }

GameChunks *game_NewChunksThreaded(World *w, bool threaded) {
    art_init();
    GameChunks *c = xcalloc(1, sizeof *c);
    c->w = w;
    c->threaded = threaded;
    map_init(&c->m, sizeof(gameKey), sizeof(gameChunk *));
    map_init(&c->pending, sizeof(gameKey), sizeof(bool));
    if (threaded) {
        c->req = chan_new(sizeof(gameBakeReq), 64);
        c->done = chan_new(sizeof(gameBaked), 64);
        c->exited = chan_new(sizeof(int), game_bakers);
        for (int i = 0; i < game_bakers; i++) {
            baker *b = xmalloc(sizeof *b);
            b->c = c;
            b->w = world_New(w->Seed);
            go_spawn(bakeLoop, b);
        }
    }
    return c;
}

void game_chunk_free(gameChunk *ch) {
    if (!ch) {
        return;
    }
    for (int i = 0; i < ch->things.len; i++) {
        if (ch->sprites[i] && !world_Thing_SpriteShared(&ch->things.data[i])) {
            art_Sprite_free(ch->sprites[i]);
        }
    }
    free(ch->sprites);
    vec_free(&ch->things);
    free(ch);
}

static void drainDone(GameChunks *c) {
    gameBaked b;
    while (chan_try_recv(c->done, &b)) {
        game_chunk_free(b.ch);
    }
}

// free stops the bakers first: each may be mid-bake or blocked handing a chunk back, so keep draining while asking.
void game_Chunks_free(GameChunks *c) {
    if (!c) {
        return;
    }
    if (c->threaded) {
        gameBakeReq quit = {{0, 0}, true};
        for (int i = 0; i < game_bakers; i++) {
            while (!chan_try_send(c->req, &quit)) {
                drainDone(c);
                sched_yield();
            }
        }
        int n = 0, one;
        while (n < game_bakers) {
            if (chan_try_recv(c->exited, &one)) {
                n++;
            } else {
                drainDone(c);
                sched_yield();
            }
        }
        drainDone(c);
        chan_free(c->req);
        chan_free(c->done);
        chan_free(c->exited);
    }
    for (size_t i = 0; i < c->m.cap; i++) {
        if (map_used(&c->m, i)) {
            game_chunk_free(((gameChunk **)map_val(&c->m, i))[0]);
        }
    }
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < c->dead[k].len; i++) {
            game_chunk_free(c->dead[k].data[i]);
        }
        vec_free(&c->dead[k]);
    }
    for (int i = 0; i < c->warm.len; i++) {
        world_World_free(c->warm.data[i]);
    }
    vec_free(&c->warm);
    map_free(&c->m);
    map_free(&c->pending);
    vec_free(&c->queue);
    free(c);
}

static gameChunk *lookup(const GameChunks *c, int cx, int cy) {
    gameKey k = {cx, cy};
    gameChunk **v = map_get(&c->m, &k);
    return v ? v[0] : NULL;
}

static void put(GameChunks *c, int cx, int cy, gameChunk *ch) {
    gameKey k = {cx, cy};
    ((gameChunk **)map_put(&c->m, &k, NULL))[0] = ch;
}

// Prefetch asks a background baker for a chunk; if the queue is full it simply tries again next frame.
void game_Chunks_Prefetch(GameChunks *c, int cx, int cy) {
    gameKey k = {cx, cy};
    gameChunk *ch = lookup(c, cx, cy);
    if (ch != NULL) {
        ch->used = c->frame; // the ring counts as in use, or eviction would throw it away and re-bake it forever
        return;
    }
    if (map_get(&c->pending, &k)) {
        return;
    }
    gameBakeReq r = {{cx, cy}, false};
    if (c->threaded ? chan_try_send(c->req, &r) : c->queue.len < 64) {
        if (!c->threaded) {
            vec_push(&c->queue, r);
        }
        ((bool *)map_put(&c->pending, &k, NULL))[0] = true;
    }
}

// Collect adopts finished background bakes without blocking; with no threads it bakes the oldest two requests itself.
void game_Chunks_Collect(GameChunks *c) {
    if (!c->threaded) {
        int baked = 0, i = 0;
        for (; i < c->queue.len && baked < 2; i++) {
            gameBakeReq r = c->queue.data[i];
            gameKey k = {r.k[0], r.k[1]};
            map_del(&c->pending, &k);
            if (lookup(c, r.k[0], r.k[1]) == NULL) {
                gameChunk *ch = game_bake(c->w, r.k[0], r.k[1]);
                ch->used = c->frame;
                put(c, r.k[0], r.k[1], ch);
                baked++;
            }
        }
        memmove(c->queue.data, c->queue.data + i, sizeof(gameBakeReq) * (size_t)(c->queue.len - i));
        c->queue.len -= i;
        return;
    }
    gameBaked b;
    while (chan_try_recv(c->done, &b)) {
        gameKey k = {b.k[0], b.k[1]};
        map_del(&c->pending, &k);
        if (lookup(c, b.k[0], b.k[1]) == NULL) {
            b.ch->used = c->frame;
            put(c, b.k[0], b.k[1], b.ch);
        } else {
            game_chunk_free(b.ch);
        }
    }
}

gameChunk *game_Chunks_get(GameChunks *c, int cx, int cy) {
    gameChunk *ch = lookup(c, cx, cy);
    if (ch == NULL) {
        ch = game_bake(c->w, cx, cy);
        put(c, cx, cy, ch);
        c->SyncBakes++;
    }
    ch->used = c->frame;
    return ch;
}

// peek returns a chunk only if it is already baked, so background systems never force extra baking.
gameChunk *game_Chunks_peek(const GameChunks *c, int cx, int cy) { return lookup(c, cx, cy); }

// Evict drops chunks unseen for a while so an endless walk keeps memory flat.
void game_Chunks_Evict(GameChunks *c) {
    c->frame++;
    if (c->m.len < 640) { // the prefetch ring alone is ~400 chunks; at ~60 KB each this stays near 40 MB
        return;
    }
    if (c->frame % 16 != 0) {
        return; // walking every slot of the map each tick was 2% of a frame, and a chunk may as well wait a moment
    }
    VEC(gameKey) gone = {0};
    for (size_t i = 0; i < c->m.cap; i++) {
        if (map_used(&c->m, i) && c->frame - ((gameChunk **)map_val(&c->m, i))[0]->used > 90) {
            vec_push(&gone, ((const gameKey *)map_key(&c->m, i))[0]);
        }
    }
    for (int i = 0; i < gone.len; i++) {
        vec_push(&c->dead[0], lookup(c, gone.data[i].x, gone.data[i].y));
        map_del(&c->m, &gone.data[i]);
    }
    vec_free(&gone);
}

// ageDead frees chunks evicted two frames ago; called once a Draw, so last frame's hits never point into freed sprites.
void game_Chunks_ageDead(GameChunks *c) {
    for (int i = 0; i < c->dead[1].len; i++) {
        game_chunk_free(c->dead[1].data[i]);
    }
    vec_clear(&c->dead[1]);
    gameChunk **data = c->dead[1].data;
    int cap = c->dead[1].cap;
    c->dead[1] = c->dead[0];
    c->dead[0].data = data;
    c->dead[0].len = 0;
    c->dead[0].cap = cap;
}

int game_Chunks_Len(const GameChunks *c) { return (int)c->m.len; }

static int wrap(int a, int b) { return (a % b + b) % b; }

// tracksHeading turns the dinosaur prints the way furthest from every trail, so no path wears them away.
static double tracksHeading(World *w, const WorldLandmark *l) {
    WorldSegs segs = world_World_Segments(w, l->X - 180, l->Y - 180, l->X + 180, l->Y + 180);
    double best = -1, heading = 0;
    for (int i = 0; i < 16; i++) {
        double a = (i + (double)(l->Var >> 20 & 15) / 16) * M_PI / 8, near = 1e9;
        for (int d = 30; d <= 160; d += 26) {
            near = fmin(near, world_SegDist(segs.data, segs.len, l->X + cos(a) * d, l->Y + sin(a) * d));
        }
        if (near > best) {
            best = near;
            heading = a;
        }
    }
    vec_free(&segs);
    return heading;
}

// placeFloor is the ground a rare place lays down: a ruin's paving, a hot spring's pool. Painted like a trail, so it
// turns with the view and the walker stands on it.
static bool placeFloor(const WorldLandmark *l, int wx, int wy, ArtKind kind, Color *c) {
    double dx = (double)wx - l->X, dy = (double)wy - l->Y;
    if (l->Kind == world_LTracks) {
        if (kind != art_KSlick) {
            return false; // pressed into mud that turned to stone: never across sand, water or a trail
        }
        // a line of three-toed prints walking off from the junction, left and right feet in turn
        double ux = cos(l->FX), uy = sin(l->FX); // bake set FX to the heading
        double along = dx * ux + dy * uy, across = -dx * uy + dy * ux;
        int k = (int)floor((along - 18) / 20);
        if (k < 0 || k > 8) {
            return false;
        }
        double pa = along - 18 - k * 20 - 9, pc = across - (k % 2 ? 4 : -4); // this print's own frame
        bool heel = pa > -4 && pa < 0.5 && fabs(pc) < 2.2;
        bool toe = pa >= 0 && pa < 8.5 && (fabs(pc) < 1.1 || fabs(pc - pa * 0.65) < 1.1 || fabs(pc + pa * 0.65) < 1.1);
        if (!heel && !toe) {
            return false;
        }
        c[0] = art_Darken(c[0], pa > 6 || pa < -3 ? 0.3 : 0.45); // deepest where the foot pressed hardest
        return true;
    }
    if (l->Kind == world_LSpring) {
        static const Color pool[4] = {
            {0x3f, 0x8f, 0x98, 255}, {0x5c, 0xb8, 0xb4, 255}, {0x8e, 0xdc, 0xcc, 255}, {0xd2, 0xf4, 0xe8, 255}};
        double d = hypot(dx, dy) + (art_Noise(l->Var, (double)wx / 5, (double)wy / 5) - 0.5) * 3;
        if (d < world_SpringR) {
            double v = art_Noise(l->Var + 1, (double)wx / 4, (double)wy / 3);
            c[0] = d > world_SpringR - 1.4 ? pool[3] : pool[v > 0.62 ? 2 : v < 0.36 ? 0 : 1];
        } else if (d < world_SpringR + 2.6) {
            uint64_t h = art_Hash(l->Var + 2, wx / 3, wy / 2);
            c[0] = art_Ramp_Pick(&art_Stone, h % 4 == 0 ? 0.3 : 0.5 + (double)(h >> 8 & 63) / 180, wx, wy, 0.2);
        } else if (d < world_SpringR + 8 && art_Bayer(wx, wy) > (d - world_SpringR - 2.6) / 5.4) {
            c[0] = art_Ramp_Pick(&art_Dirt, 0.5, wx, wy, 0.4); // the snow has melted back from the warmth
        } else {
            return false;
        }
        return true;
    }
    if (l->Kind == world_LRuin) {
        dy -= world_RuinDY;
        double edge = fmax(fabs(dx) / 34, fabs(dy) / 23);
        int off = wrap(floor_div(wy, 6), 2) * 5;
        uint64_t h = art_Hash(l->Var + 7, floor_div(wx + off, 10), floor_div(wy, 6));
        if (edge > 1 || h % 100 < (edge > 0.7 ? 55u : 10u)) {
            return false; // slabs are missing, more of them toward the edge
        }
        bool joint = wrap(wx + off, 10) == 0 || wrap(wy, 6) == 0;
        c[0] = art_Ramp_Pick(&art_Stone, 0.56 + (double)(h >> 8 & 63) / 250 - (joint ? 0.22 : 0), wx, wy, 0.2);
        return true;
    }
    return false;
}

static Color deckColor(int style, double along, double across, double w, int wx, int wy) {
    double e = fabs(across) / (w / 2);
    if (style == world_BStones) {
        return art_Ramp_Pick(&art_Stone, 0.7 - e * 0.25, wx, wy, 0.15);
    }
    if (style == world_BNatural) {
        return art_Ramp_Pick(&art_Slick, 0.7 - e * 0.3, wx, wy, 0.25); // worn smooth: no joints
    }
    if (style == world_BArch) {
        bool joint = fmod(along + (fmod(floor(across + 10), 2) > 0.5 ? 2.5 : 0), 5) < 1 || fmod(across + 20, 3) < 0.6;
        return art_Ramp_Pick(&art_Stone, 0.66 - e * 0.12 - (joint ? 0.18 : 0), wx, wy, 0.15);
    }
    // dark gaps between the boards, so a deck seen end-on still reads as planks rather than trail
    if (fmod(along, 3) < 0.8) {
        return art_Bark.data[1];
    }
    return art_Ramp_Pick(&art_Bark, 0.78 - e * 0.18, wx, wy, 0.2);
}

// onStone: stepping stones lie every few px along their line, each nudged a little so the row looks laid by hand
static bool onStone(const WorldBridge *b, double along, double across) {
    uint64_t seed = (uint64_t)(int64_t)floor(b->AX * 7 + b->AY);
    double k = floor(along / 4.5);
    double c = k * 4.5 + 2.2 + (double)(art_Hash(seed, (int)k, 1) % 10) / 10 - 0.5;
    double cs = (double)(art_Hash(seed, (int)k, 2) % 10) / 10 - 0.5;
    return hypot((along - c) / 1.7, (across - cs) / 1.9) < 1;
}

// decks paints each bridge into the chunk like paving, at its own height, and lines its sides with rails.
static void decks(World *w, gameChunk *ch, int x0, int y0) {
    enum { CS = game_CS };
    int n = world_World_Bridges(w, x0, y0, x0 + CS, y0 + CS, ch->brs, world_BridgesMax);
    for (int b = 0; b < n; b++) {
        const WorldBridge *br = &ch->brs[b];
        for (int y = 0; y < CS; y++) {
            for (int x = 0; x < CS; x++) {
                int i = y * CS + x;
                double deck, along, across;
                if (!world_Bridge_Hit(br, x0 + x, y0 + y, &deck, &along, &across) ||
                    (br->Style == world_BStones && !onStone(br, along, across))) {
                    continue;
                }
                ch->surf[i] = (float)fmax((double)ch->surf[i], deck);
                ch->depth[i] = fminf(ch->depth[i], -0.5f);
                ch->rime[i] = 0;
                ch->deck[i] = (uint8_t)(b + 1);
                ch->col[i] = deckColor(br->Style, along, across, br->W, x0 + x, y0 + y);
            }
        }
        if (br->Style == world_BStones || br->Style == world_BNatural) {
            continue; // stepping stones and a rock span have no rails
        }
        // a 2 px slice every 1.6 px leaves no gap at any angle with half the things a 1 px one needs; posts every 6 px
        // and at the far end
        double ux = (br->BX - br->AX) / br->L, uy = (br->BY - br->AY) / br->L;
        for (int side = -1; side <= 1; side += 2) {
            double off = (br->W / 2 - 0.6) * side;
            int px = INT_MIN, py = INT_MIN;
            for (int k = 0; 1.5 + 1.6 * k <= br->L - 1.5; k++) {
                double a = 1.5 + 1.6 * k;
                bool post = br->Style == world_BPlank && (fmod(a, 6) < 1.6 || a > br->L - 3.1);
                WorldThing t = {.Kind = world_Rail,
                                .Var = (uint64_t)(br->Style == world_BArch) | (uint64_t)post << 1,
                                .WX = (int)floor(br->AX + ux * a - uy * off),
                                .WY = (int)floor(br->AY + uy * a + ux * off)};
                if (t.WX >= x0 && t.WX < x0 + CS && t.WY >= y0 && t.WY < y0 + CS && (t.WX != px || t.WY != py)) {
                    vec_push(&ch->things, t);
                }
                px = t.WX;
                py = t.WY;
            }
        }
    }
}

// bake reads only the pure world function (with a margin for slopes), so a chunk never depends on its neighbours or on
// visit order.
gameChunk *game_bake(World *w, int cx, int cy) {
    enum { m = 2, side = game_CS + 2 * m, CS = game_CS };
    int x0 = cx * CS, y0 = cy * CS;
    // the scratch is ~400 KB: on the heap, since baker and pool threads have small stacks
    double *gh = xmalloc(sizeof(double) * side * side);
    ArtSample *smp = xmalloc(sizeof(ArtSample) * CS * CS);
    WorldTheme *thm = xmalloc(sizeof(WorldTheme) * CS * CS);
    // in 4x4 blocks of the world's grid, so each block's four corners are looked up once rather than once a row
    for (int by = floor_div(y0 - m, 4) * 4 - (y0 - m); by < side; by += 4) {
        for (int bx = floor_div(x0 - m, 4) * 4 - (x0 - m); bx < side; bx += 4) {
            for (int y = imax(by, 0); y < imin(by + 4, side); y++) {
                for (int x = imax(bx, 0); x < imin(bx + 4, side); x++) {
                    WorldTheme th;
                    ArtSample s = world_World_At(w, x0 + x - m, y0 + y - m, &th);
                    gh[y * side + x] = s.H;
                    if (x >= m && y >= m && x < CS + m && y < CS + m) {
                        smp[(y - m) * CS + (x - m)] = s;
                        thm[(y - m) * CS + (x - m)] = th;
                    }
                }
            }
        }
    }
    WorldSegs segs =
        world_World_Segments(w, (double)(x0 - 8), (double)(y0 - 8), (double)(x0 + CS + 8), (double)(y0 + CS + 8));
    gameChunk *ch = xcalloc(1, sizeof *ch);
    WorldLandmark floors[4];
    int nfloors = 0;
    for (int ly = floor_div(y0 - 180, world_LmH); ly <= floor_div(y0 + CS + 180, world_LmH); ly++) {
        for (int lx = floor_div(x0 - 180, world_LmW); lx <= floor_div(x0 + CS + 180, world_LmW); lx++) {
            WorldLandmark l = world_World_Landmark(w, lx, ly);
            if ((l.Kind == world_LSpring || l.Kind == world_LRuin || l.Kind == world_LTracks) && nfloors < 4 &&
                l.X > x0 - 180 && l.X < x0 + CS + 180 && l.Y > y0 - 180 && l.Y < y0 + CS + 180) {
                if (l.Kind == world_LTracks) {
                    l.FX = tracksHeading(w, &l);
                }
                floors[nfloors++] = l;
            }
        }
    }
    for (int y = 0; y < CS; y++) {
        for (int x = 0; x < CS; x++) {
            int i = y * CS + x;
            ArtSample s = smp[i];
            ch->surf[i] = (float)fmax(s.H, s.WaterH);
            ch->depth[i] = (float)(s.WaterH - s.H);
            ch->kind[i] = s.Kind;
            if (s.WaterH > s.H) {
                ch->wn[i] = (float)art_WaterNoise(x0 + x, y0 + y);
            }
            if (s.WaterH <= s.H) {
                if (s.Kind == art_KGrass || s.Kind == art_KMeadow) {
                    ch->rime[i] = f2u8(255 * fmax(0, fmin(1, (thm[i].Cold - 0.1) / 0.35)));
                }
                int gi = (y + m) * side + x + m;
                double dx = gh[gi + 2] - gh[gi - 2], dy = gh[gi + 2 * side] - gh[gi - 2 * side];
                ch->col[i] = art_LandColor(s, x0 + x, y0 + y, dx, dy);
                if (segs.len > 0) {
                    double fx = (double)(x0 + x), fy = (double)(y0 + y);
                    double d = world_SegDist(segs.data, segs.len, fx, fy), pw = world_World_PathWidth(w, fx, fy);
                    if (d < pw && s.Kind == art_KSnow) {
                        // trampled snow, not bare earth
                        ch->col[i] = art_Ramp_Pick(&art_Snow, d / pw * 0.15 + 0.42, x0 + x, y0 + y, 0.2);
                    } else if (d < pw) {
                        ch->col[i] = art_PathColor(thm[i].Gold, thm[i].Wood, x0 + x, y0 + y, dx, dy, d / pw);
                    } else if (d < pw + 1.3) {
                        ch->col[i] = art_Darken(ch->col[i], 0.25); // trodden fringe where grass meets the trail
                    }
                }
                for (int f = 0; f < nfloors; f++) {
                    placeFloor(&floors[f], x0 + x, y0 + y, s.Kind, &ch->col[i]);
                }
            }
        }
    }
    free(gh);
    free(smp);
    free(thm);
#define INSIDE(t) ((t).WX >= x0 && (t).WX < x0 + CS && (t).WY >= y0 && (t).WY < y0 + CS)
    for (int ly = floor_div(y0, world_LmH) - 1; ly <= floor_div(y0 + CS, world_LmH) + 1; ly++) {
        for (int lx = floor_div(x0, world_LmW) - 1; lx <= floor_div(x0 + CS, world_LmW) + 1; lx++) {
            WorldLandmark l = world_World_Landmark(w, lx, ly);
            WorldThings ts = world_Landmark_Things(&l);
            for (int i = 0; i < ts.len; i++) {
                if (INSIDE(ts.data[i])) {
                    if (ts.data[i].Kind == world_Signpost) {
                        ts.data[i].Var = world_World_SignVar(w, &l); // which way its boards point
                    }
                    vec_push(&ch->things, ts.data[i]);
                }
            }
            vec_free(&ts);
        }
    }
    for (int dy = floor_div(y0, world_DockH) - 1; dy <= floor_div(y0 + CS, world_DockH) + 1; dy++) {
        for (int dx = floor_div(x0, world_DockW) - 1; dx <= floor_div(x0 + CS, world_DockW) + 1; dx++) {
            WorldThing dk, bt;
            if (world_World_Dock(w, dx, dy, &dk, &bt)) {
                double x, y, ux, uy;
                game_dockShore(dk, &x, &y, &ux, &uy);
                // a lantern on the bank beside the dock, so a boat is easy to find after dark
                WorldThing lt = {.Kind = world_Lantern,
                                 .Var = dk.Var,
                                 .WX = (int)(-uy * 8 + -ux * 3 + x),
                                 .WY = (int)(ux * 8 + -uy * 3 + y)};
                const WorldThing three[3] = {dk, bt, lt};
                for (int i = 0; i < 3; i++) {
                    if (INSIDE(three[i])) {
                        vec_push(&ch->things, three[i]);
                    }
                }
            }
        }
    }
    // a cell's thing stays inside its cell, so only cells overlapping the chunk can add one
    for (int cy2 = floor_div(y0, world_CellH); cy2 <= floor_div(y0 + CS - 1, world_CellH); cy2++) {
        for (int cx2 = floor_div(x0, world_CellW); cx2 <= floor_div(x0 + CS - 1, world_CellW); cx2++) {
            WorldThing t = world_World_CellOn(w, cx2, cy2, segs.data, segs.len);
            if (t.Kind != world_None && INSIDE(t)) {
                vec_push(&ch->things, t);
            }
        }
    }
    // over bare slickrock a trail wears no path, so little cairns mark it, each in sight of the next, as in canyon
    // country; the junction's own cairn is bigger
    for (int i = 0; i < segs.len; i++) {
        WorldSeg sg = segs.data[i];
        uint64_t h = art_Hash(w->Seed + 37, (int)sg.AX, (int)sg.AY); // from the point, so every chunk agrees
        double len = hypot(sg.BX - sg.AX, sg.BY - sg.AY);
        if (h % 5 >= 2 || len < 1) {
            continue;
        }
        double side = h & 8 ? 6 : -6;
        WorldThing t = {.Kind = world_RouteCairn,
                        .Var = h,
                        .WX = (int)(sg.AX - (sg.BY - sg.AY) / len * side),
                        .WY = (int)(sg.AY + (sg.BX - sg.AX) / len * side),
                        .Shadow = true};
        if (INSIDE(t) && world_World_AtF(w, t.WX, t.WY, NULL).Kind == art_KSlick) {
            vec_push(&ch->things, t);
        }
    }
#undef INSIDE
    vec_free(&segs);
    decks(w, ch, x0, y0);
    for (int i = 0; i < ch->things.len; i++) {
        WorldThing *t = &ch->things.data[i];
        if (t->Kind != world_Dock && t->Kind != world_Boat && world_World_Sample(w, t->WX, t->WY).Kind == art_KSnow) {
            t->Snowy = true; // landmarks in the snow get capped too
        }
    }
    ch->peak = ch->surf[0];
    for (int i = 1; i < game_CS * game_CS; i++) {
        ch->peak = fmaxf(ch->peak, ch->surf[i]);
    }
    ch->sprites = xcalloc((size_t)(ch->things.len ? ch->things.len : 1), sizeof(ArtSprite *));
    for (int i = 0; i < ch->things.len; i++) {
        if (!game_isAnimal(ch->things.data[i].Kind)) {
            ch->sprites[i] = world_Thing_Sprite(&ch->things.data[i],
                                                ""); // growing a tree costs ~2 ms, so do it here, off the main thread
        }
    }
    return ch;
}

// at returns the baked pixel for world coordinates.
gameChunk *game_Chunks_at(GameChunks *c, int wx, int wy, int *i) {
    int cx = floor_div(wx, game_CS), cy = floor_div(wy, game_CS);
    i[0] = (wy - cy * game_CS) * game_CS + (wx - cx * game_CS);
    return game_Chunks_get(c, cx, cy);
}

typedef struct {
    World **ws;
    const gameKey *keys;
    gameChunk **out;
    int nkeys, n;
} warmJob;

// each worker takes a run of neighbouring keys, so its world works out the landmarks and trails of one patch, not all
static void warmWorker(void *ctx, int i) {
    const warmJob *j = ctx;
    for (int k = i * j->nkeys / j->n; k < (i + 1) * j->nkeys / j->n; k++) {
        j->out[k] = game_bake(j->ws[i], j->keys[k].x, j->keys[k].y);
    }
}

// Warm bakes every missing chunk in the given ranges at once, across all cores, each baker with its own world.
void game_Chunks_Warm(GameChunks *c, int cx0, int cx1, int cy0, int cy1) {
    VEC(gameKey) keys = {0};
    for (int cy = cy0; cy <= cy1; cy++) {
        for (int cx = cx0; cx <= cx1; cx++) {
            if (lookup(c, cx, cy) == NULL) {
                vec_push(&keys, ((gameKey){cx, cy}));
            }
        }
    }
    if (keys.len == 0) {
        return;
    }
    gameChunk **out = xcalloc((size_t)keys.len, sizeof(gameChunk *));
    int n = imax(1, num_cpu());
    while (n > 1 && c->warm.len < n) {
        vec_push(&c->warm, world_New(c->w->Seed));
    }
    // no threads: the main world has already seen this land
    warmJob j = {n > 1 ? c->warm.data : &c->w, keys.data, out, keys.len, n};
    parallel_for(j.n, warmWorker, &j);
    for (int k = 0; k < keys.len; k++) {
        out[k]->used = c->frame;
        put(c, keys.data[k].x, keys.data[k].y, out[k]);
    }
    free(out);
    vec_free(&keys);
}
