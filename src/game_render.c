#include "game_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define waterCycle 8.0 // seconds per water animation loop

GameRenderer *game_NewRenderer(int w, int h) {
    GameRenderer *r = xcalloc(1, sizeof *r);
    r->Img = image_new(rect(0, 0, w, h));
    r->depth = xcalloc(1, sizeof *r->depth);
    r->depth->W = w;
    r->depth->Row = xcalloc((size_t)w * (size_t)h + 1, sizeof(int32_t));
    return r;
}

void game_Renderer_free(GameRenderer *r) {
    if (!r) {
        return;
    }
    image_free(r->Img);
    image_free(r->prev);
    image_free(r->held);
    image_free(r->ground);
    art_Depth_free(r->depth);
    free(r);
}

// spriteKey is memcmp'd as a map key, so it is zeroed before filling and holds its frame inline.
typedef struct {
    uint64_t v;
    WorldKind kind;
    bool autumn;
    bool snowy;
    char frame[13];
} spriteKey;

typedef struct {
    ArtSprite *s;
    bool shared;
} cached;

gameSpriteCache *game_newSpriteCache(void) {
    gameSpriteCache *c = xcalloc(1, sizeof *c);
    map_init(&c->m, sizeof(spriteKey), sizeof(cached));
    return c;
}

static void dropAll(gameSpriteCache *c, bool now) {
    for (size_t i = 0; i < c->m.cap; i++) {
        if (!map_used(&c->m, i)) {
            continue;
        }
        cached *v = map_val(&c->m, i);
        if (v->shared || v->s == NULL) {
            continue;
        }
        if (now) {
            art_Sprite_free(v->s);
        } else {
            vec_push(&c->dead[0], v->s);
        }
    }
    map_clear(&c->m);
}

// age frees sprites dropped two frames ago; once a Draw, like the chunk graveyard.
void game_spriteCache_age(gameSpriteCache *c) {
    for (int i = 0; i < c->dead[1].len; i++) {
        art_Sprite_free(c->dead[1].data[i]);
    }
    ArtSprite **data = c->dead[1].data;
    int cap = c->dead[1].cap;
    c->dead[1] = c->dead[0];
    c->dead[0].data = data;
    c->dead[0].len = 0;
    c->dead[0].cap = cap;
}

void game_spriteCache_free(gameSpriteCache *c) {
    if (!c) {
        return;
    }
    dropAll(c, true);
    game_spriteCache_age(c);
    game_spriteCache_age(c);
    vec_free(&c->dead[0]);
    vec_free(&c->dead[1]);
    map_free(&c->m);
    free(c);
}

const ArtSprite *game_spriteCache_get(gameSpriteCache *c, WorldThing t, const char *frame) {
    spriteKey k;
    memset(&k, 0, sizeof k);
    k.kind = t.Kind;
    k.v = t.Var;
    k.autumn = t.Autumn;
    k.snowy = t.Snowy;
    strncpy(k.frame, frame, sizeof k.frame - 1);
    if (t.Kind >= world_Deer) {
        k.v = 0; // creatures share art per frame
    }
    cached *v = map_get(&c->m, &k);
    if (v) {
        return v->s;
    }
    if (c->m.len > 6000) {
        dropAll(c, false);
    }
    cached n = {world_Thing_Sprite(&t, frame), world_Thing_SpriteShared(&t)};
    ((cached *)map_put(&c->m, &k, NULL))[0] = n;
    return n.s;
}

// swayAmp is how much each kind bends: grasses whip, trunks barely move.
static double swayAmp(WorldKind k) {
    switch (k) {
    case world_Broadleaf:
    case world_Conifer:
        return 1.6;
    case world_Bush:
        return 0.8;
    case world_Tuft:
    case world_Flowers:
    case world_Reeds:
        return 2.2;
    default:
        return 0;
    }
}

static int viewOY(const Game *g, int h) { return (int)round(g->camY * art_Squash + (-g->camZ)) - h / 2; }

// Warm bakes every chunk a w×h view around the camera needs, in parallel, so the first frame doesn't stall.
void game_Game_Warm(Game *g, int w, int h) {
    int ox = (int)round(g->camX) - w / 2;
    int oy = viewOY(g, h);
    int near = (int)((double)(oy + h + game_maxRise) / art_Squash) + 2;
    game_Chunks_Warm(g->Chunks, floor_div(ox - 40, game_CS), floor_div(ox + w + 40, game_CS),
                     floor_div((int)((double)(oy - game_maxRise) / art_Squash) - 2, game_CS), floor_div(near, game_CS));
}

// same compares things by kind and place, since flags like Snowy are added when a chunk bakes.
bool game_same(WorldThing a, WorldThing b) { return a.Kind == b.Kind && a.WX == b.WX && a.WY == b.WY; }

#define hazeFrom 50.0  // ground this far below the camera's ground starts to fade
#define hazeSpan 120.0 // and over this much more reaches the full haze
#define hazeFull 128   // of 256: at most half way to the haze colour, so far land keeps its own colours
static const uint8_t hazeRGB[3] = {0xC4, 0xB4, 0xCC};

// hazeOf is how hazy something standing on ground of height h looks from ground at camZ.
static int hazeOf(double camZ, double h, int full) {
    return iclamp((int)((camZ - h - hazeFrom) * full / hazeSpan), 0, full);
}

// hazeMost is the haze's strength where the walker stands: dry air is clear, so canyon walls keep their colour.
static int hazeMost(const Game *g) { return (int)(hazeFull * (1 - 0.7 * g->dry)); }

static inline void hazePx(uint8_t *px, int k) {
    for (int c = 0; c < 3; c++) {
        px[c] = (uint8_t)(px[c] + (((int)hazeRGB[c] - px[c]) * k >> 8));
    }
}

typedef struct {
    const Game *g;
    Image *img;
    const ArtDepth *d;
    int oy;
} hazeJob;

// hazeBand fades land and water far below the walker, so a highland's rim looks out over the lowland; each pixel's
// ground height comes back out of its world row and where that row landed on screen.
static void hazeBand(void *ctx, int y0, int y1) {
    const hazeJob *j = ctx;
    int W = rect_dx(j->img->rect);
    // in quarter px and whole numbers: this touches every pixel, and nearly all of them only need the one comparison
    int cam4 = (int)(j->g->camZ * 4), from4 = (int)(hazeFrom * 4), span4 = (int)(hazeSpan * 4);
    int full = hazeMost(j->g);
    for (int y = y0; y < y1; y++) {
        const int32_t *rows = j->d->Row + (size_t)y * (size_t)W;
        uint8_t *px = j->img->pix + (size_t)y * (size_t)j->img->stride;
        int line4 = cam4 - from4 + 4 * (j->oy + y);
        for (int x = 0; x < W; x++) {
            int below4 = line4 - rows[x] * 3; // 3 quarters: a world row is art_Squash of a screen row
            if (below4 > 0) {
                hazePx(px + x * 4, imin(full, below4 * full / span4));
            }
        }
    }
}

// gameHole is the gap leaves in front of the walker or the dog thin to: a solid middle and a dithered rim.
typedef struct {
    int x, y, r;   // its middle on screen, and radius across
    double squash; // rows count this much toward the radius: under 1 stretches it up a standing walker
    int after;     // only what is drawn after this one in the frame's order, which stands in front of it
} gameHole;

// holeK is how open a hole is at (x, y): 1 in the middle, 0 past its rim.
static double holeK(const gameHole *h, int x, int y) {
    double dx = x - h->x, dy = (double)(y - h->y) * h->squash;
    return fmax(0, fmin(1, ((double)h->r + 1.5 - sqrt(dx * dx + dy * dy)) / 3));
}

// reaches says whether drawable i is leaves standing in front of the hole and near enough to cover some of it.
static bool reaches(const gameHole *h, const gameDrawable *e, int i) {
    int sw = rect_dx(e->s->Img->rect), top = e->y - e->s->AY, reach = h->r + 2 + (int)ceil(fabs(e->sway));
    return e->leafy && i > h->after && abs(e->x - h->x) < sw + reach && top - reach < h->y + 2 * reach &&
           top + rect_dy(e->s->Img->rect) + reach > h->y - 2 * reach;
}

static bool holed(const gameHole *hs, int nh, int x, int y) {
    for (int k = 0; k < nh; k++) {
        if (holeK(&hs[k], x, y) > art_Bayer(x, y)) {
            return true;
        }
    }
    return false;
}

// blitRows draws only rows y0..y1 of the frame, so bands of the frame can be drawn at once on separate cores; leaves
// skip the pixels inside the holes they are given rather than drawing anything twice.
static void blitRows(Image *dst, const ArtDepth *d, const gameDrawable *e, int cut, int y0, int y1, const gameHole *hs,
                     int nh) {
    const ArtSprite *s = e->s;
    int sw = rect_dx(s->Img->rect), sh = rect_dy(s->Img->rect);
    int W = rect_dx(dst->rect), H = rect_dy(dst->rect);
    const uint8_t *src = s->Img->pix;
    uint8_t *out = dst->pix;
    double bend = e->sway * sin(e->phase);
    // straight into the pixel slices: this loop is most of the frame
    for (int sy = imax(0, y0 - e->y + s->AY); sy < imin(sh, y1 - e->y + s->AY); sy++) {
        int y = e->y + sy - s->AY;
        if (y < 0 || y >= H || y >= cut) {
            continue;
        }
        int shear = 0;
        if (bend != 0 && sy < s->AY) {
            // shear: the top bends most, the base stays planted
            double k = (double)(s->AY - sy) / (double)s->AY;
            shear = (int)round(bend * k * k);
        }
        int srow = sy * s->Img->stride;
        int drow = y * dst->stride;
        const int32_t *rows = d->Row + (size_t)y * (size_t)W;
        for (int sx = 0; sx < sw; sx++) {
            int si = srow + sx * 4;
            if (src[si + 3] == 0) {
                continue;
            }
            int dx = sx - s->AX;
            if (e->flip) {
                dx = s->AX - sx;
            }
            int x = e->x + dx + shear;
            if (x < 0 || x >= W || (int)rows[x] > e->row || (nh > 0 && holed(hs, nh, x, y))) {
                continue;
            }
            memcpy(out + drow + x * 4, src + si, 4);
            if (e->haze > 0) {
                hazePx(out + drow + x * 4, e->haze);
            }
        }
    }
}

// mask is Go's map[image.Point]bool for one sprite's screen footprint.
typedef struct {
    int x0, y0, w, h;
    uint8_t *bits;
} mask;

static bool maskHas(const mask *m, int x, int y) {
    if (m == NULL || m->bits == NULL) {
        return false;
    }
    x -= m->x0;
    y -= m->y0;
    return x >= 0 && y >= 0 && x < m->w && y < m->h && m->bits[y * m->w + x];
}

typedef struct {
    Point p;
    Color c;
} hiddenPx;

// silhouette shows the walker (or dog) through trees and hills that cover them: their own colours, faded into the cover
// and ringed in plum, so facing and stride still read and they are never lost in a wood.
static mask silhouette(Image *img, const gameDrawable *e, int below, const mask *skip, const gameHole *hs, int nhs) {
    const ArtSprite *s = e->s;
    int bw = rect_dx(s->Img->rect), bh = rect_dy(s->Img->rect);
    int span = bw + abs(s->AX) + 1;
    mask mine = {e->x - span, e->y - s->AY - 1, 2 * span + 1, bh + 2, NULL};
    mine.bits = xcalloc((size_t)mine.w * (size_t)mine.h, 1);
    hiddenPx *hidden = xmalloc(sizeof(hiddenPx) * (size_t)(bw * bh + 1));
    int nh = 0;
    for (int sy = 0; sy < bh; sy++) {
        for (int sx = 0; sx < bw; sx++) {
            Color c = image_at(s->Img, sx, sy);
            if (c.a == 0) {
                continue;
            }
            int dx = sx - s->AX;
            if (e->flip) {
                dx = s->AX - sx;
            }
            Point p = pt(e->x + dx, e->y + sy - s->AY);
            mine.bits[(p.y - mine.y0) * mine.w + (p.x - mine.x0)] = 1;
            if (p.y >= below) {
                continue;
            }
            Color o = image_at(img, p.x, p.y);
            bool open = false; // the leaves left in a hole's dithered rim stay leaves: a ghost there would ring it
            for (int k = 0; k < nhs && !open; k++) {
                double hk = holeK(&hs[k], p.x, p.y);
                open = hk > 0 && hk <= art_Bayer(p.x, p.y);
            }
            if (pt_in(p, img->rect) && memcmp(&o, &c, sizeof c) != 0 && !maskHas(skip, p.x, p.y) && !open) {
                hidden[nh++] = (hiddenPx){p, c};
            }
        }
    }
    const Color ring = {0x3a, 0x26, 0x3e, 255};
    // each hidden pixel only touches its own pixel and ring pixels outside the sprite, so Go's map order can't matter
    for (int i = 0; i < nh; i++) {
        Point p = hidden[i].p;
        Color c = hidden[i].c;
        Color o = image_at(img, p.x, p.y);
        // lifted a touch toward cream, so a dark cloak still reads against dark leaves
        c = (Color){game_lerp8(c.r, 0xfc, 0.25), game_lerp8(c.g, 0xec, 0.25), game_lerp8(c.b, 0xc8, 0.25), 255};
        image_set(img, p.x, p.y,
                  (Color){game_lerp8(o.r, c.r, 0.7), game_lerp8(o.g, c.g, 0.7), game_lerp8(o.b, c.b, 0.7), 255});
        static const int n4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
            Point q = pt(p.x + n4[k][0], p.y + n4[k][1]);
            if (!maskHas(&mine, q.x, q.y) && pt_in(q, img->rect)) {
                Color oo = image_at(img, q.x, q.y);
                image_set(img, q.x, q.y,
                          (Color){game_lerp8(oo.r, ring.r, 0.7), game_lerp8(oo.g, ring.g, 0.7),
                                  game_lerp8(oo.b, ring.b, 0.7), 255});
            }
        }
    }
    free(hidden);
    return mine;
}

// ripple rings a waterline with the near half of a slow ring.
static void ripple(Image *img, int cx, int cy, double r) {
    const Color ring = {0xf2, 0xf6, 0xea, 255};
    for (int ai = 0; (double)ai * 0.25 < 2 * M_PI; ai++) {
        double a = (double)ai * 0.25;
        int x = cx + (int)(cos(a) * r), y = cy + (int)(sin(a) * r * 0.4);
        if (pt_in(pt(x, y), img->rect) && y >= cy) {
            image_set(img, x, y, ring);
        }
    }
}

// drawDogSplash draws a V of foam behind a swimming dog's nose, or droplets flung off as it shakes on the shore.
static void drawDogSplash(Game *g, Image *img, int ox, int oy) {
    const GameDog *dg = g->dog;
    if (dg == NULL || (!dg->Swimming && dg->shake == 0)) {
        return;
    }
    const Color foam = {0xf2, 0xf6, 0xea, 255};
    double vx, vy;
    game_Game_toView(g, dg->X, dg->Y, &vx, &vy);
    int x = (int)round(vx) - ox;
    int y = (int)floor(vy * art_Squash - world_World_Surface(g->World, dg->X, dg->Y)) - oy;
    if (dg->shake > 0) {
        for (int i = 0; i < 5; i++) {
            double a = (double)(g->Tick * 7 + i * 73) * 0.37;
            double r = 6 + (double)((g->Tick + i * 3) % 5);
            image_set(img, x + (int)(cos(a) * r), y - 5 + (int)(sin(a) * r * 0.6), foam);
        }
        return;
    }
    int nose = 7, back = -1;
    bool left;
    game_Dog_Frame(dg, g->Tick, &g->Player, &left);
    if (left) {
        nose = -7;
        back = 1;
    }
    for (int i = 1; i <= 6; i++) {
        if ((i + g->Tick / 8) % 3 == 0) {
            continue; // the wake breaks up as it spreads
        }
        int sx = x + nose + back * i * 2;
        image_set(img, sx, y - 1 - i / 2, foam);
        image_set(img, sx, y + i / 2, foam);
    }
}

// drawFlock flies the birds at the flock's one height and drops their shadows straight down onto the land.
static void drawFlock(Game *g, Image *img, int ox, int oy) {
    const GameFlock *f = g->flock;
    if (f == NULL) {
        return;
    }
    // a raven rows slower than a songbird, and now and then one rolls over onto its back for a beat
    const char *name = f->condor ? "condor" : f->ravens ? "raven" : "bird";
    int beat = f->condor ? 40 : f->ravens ? 14 : 8;
    // a condor glides: one slow beat now and then, wings held out the rest of the time
    const char *frame = f->condor              ? (g->Tick % 600 < 80 && g->Tick / beat % 2 ? "down" : "up")
                        : (g->Tick / beat % 2) ? "down"
                                               : "up";
    const ArtSprite *b = art_Creature(name, frame);
    double px = -f->VY / 1.6, py = f->VX / 1.6; // perpendicular: wings of the V
    for (int i = 0; i < f->N; i++) {
        double side = (double)(i % 2 * 2 - 1);
        int rank2 = (i + 1) / 2; // birds pair off behind the leader
        double rank = (double)rank2;
        double wx = px * side * rank * 9 + -(f->VX / 1.6 * rank) * 10 + f->X;
        double wy = py * side * rank * 9 + -(f->VY / 1.6 * rank) * 10 + f->Y;
        double vx, vy;
        game_Game_toView(g, wx, wy, &vx, &vy);
        double gy = vy * art_Squash - world_World_Surface(g->World, wx, wy);
        int x = (int)vx - ox, sy = (int)gy - oy, y = (int)(vy * art_Squash - f->Z) - oy;
        for (int yy = 0; yy < rect_dy(b->Img->rect); yy++) {
            for (int xx = 0; xx < rect_dx(b->Img->rect); xx++) {
                if (image_at(b->Img, xx, yy).a != 0) {
                    art_Shade(img, x + xx - b->AX, sy + yy - b->AY, 0.3);
                }
            }
        }
        bool roll = f->ravens && i == 1 && (g->Tick / 90) % 7 == 3;
        art_Blit(img, roll ? art_Creature(name, "roll") : b, x, y, f->VX < 0);
    }
}

typedef struct {
    Game *g;
    Image *img;
    ArtDepth *d;
    int ox, oy, near, cx0, cy0, ncy, W, bands;
    double t;
    gameChunk **cols;
    int *tops; // per screen column, the highest pixel covered so far
    int ncx;
    double pcx, pcy, c, s; // the turned view: pivot and rotation; cx0, cy0 then bound a world box, not the screen
    int quarter;           // 1..3 when the view rests on a quarter turn, where every step is one whole cell
    int x0, x1;            // the screen columns to paint
    int stop;              // a column is done once it is covered up to this row: 0 paints it to the top of the frame
    int clip;              // rows from here down are left alone
    bool carry;            // go on up from the kept land's row `clip` instead of starting below the frame
    bool defer;            // paint for the kept land: water is coloured when the frame is put together, so only mark it
} terrainJob;

enum { markWater = 0, markFrost = 1, markPlain = 255 }; // a kept pixel's alpha says what the frame must still do to it

// nearestSeen is the nearest world row whose ground could show in these columns, going by each chunk's tallest point;
// the rows between it and `near` are below the frame and too low to rise into it.
static int nearestSeen(const terrainJob *j, int s0, int s1, int H) {
    int cxa = floor_div(s0 + j->ox, game_CS) - j->cx0, cxb = floor_div(s1 - 1 + j->ox, game_CS) - j->cx0;
    for (int cy = j->cy0 + j->ncy - 1; cy >= j->cy0; cy--) {
        for (int cx = cxa; cx <= cxb; cx++) {
            const gameChunk *ch = j->cols[(size_t)cx * (size_t)j->ncy + (size_t)(cy - j->cy0)];
            if ((double)(cy * game_CS) * art_Squash - (double)j->oy - (double)ch->peak < (double)H) {
                return imin(j->near, (cy + 1) * game_CS - 1);
            }
        }
    }
    return j->cy0 * game_CS - 1;
}

// terrainBand draws the ground for one band of screen columns. Each column is its own painter's walk from the nearest
// world row to the farthest, keeping the highest pixel it has covered (top). The rows are the outer loop and the
// columns the inner one, so chunk cells and pixels are read and written along memory rather than across it; a column
// at a time, every step was a cache miss, and the ground was most of a frame.
// bridgeFace is what shows on a deck's side d rows below its top: the deck's edge, its posts or the arch's stone, and
// shaded water under it, which stays still so the kept land need not repaint it.
static Color bridgeFace(const gameChunk *ch, int i, int wx, int wy, int d) {
    const WorldBridge *b = &ch->brs[ch->deck[i] - 1];
    double deck, a, s;
    world_Bridge_Hit(b, wx, wy, &deck, &a, &s);
    Color under = art_Darken(art_WaterColorN(2, wx, wy, 0, 0), 0.35);
    if (b->Style == world_BStones) {
        return art_Stone.data[d <= 1 ? 1 : 0];
    }
    if (b->Style == world_BNatural) {
        double u = a / b->L, r = 1 - sqrt(fmax(0, 1 - (2 * u - 1) * (2 * u - 1)));
        if ((double)d > 3 + r * (deck - 2) && u > 0.06 && u < 0.94) {
            return under; // one wide opening, worn by the stream
        }
        return art_Ramp_Pick(d <= 2 ? &art_Slick : &art_RedSand, d <= 2 ? 0.6 : 0.45 - d * 0.02, wx, wy, 0.25);
    }
    if (b->Style == world_BArch) {
        int n = imax(1, (int)lround(b->L / 18));
        double seg = b->L / n, u = fmod(a, seg) / seg;
        double r = 1 - sqrt(fmax(0, 1 - (2 * u - 1) * (2 * u - 1)));
        if ((double)d > 2 + r * (deck - 1.5) && u > 0.08 && u < 0.92) {
            return under; // the arch's opening
        }
        bool joint = d % 3 == 0 || fmod(a + (d / 3 % 2) * 2, 4) < 0.8;
        return art_Stone.data[joint ? 0 : 1];
    }
    if (d <= 2) {
        return art_Bark.data[d == 1 ? 1 : 0];
    }
    if (fmod(a, 6) < 1.2 || a > b->L - 1.5 || a < 1.5) {
        return art_Bark.data[0]; // a post down to the water
    }
    return under;
}

static void terrainBand(void *ctx, int band) {
    const terrainJob *j = ctx;
    Image *img = j->img;
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int s0 = j->x0 + band * (j->x1 - j->x0) / j->bands, s1 = j->x0 + (band + 1) * (j->x1 - j->x0) / j->bands;
    if (s0 >= s1) {
        return;
    }
    int *tops = j->tops;
    int from;
    if (j->carry) {
        // each column goes on from the cell showing in the kept land's top row, whose run downwards ends at the top
        // it was painted under; nearer cells lie at or below that top, so the walk passes over them
        from = INT_MIN;
        for (int sx = s0; sx < s1; sx++) {
            const int32_t *row = j->d->Row + (size_t)j->clip * (size_t)W + sx;
            int r = 1;
            while (j->clip + r < H && row[(size_t)r * (size_t)W] == row[0]) {
                r++;
            }
            tops[sx] = j->clip + r;
            from = imax(from, row[0]);
        }
    } else {
        for (int sx = s0; sx < s1; sx++) {
            tops[sx] = H;
        }
        from = nearestSeen(j, s0, s1, H);
    }
    int live = s1 - s0;
    int cxi0 = floor_div(s0 + j->ox, game_CS);
    int lx0 = s0 + j->ox - cxi0 * game_CS;
    double dawn = j->g->dawn;
    for (int wy = from; live > 0; wy--) {
        double base = (double)wy * art_Squash + (-(double)j->oy);
        if (base < 0) {
            break; // farther rows project above the frame
        }
        int cy = floor_div(wy, game_CS);
        if (cy - j->cy0 < 0 || cy - j->cy0 >= j->ncy) {
            continue;
        }
        int row = (wy - cy * game_CS) * game_CS;
        gameChunk **col = j->cols + (size_t)(cxi0 - j->cx0) * (size_t)j->ncy + (cy - j->cy0);
        const gameChunk *ch = col[0];
        int lx = lx0;
        for (int sx = s0; sx < s1; sx++, lx++) {
            if (lx == game_CS) {
                lx = 0;
                col += j->ncy;
                ch = col[0];
            }
            int top = tops[sx];
            if (top <= 0 || base - game_maxRise >= (double)top) {
                continue;
            }
            int i = row + lx;
            int y = (int)floor(base - (double)ch->surf[i]);
            if (y >= top) {
                continue;
            }
            int wx = sx + j->ox;
            bool water = ch->depth[i] > 0;
            Color c = ch->col[i];
            uint8_t mark = markPlain;
            if (water) {
                if (j->defer) {
                    mark = markWater;
                } else {
                    c = art_WaterColorN((double)ch->depth[i], wx, wy, j->t, (double)ch->wn[i]);
                }
            } else if (ch->rime[i] > 0) {
                if (j->defer) {
                    mark = markFrost;
                }
                if (dawn > 0 && art_Rand01(72, wx, wy) < dawn * (double)ch->rime[i] / 255 * 0.6) {
                    c = art_Frosted(c, 0.5);
                }
            }
            int span = top - y;
            for (int py = imax(y, 0), end = imin(top, j->clip); py < end; py++) {
                Color cc = c;
                if (ch->deck[i] && py > y) {
                    cc = bridgeFace(ch, i, wx, wy, py - y);
                } else if (water || py <= y + 1) {
                } else if (span > 8) {
                    cc = art_BankColor(ch->kind[i], wx, py - y, span,
                                       (int)ch->surf[i] - (py - y)); // a tall face: exposed earth
                } else if (span > 2) {
                    // a short face on a mid-steep slope is the same ground turned from the sun; earth here hatched
                    // in stripes
                    cc = art_Darken(c, 0.025 * (double)(py - y) + 0.1);
                }
                uint8_t *o = img->pix + py * img->stride + sx * 4; // straight into the pixels
                o[0] = cc.r;
                o[1] = cc.g;
                o[2] = cc.b;
                o[3] = mark;
                j->d->Row[py * W + sx] = (int32_t)wy;
            }
            tops[sx] = y;
            if (y <= j->stop) {
                tops[sx] = 0;
                live--;
            }
        }
    }
}

// shift slides kept rows so that what was at (x+dx, y+dy) is at (x, y); the uncovered edges are left for repainting.
static void shift(uint8_t *pix, size_t stride, size_t px, int W, int H, int dx, int dy) {
    size_t n = (size_t)(W - abs(dx)) * px, to = (size_t)imax(-dx, 0) * px, at = (size_t)imax(dx, 0) * px;
    for (int k = 0; k < H - abs(dy); k++) {
        int y = dy >= 0 ? k : H - 1 - k; // towards the rows not yet read
        memmove(pix + (size_t)y * stride + to, pix + (size_t)(y + dy) * stride + at, n);
    }
}

typedef struct {
    const terrainJob *t;
    const Image *land;
    uint8_t *frost; // per row: whether any ground there can take frost
} landJob;

// landRows copies the kept land into the frame and colours its water, which moves every frame.
static void landRows(void *ctx, int y0, int y1) {
    const landJob *lj = ctx;
    const terrainJob *j = lj->t;
    int W = j->W;
    for (int y = y0; y < y1; y++) {
        const uint8_t *s = lj->land->pix + (size_t)y * (size_t)lj->land->stride;
        uint8_t *o = j->img->pix + (size_t)y * (size_t)j->img->stride;
        const int32_t *row = j->d->Row + (size_t)y * (size_t)W;
        memcpy(o, s, (size_t)W * 4);
        const gameChunk *ch = NULL;
        int lcx = INT_MIN, lcy = INT_MIN;
        uint8_t frost = 0;
        for (int x = 0; x < W; x++) {
            uint8_t mark = s[x * 4 + 3];
            if (mark == markPlain) {
                continue;
            }
            o[x * 4 + 3] = 255;
            if (mark == markFrost) {
                frost = 1;
                continue;
            }
            int wx = x + j->ox, wy = row[x];
            int cx = floor_div(wx, game_CS), cy = floor_div(wy, game_CS);
            if (ch == NULL || cx != lcx || cy != lcy) {
                ch = j->cols[(size_t)(cx - j->cx0) * (size_t)j->ncy + (size_t)(cy - j->cy0)];
                lcx = cx;
                lcy = cy;
            }
            int i = (wy - cy * game_CS) * game_CS + (wx - cx * game_CS);
            Color c = art_WaterColorN((double)ch->depth[i], wx, wy, j->t, (double)ch->wn[i]);
            o[x * 4] = c.r;
            o[x * 4 + 1] = c.g;
            o[x * 4 + 2] = c.b;
        }
        lj->frost[y] = frost;
    }
}

typedef struct {
    const terrainJob *t;
    const Image *land;
    double was;     // the frost the kept land was painted under
    uint8_t *dirty; // per column: a cell there has frosted over or thawed since
    int y0, y1;
} frostJob;

// frostBand finds the columns whose kept land the change in frost has made wrong: a few cells a frame, each turning
// when the frost passes its own threshold, by the same test terrainBand paints with.
static void frostBand(void *ctx, int band) {
    const frostJob *fj = ctx;
    const terrainJob *j = fj->t;
    int s0 = j->x0 + band * (j->x1 - j->x0) / j->bands, s1 = j->x0 + (band + 1) * (j->x1 - j->x0) / j->bands;
    double now = j->g->dawn, was = fj->was;
    for (int y = fj->y0; y < fj->y1; y++) {
        const uint8_t *s = fj->land->pix + (size_t)y * (size_t)fj->land->stride;
        const int32_t *row = j->d->Row + (size_t)y * (size_t)j->W;
        const gameChunk *ch = NULL;
        int lcx = INT_MIN, lcy = INT_MIN;
        for (int x = s0; x < s1; x++) {
            if (s[x * 4 + 3] != markFrost || fj->dirty[x]) {
                continue;
            }
            int wx = x + j->ox, wy = row[x];
            int cx = floor_div(wx, game_CS), cy = floor_div(wy, game_CS);
            if (ch == NULL || cx != lcx || cy != lcy) {
                ch = j->cols[(size_t)(cx - j->cx0) * (size_t)j->ncy + (size_t)(cy - j->cy0)];
                lcx = cx;
                lcy = cy;
            }
            int i = (wy - cy * game_CS) * game_CS + (wx - cx * game_CS);
            double k = art_Rand01(72, wx, wy);
            bool a = was > 0 && k < was * (double)ch->rime[i] / 255 * 0.6;
            bool b = now > 0 && k < now * (double)ch->rime[i] / 255 * 0.6;
            fj->dirty[x] = a != b;
        }
    }
}

// paint runs terrainBand over some columns: across the cores, or here when there is too little to share out.
static void paint(terrainJob *tj, int x0, int x1, int stop, int clip, bool carry, bool wide) {
    tj->x0 = x0;
    tj->x1 = x1;
    tj->stop = stop;
    tj->clip = clip;
    tj->carry = carry;
    if (wide) {
        parallel_for(tj->bands, terrainBand, tj);
        return;
    }
    int bands = tj->bands;
    tj->bands = 1;
    terrainBand(tj, 0);
    tj->bands = bands;
}

// land paints the ground of an unturned view by way of the kept land: the last frame's ground slid by the camera's
// move, with only the uncovered edges painted, and any column where frost has come or gone. Each column's lowest
// cell is painted again after a move up or down, since its face is shaded by how much of it the frame's bottom edge
// cuts off.
static void land(const Game *g, GameRenderer *r, terrainJob *tj, int H) {
    int W = tj->W;
    Image *frame = tj->img;
    if (r->ground == NULL || rect_dx(r->ground->rect) != W || rect_dy(r->ground->rect) != H) {
        image_free(r->ground);
        r->ground = image_new(frame->rect);
        r->gvalid = false;
    }
    int dx = tj->ox - r->gox, dy = tj->oy - r->goy;
    bool keep = r->gvalid && r->gseed == g->World->Seed && abs(dx) < W / 2 && abs(dy) < H / 2;
    tj->img = r->ground;
    tj->defer = true;
    int k0 = imax(-dx, 0), k1 = W - imax(dx, 0); // the columns that keep their land
    uint8_t *dirty = NULL;
    int ndirty = 0;
    if (keep && (dx != 0 || dy != 0)) {
        shift(r->ground->pix, (size_t)r->ground->stride, 4, W, H, dx, dy);
        shift((uint8_t *)tj->d->Row, (size_t)W * sizeof(int32_t), sizeof(int32_t), W, H, dx, dy);
    }
    if (keep && r->gfrost && r->gdawn != g->dawn) {
        dirty = xcalloc((size_t)W, 1);
        frostJob fj = {tj, r->ground, r->gdawn, dirty, imax(-dy, 0), H - imax(dy, 0)};
        tj->x0 = k0;
        tj->x1 = k1;
        parallel_for(tj->bands, frostBand, &fj);
        for (int x = k0; x < k1; x++) {
            ndirty += dirty[x];
        }
        keep = ndirty < W / 4; // past that the whole frame is as quick
    }
    if (!keep) {
        paint(tj, 0, W, 0, H, false, true);
    } else {
        if (dx != 0) {
            paint(tj, dx > 0 ? k1 : 0, dx > 0 ? W : k0, 0, H, false, false);
        }
        for (int x = k0; ndirty > 0 && x < k1; x++) {
            if (dirty[x]) {
                int end = x + 1;
                while (end < k1 && dirty[end]) {
                    end++;
                }
                paint(tj, x, end, 0, H, false, false);
                x = end;
            }
        }
        if (dy != 0) {
            paint(tj, k0, k1, dy > 0 ? H - dy : H - 1, H, false, true); // the uncovered rows, or just the lowest cell
        }
        if (dy < 0) {
            paint(tj, k0, k1, 0, -dy, true, true);
        }
    }
    free(dirty);
    tj->img = frame;
    r->gox = tj->ox;
    r->goy = tj->oy;
    r->gseed = g->World->Seed;
    r->gdawn = g->dawn;
    r->gvalid = true;
    landJob lj = {tj, r->ground, xcalloc((size_t)H, 1)};
    game_inRows(H, landRows, &lj);
    r->gfrost = memchr(lj.frost, 1, (size_t)H) != NULL;
    free(lj.frost);
}

// paintCell draws one cell of a turned view up its screen column, as terrainBand does inline; true once the column
// is covered to the top of the frame.
__attribute__((always_inline)) static inline bool paintCell(const terrainJob *j, const gameChunk *ch, int i, int sx,
                                                            int wx, int wy, int vy, double base, double dawn) {
    Image *img = j->img;
    int W = rect_dx(img->rect), top = j->tops[sx];
    int y = (int)floor(base - (double)ch->surf[i]);
    if (y >= top) {
        return false;
    }
    bool water = ch->depth[i] > 0;
    Color c = ch->col[i];
    if (water) {
        c = art_WaterColorN((double)ch->depth[i], wx, wy, j->t, (double)ch->wn[i]);
    } else if (dawn > 0 && ch->rime[i] > 0 && art_Rand01(72, wx, wy) < dawn * (double)ch->rime[i] / 255 * 0.6) {
        c = art_Frosted(c, 0.5);
    }
    int span = top - y;
    for (int py = imax(y, 0); py < top; py++) {
        Color cc = c;
        if (ch->deck[i] && py > y) {
            cc = bridgeFace(ch, i, wx, wy, py - y);
        } else if (water || py <= y + 1) {
        } else if (span > 8) {
            cc = art_BankColor(ch->kind[i], wx, py - y, span, (int)ch->surf[i] - (py - y));
        } else if (span > 2) {
            cc = art_Darken(c, 0.025 * (double)(py - y) + 0.1);
        }
        uint8_t *o = img->pix + py * img->stride + sx * 4;
        o[0] = cc.r;
        o[1] = cc.g;
        o[2] = cc.b;
        o[3] = 255;
        j->d->Row[py * W + sx] = (int32_t)vy;
    }
    j->tops[sx] = y;
    return y <= 0;
}

// terrainBandQuarter is the turned view at rest: on a quarter turn each screen step is exactly one cell along a world
// row or column, so cells are stepped in whole numbers with no float, divide or bounds test per pixel.
static void terrainBandQuarter(void *ctx, int band) {
    const terrainJob *j = ctx;
    int H = rect_dy(j->img->rect);
    int s0 = band * j->W / j->bands, s1 = (band + 1) * j->W / j->bands;
    int *tops = j->tops;
    for (int sx = s0; sx < s1; sx++) {
        tops[sx] = H;
    }
    int live = s1 - s0;
    static const int stepX[4] = {1, 0, -1, 0}, stepY[4] = {0, 1, 0, -1};
    int C = stepX[j->quarter], S = stepY[j->quarter];
    int pcx = (int)j->pcx, pcy = (int)j->pcy, gx0 = j->cx0 * game_CS, gy0 = j->cy0 * game_CS;
    int gw = j->ncx * game_CS, gh = j->ncy * game_CS;
    double dawn = j->g->dawn;
    for (int vy = j->near; live > 0; vy--) {
        double base = (double)vy * art_Squash + (-(double)j->oy);
        if (base < 0) {
            break;
        }
        int rx = s0 + j->ox - pcx, ry = vy - pcy;
        int ix = pcx + C * rx - S * ry - gx0, iy = pcy + S * rx + C * ry - gy0;
        // the stretch of this row that lies inside the box of chunks: one of ix, iy moves, the other is fixed
        int a = s0, b = s1, at = C != 0 ? ix : iy, step = C != 0 ? C : S, lim = C != 0 ? gw : gh;
        if ((C != 0 ? iy : ix) < 0 || (C != 0 ? iy : ix) >= (C != 0 ? gh : gw)) {
            continue;
        }
        if (step > 0) {
            a = imax(a, s0 - at);
            b = imin(b, s0 + lim - at);
        } else {
            a = imax(a, s0 + at - lim + 1);
            b = imin(b, s0 + at + 1);
        }
        if (a >= b) {
            continue;
        }
        ix += C * (a - s0);
        iy += S * (a - s0);
        int wx0 = ix + gx0 - C * a, wy0 = iy + gy0 - S * a, di = C + S * game_CS;
        for (int sx = a; sx < b;) {
            // one chunk at a time: inside it the next cell is a fixed stride away
            int lx = ix % game_CS, ly = iy % game_CS;
            int run = C > 0 ? game_CS - lx : C < 0 ? lx + 1 : S > 0 ? game_CS - ly : ly + 1;
            int end = imin(b, sx + run), i = ly * game_CS + lx;
            const gameChunk *ch = j->cols[(ix / game_CS) * j->ncy + iy / game_CS];
            ix += C * (end - sx);
            iy += S * (end - sx);
            for (; sx < end; sx++, i += di) {
                int top = tops[sx];
                if (top <= 0 || base - game_maxRise >= (double)top) {
                    continue;
                }
                if (paintCell(j, ch, i, sx, wx0 + C * sx, wy0 + S * sx, vy, base, dawn)) {
                    live--;
                }
            }
        }
    }
}

// terrainBandTurned is terrainBand for a turned camera: each view row walks a tilted line through the world, so cells
// are fetched by box index rather than stepped along memory. Nearest cell, so odd angles crawl; the spin's blur hides
// it.
static void terrainBandTurned(void *ctx, int band) {
    const terrainJob *j = ctx;
    int H = rect_dy(j->img->rect);
    int s0 = band * j->W / j->bands, s1 = (band + 1) * j->W / j->bands;
    int *tops = j->tops;
    for (int sx = s0; sx < s1; sx++) {
        tops[sx] = H;
    }
    int live = s1 - s0;
    double gx0 = (double)(j->cx0 * game_CS), gy0 = (double)(j->cy0 * game_CS);
    int gw = j->ncx * game_CS, gh = j->ncy * game_CS;
    double dawn = j->g->dawn;
    for (int vy = j->near; live > 0; vy--) {
        double base = (double)vy * art_Squash + (-(double)j->oy);
        if (base < 0) {
            break;
        }
        double rx = (double)(s0 + j->ox) - j->pcx, ry = (double)vy - j->pcy;
        double fx = j->pcx + j->c * rx - j->s * ry - gx0 + 0.5, fy = j->pcy + j->s * rx + j->c * ry - gy0 + 0.5;
        for (int sx = s0; sx < s1; sx++, fx += j->c, fy += j->s) {
            int top = tops[sx];
            if (top <= 0 || base - game_maxRise >= (double)top || fx < 0 || fy < 0) {
                continue;
            }
            int ix = (int)fx, iy = (int)fy;
            if (ix >= gw || iy >= gh) {
                continue;
            }
            const gameChunk *ch = j->cols[(ix / game_CS) * j->ncy + iy / game_CS];
            int i = (iy % game_CS) * game_CS + ix % game_CS;
            if (paintCell(j, ch, i, sx, ix + j->cx0 * game_CS, iy + j->cy0 * game_CS, vy, base, dawn)) {
                live--;
            }
        }
    }
}

// the camera turns about the whole pixel nearest it, so a quarter turn maps cells to cells exactly
static double pivotX(const Game *g) { return round(g->camX); }
static double pivotY(const Game *g) { return round(g->camY); }

// hold moves a held whole-pixel lag only once the true one has left it well behind, so it cannot flicker at a half.
static void hold(int *lag, double want) {
    if (fabs(want - (double)*lag) > 0.75) {
        *lag = (int)round(want);
    }
}

// The walker and the camera move at almost one speed, so rounding each to a pixel made the walker shiver on screen.
void game_Game_settleCamera(Game *g) {
    const GamePlayer *p = &g->Player;
    double c = cos(g->yaw), s = sin(g->yaw), rx = p->X - g->camX, ry = p->Y - g->camY;
    hold(&g->lagX, c * rx + s * ry);
    hold(&g->lagV, (c * ry - s * rx) * art_Squash - (world_World_Surface(g->World, p->X, p->Y) - g->camZ) - 0.5);
}

// toView is exact when unturned, so the original view draws just as it always has.
void game_Game_North(const Game *g, double *x, double *y) {
    double ax, ay, bx, by;
    game_Game_toView(g, 0, 0, &ax, &ay);
    game_Game_toView(g, 0, -1, &bx, &by); // the map's north is up the original view
    *x = bx - ax;
    *y = by - ay;
}

void game_Game_toView(const Game *g, double wx, double wy, double *vx, double *vy) {
    if (g->yaw == 0) {
        *vx = wx;
        *vy = wy;
        return;
    }
    double c = cos(g->yaw), s = sin(g->yaw), px = pivotX(g), py = pivotY(g), rx = wx - px, ry = wy - py;
    *vx = px + c * rx + s * ry;
    *vy = py - s * rx + c * ry;
}

void game_Game_fromView(const Game *g, double vx, double vy, double *wx, double *wy) {
    if (g->yaw == 0) {
        *wx = vx;
        *wy = vy;
        return;
    }
    double c = cos(g->yaw), s = sin(g->yaw), px = pivotX(g), py = pivotY(g), rx = vx - px, ry = vy - py;
    *wx = px + c * rx - s * ry;
    *wy = py + s * rx + c * ry;
}

// turnedBox is the box of chunks under the view at yaw: its four corners, turned back into the world.
static void turnedBox(const Game *g, double yaw, int ox, int oy, int W, int near, int box[4]) {
    double c = cos(yaw), sn = sin(yaw), px = pivotX(g), py = pivotY(g), x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18;
    double vxs[2] = {ox - 40, ox + W + 40}, vys[2] = {(double)(oy - game_maxRise) / art_Squash - 2, near};
    for (int a = 0; a < 2; a++) {
        for (int b = 0; b < 2; b++) {
            double rx = vxs[a] - px, ry = vys[b] - py;
            double wx = px + c * rx - sn * ry, wy = py + sn * rx + c * ry;
            x0 = fmin(x0, wx);
            x1 = fmax(x1, wx);
            y0 = fmin(y0, wy);
            y1 = fmax(y1, wy);
        }
    }
    box[0] = floor_div((int)floor(x0), game_CS);
    box[1] = floor_div((int)floor(x1), game_CS);
    box[2] = floor_div((int)floor(y0), game_CS);
    box[3] = floor_div((int)floor(y1), game_CS);
}

// viewTurn is which of a sprite's turns shows a heading once the camera has turned.
int game_Game_viewTurn(const Game *g, int turn) {
    int k = (int)lround(g->yaw * art_Turns / (2 * M_PI));
    return ((turn + k) % art_Turns + art_Turns) % art_Turns;
}

typedef struct {
    Game *g;
    Image *img;
    const ArtDepth *d;
    int H;
    const gameHole *holes;
    int nholes;
} spriteJob;

// leafy says which kinds are mostly leaves, that thin to a hole in front of the walker or the dog.
static bool leafy(WorldKind k) {
    switch (k) {
    case world_Broadleaf:
    case world_Conifer:
    case world_Cottonwood:
    case world_Maple:
    case world_GiantOak:
    case world_FruitTree:
    case world_Juniper:
    case world_Bush:
        return true;
    default:
        return false;
    }
}

// nearRows is how far a model's facing reaches toward the camera past its anchor, in ground rows: a log end-on
// hangs well below its middle, and ordered by its middle the ground in front would cut it off.
static int nearRows(const ArtSprite *s) {
    const Image *im = s->Img;
    for (int y = rect_dy(im->rect) - 1; y > s->AY; y--) {
        for (int x = 0; x < rect_dx(im->rect); x++) {
            if (im->pix[y * im->stride + x * 4 + 3] != 0) {
                return (int)ceil((double)(y - s->AY) / art_Squash);
            }
        }
    }
    return 0;
}

#define afloatRows 2 // a duck's rows above the ground line that sit under the water

// waterline draws where a floating bird meets the water, in its own place in the frame's order: a short pale line as
// wide as its body there, breaking up at the ends, and a darker band of water under it.
static void waterline(Image *img, const ArtDepth *d, const gameDrawable *e, int tick, int y0, int y1) {
    const ArtSprite *s = e->s;
    int sy = s->AY - afloatRows, x0 = INT_MAX, x1 = INT_MIN;
    for (int sx = 0; sy >= 0 && sy < rect_dy(s->Img->rect) && sx < rect_dx(s->Img->rect); sx++) {
        if (image_at(s->Img, sx, sy).a != 0) {
            x0 = imin(x0, sx - s->AX);
            x1 = imax(x1, sx - s->AX);
        }
    }
    if (x0 > x1) {
        return;
    }
    int W = rect_dx(img->rect), wl = e->y - afloatRows;
    for (int k = 0; k < 2; k++) {
        int y = wl + k;
        if (y < y0 || y >= y1) {
            continue;
        }
        for (int dx = x0 + 1 - k; dx <= x1 - 1 + k; dx++) {
            int x = e->x + (e->flip ? -dx : dx);
            bool end = dx < x0 + 2 || dx > x1 - 2;
            if (x < 0 || x >= W || d->Row[y * W + x] > e->row || (k == 0 && end && (dx + tick / 20) % 2 != 0)) {
                continue;
            }
            Color o = image_at(img, x, y), c = k == 0 ? (Color){0xf2, 0xf6, 0xea, 255} : (Color){0x2e, 0x3e, 0x6a, 255};
            double a = k == 0 ? 0.6 : 0.3;
            image_set(img, x, y,
                      (Color){game_lerp8(o.r, c.r, a), game_lerp8(o.g, c.g, a), game_lerp8(o.b, c.b, a), 255});
        }
    }
}

static void spriteBand(void *ctx, int y0, int y1) {
    const spriteJob *j = ctx;
    const Game *g = j->g;
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        if (e->shadow) {
            art_CastShadowRows(j->img, j->d, e->s, e->x, e->y, e->row, y0, y1);
        }
    }
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        int cut = j->H;
        if (e->walker && g->Player.Wading) {
            cut = e->y - 4; // knee-deep: legs hidden below the waterline
        } else if (e->afloat) {
            cut = e->y - afloatRows;
        } else if (e->wade > 0) {
            cut = e->y - imin(e->wade, 4);
        }
        gameHole hs[2];
        int nh = 0;
        for (int k = 0; k < j->nholes && e->holes; k++) {
            if (e->holes >> k & 1) {
                hs[nh++] = j->holes[k];
            }
        }
        blitRows(j->img, j->d, e, cut, y0, y1, hs, nh);
        if (e->afloat) {
            waterline(j->img, j->d, e, g->Tick, y0, y1);
        }
    }
}

typedef struct {
    gameDrawable e;
    int i;
} tagged;

static int byRowTagged(const void *a, const void *b) {
    const tagged *x = a, *y = b;
    if (x->e.row != y->e.row) {
        return x->e.row < y->e.row ? -1 : 1;
    }
    return (x->i > y->i) - (x->i < y->i);
}

// stableSort is sort.SliceStable by row: insertion order breaks ties, as it does in Go.
static void stableSort(gameDrawable *ds, int n) {
    if (n < 2) {
        return;
    }
    // a frame's rows span little more than the view, so counting them beats qsort shuffling whole drawables
    int lo = ds[0].row, hi = ds[0].row;
    for (int i = 1; i < n; i++) {
        lo = imin(lo, ds[i].row);
        hi = imax(hi, ds[i].row);
    }
    int64_t span = (int64_t)hi - lo + 1;
    if (span <= 65536) {
        int *at = xcalloc((size_t)span + 1, sizeof(int));
        for (int i = 0; i < n; i++) {
            at[ds[i].row - lo + 1]++;
        }
        for (int64_t r = 1; r <= span; r++) {
            at[r] += at[r - 1];
        }
        gameDrawable *out = xmalloc(sizeof(gameDrawable) * (size_t)n);
        for (int i = 0; i < n; i++) {
            out[at[ds[i].row - lo]++] = ds[i];
        }
        memcpy(ds, out, sizeof(gameDrawable) * (size_t)n);
        free(out);
        free(at);
        return;
    }
    tagged *t = xmalloc(sizeof(tagged) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++) {
        t[i] = (tagged){ds[i], i};
    }
    qsort(t, (size_t)n, sizeof(tagged), byRowTagged);
    for (int i = 0; i < n; i++) {
        ds[i] = t[i].e;
    }
    free(t);
}

// the hull lies on the water round its middle, so it is ordered by its near edge or the water in front hides half
#define boatNear 12

// ground is where a world point's surface lands on screen; vy is its view row.
static int ground(Game *g, double wx, double wy, double vy, int oy) {
    return (int)floor(vy * art_Squash - world_World_Surface(g->World, wx, wy)) - oy;
}

// blend keeps k of the last frame under this one, except where the walker stands, so the world smears and they don't.
static void blend(GameRenderer *r, const mask *walker, double k) {
    Image *img = r->Img;
    if (r->prev == NULL || rect_dx(r->prev->rect) != rect_dx(img->rect) ||
        rect_dy(r->prev->rect) != rect_dy(img->rect)) {
        image_free(r->prev);
        r->prev = image_new(img->rect);
        memcpy(r->prev->pix, img->pix, (size_t)img->stride * (size_t)rect_dy(img->rect));
        return;
    }
    int W = rect_dx(img->rect), H = rect_dy(img->rect), kk = (int)(k * 256);
    for (int y = 0; y < H; y++) {
        uint8_t *o = img->pix + (size_t)y * (size_t)img->stride;
        const uint8_t *q = r->prev->pix + (size_t)y * (size_t)r->prev->stride;
        for (int x = 0; x < W; x++) {
            if (maskHas(walker, x, y)) {
                continue;
            }
            for (int c = 0; c < 3; c++) {
                o[x * 4 + c] = (uint8_t)(o[x * 4 + c] + (((int)q[x * 4 + c] - o[x * 4 + c]) * kk >> 8));
            }
        }
    }
    memcpy(r->prev->pix, img->pix, (size_t)img->stride * (size_t)H);
}

const char *const game_StageNames[game_NStages] = {"prep", "terrain", "ground",  "haze",  "gather", "sprites",
                                                   "post", "sky",     "weather", "grade", "overlay"};

static void lap(GameRenderer *r, int stage, double *t) {
    double n = now_seconds();
    r->stage[stage] += n - *t;
    *t = n;
}

// Draw renders one frame into r.Img; it is pure CPU work so tests and the PNG dump share it with the window.
void game_Game_Draw(Game *g, GameRenderer *r) {
    if (g->tilt > 0) {
        game_Game_drawLook(g, r); // the sky, or the land sliding out from under it
        return;
    }
    r->heldFor = 0;
    game_Game_drawLand(g, r);
    if (g->Up) {
        game_Game_lookTrace(g, r, false); // about to tilt: trace the skyline a little each frame until it does
    }
}

void game_Game_drawLand(Game *g, GameRenderer *r) {
    if (g->lookTurned) {
        g->lookTurned = false; // the view turned while it showed only sky: bake what it faces now, across cores
        g->spinDir = 0;
        g->spinWarm = true;
    }
    Image *img = r->Img;
    ArtDepth *d = r->depth;
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int ox = (int)round(g->camX) - W / 2;
    int oy = viewOY(g, H);
    double t = fmod((double)g->Tick / 60 / waterCycle, 1);
    int near = (int)((double)(oy + H + game_maxRise) / art_Squash) + 2;
    double tm = now_seconds();

    game_Chunks_ageDead(g->Chunks);
    game_spriteCache_age(g->sprites);
    g->dawn = game_Game_dawnFrost(g);
    game_Chunks_Collect(g->Chunks);
    if (g->Tick == 0) {
        game_Game_Warm(g, W,
                       H); // the very first frame: bake it all at once across cores rather than one chunk at a time
    }
    int cx0 = floor_div(ox, game_CS), cx1 = floor_div(ox + W - 1, game_CS);
    int cy0 = floor_div((int)((double)(oy - game_maxRise) / art_Squash) - 2, game_CS), cy1 = floor_div(near, game_CS);
    bool turned = g->yaw != 0;
    if (g->spinWarm) {
        // a turn just began: bake everything it sweeps over now, across cores, rather than stall frame by frame
        g->spinWarm = false;
        int box[4] = {cx0, cx1, cy0, cy1};
        for (int q = 0; q <= 8; q++) {
            int b[4];
            turnedBox(g, g->yaw + g->spinDir * M_PI / 16 * q, ox, oy, W, near, b);
            box[0] = imin(box[0], b[0]);
            box[1] = imax(box[1], b[1]);
            box[2] = imin(box[2], b[2]);
            box[3] = imax(box[3], b[3]);
        }
        game_Chunks_Warm(g->Chunks, box[0], box[1], box[2], box[3]);
    }
    if (turned) {
        int box[4];
        turnedBox(g, g->yaw, ox, oy, W, near, box);
        cx0 = box[0];
        cx1 = box[1];
        cy0 = box[2];
        cy1 = box[3];
    }
    // a ring around the view bakes in the background before the walker gets there; it reaches as far as the zoomed-out
    // view, so widening never has to bake on this thread
    int mx = 2 + (W / 2 + game_CS - 1) / game_CS, my = 2 + (H * 2 / 3 + game_CS - 1) / game_CS;
    int ring[4] = {cx0 - mx, cx1 + mx, cy0 - my, cy1 + my};
    for (int q = -1; q <= 1 && g->spinT == 0; q += 2) {
        // and the views a quarter turn either way, or a turn's first frame bakes them all: a long stall on a phone
        int b[4];
        turnedBox(g, g->yaw + q * M_PI / 2, ox, oy, W, near, b);
        ring[0] = imin(ring[0], b[0]);
        ring[1] = imax(ring[1], b[1]);
        ring[2] = imin(ring[2], b[2]);
        ring[3] = imax(ring[3], b[3]);
    }
    for (int cy = ring[2]; cy <= ring[3]; cy++) {
        for (int cx = ring[0]; cx <= ring[1]; cx++) {
            game_Chunks_Prefetch(g->Chunks, cx, cy);
        }
    }
    int ncx = cx1 - cx0 + 1, ncy = cy1 - cy0 + 1;
    vec_clear(&g->cols);
    vec_reserve(&g->cols, ncx * ncy);
    for (int cx = cx0; cx <= cx1; cx++) {
        for (int cy = cy0; cy <= cy1; cy++) {
            g->cols.data[(cx - cx0) * ncy + (cy - cy0)] = game_Chunks_get(g->Chunks, cx, cy);
        }
    }
    lap(r, game_StPrep, &tm);
    // columns only read baked chunks, so they can be drawn in parallel; several bands per core so fast cores take the
    // slack of slow ones
    terrainJob tj = {.g = g,
                     .img = img,
                     .d = d,
                     .ox = ox,
                     .oy = oy,
                     .near = near,
                     .cx0 = cx0,
                     .cy0 = cy0,
                     .ncy = ncy,
                     .W = W,
                     .bands = 4 * num_cpu(),
                     .t = t,
                     .cols = g->cols.data,
                     .tops = xcalloc((size_t)W, sizeof(int)),
                     .ncx = ncx,
                     .pcx = pivotX(g),
                     .pcy = pivotY(g),
                     .c = cos(g->yaw),
                     .s = sin(g->yaw),
                     .quarter = turned && g->yaw == (double)g->View * M_PI / 2 ? g->View & 3 : 0,
                     .x1 = W,
                     .clip = H};
    if (turned || r->fresh) {
        r->gvalid = false; // these paint straight into the frame and its depths, which the kept land shares
        parallel_for(tj.bands, tj.quarter ? terrainBandQuarter : turned ? terrainBandTurned : terrainBand, &tj);
    } else {
        land(g, r, &tj, H);
    }
    free(tj.tops);
    lap(r, game_StTerrain, &tm);
    game_Game_drawPrints(g, img, d, ox, oy);
    game_Game_drawPuddles(g, img, d, ox, oy);
    lap(r, game_StGround, &tm);
    bool hazy = g->camZ > hazeFrom; // nothing lies far enough below a lowland walker to fade
    if (hazy) {
        hazeJob hj = {g, img, d, oy};
        game_inRows(H, hazeBand, &hj);
    }
    lap(r, game_StHaze, &tm);

    double wind = game_Sky_Wind(g->Sky);
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    bool lit = night > 0.1;
    vec_clear(&g->lights);
    vec_push(&g->lights,
             ((gameLight){0, 0, game_lanternR, 1, game_plain})); // the walker's own lantern, placed once the walker is
    vec_clear(&g->ds);                                           // reused frame to frame: a few thousand sprites
    int seatRow = INT_MIN;
    int ty0 = floor_div((int)((double)(oy - 60) / art_Squash), game_CS), ty1 = floor_div(near, game_CS);
    int tx0 = floor_div(ox - 40, game_CS), tx1 = floor_div(ox + W + 40, game_CS);
    if (turned) {
        tx0 = cx0, tx1 = cx1, ty0 = cy0, ty1 = cy1;
    }
    for (int cy = ty0; cy <= ty1; cy++) {
        for (int cx = tx0; cx <= tx1; cx++) {
            gameChunk *cch = game_Chunks_get(g->Chunks, cx, cy);
            for (int ti = 0; ti < cch->things.len; ti++) {
                WorldThing th = cch->things.data[ti];
                if (th.Kind == world_Waterfall) {
                    game_Game_drawFalls(g, img, d, th, ox,
                                        oy); // drawn onto the terrain, before any sprite can stand in front
                    continue;
                }
                if (game_isAnimal(th.Kind) || (g->dog != NULL && game_same(th, g->dog->home)) ||
                    (g->boat != NULL && game_same(th, g->boat->home))) {
                    continue; // drawn from live actors, or out walking with us
                }
                int i;
                const gameChunk *ch = game_Chunks_at(g->Chunks, th.WX, th.WY, &i);
                double vx, vy;
                game_Game_toView(g, th.WX, th.WY, &vx, &vy);
                if (turned && (vx < ox - 40 || vx > ox + W + 40 || vy < (double)(oy - 60) / art_Squash || vy > near)) {
                    continue; // the turned box's corners lie off screen
                }
                gameDrawable e = {.s = cch->sprites[ti],
                                  .x = (int)floor(vx) - ox,
                                  .y = (int)floor(vy * art_Squash + (-(double)ch->surf[i])) - oy,
                                  .row = (int)floor(vy) + (th.Kind == world_Boat ? boatNear : 0),
                                  .flip = th.Flip,
                                  .shadow = th.Shadow,
                                  .leafy = leafy(th.Kind)};
                int mt;
                const char *model = world_Thing_Model(&th, &mt);
                if (model) {
                    e.s = art_Turned(model, "rest",
                                     game_Game_viewTurn(g, mt)); // seats turn with the camera, other props stay flat
                    e.flip = false;
                    e.row += nearRows(e.s);
                    if (g->Player.Sitting && th.WX == (int)g->Player.X && th.WY == (int)g->Player.Y) {
                        seatRow = e.row; // the walker on it sorts with it, pushed after
                    }
                }
                if (lit) {
                    e.s = game_Game_light(g, th, &e);
                }
                if (game_actionable(th)) {
                    e.thing = th;
                    e.acts = true;
                }
                double a = swayAmp(th.Kind);
                if (a > 0) {
                    // gusts roll across the land as travelling waves, so grass ripples rather than pulsing in unison
                    double gust = 0.8 * art_Noise(g->World->Seed + 57, ((-g->Sky->WindX) * 4 + (double)th.WX) / 140,
                                                  (double)th.WY / 140) +
                                  0.6;
                    e.sway = a * wind * gust;
                    e.phase = (double)th.WX * 0.045 + ((double)g->Tick * 0.05);
                }
                vec_push(&g->ds, e);
                int arms[2], narms = th.Kind == world_Signpost ? world_Sign_Arms(th.Var, arms) : 0;
                for (int k = 0; k < narms; k++) {
                    gameDrawable b = e; // each board is its own sprite on the post, turned to where it points
                    b.s = art_Turned("signarm", "rest", game_Game_viewTurn(g, arms[k]));
                    b.y -= game_signTop - game_signGap * k;
                    b.shadow = false;
                    vec_push(&g->ds, b);
                }
            }
        }
    }
    for (size_t i = 0; i < g->actors.cap; i++) {
        if (!map_used(&g->actors, i)) {
            continue;
        }
        const GameActor *a = ((GameActor **)map_val(&g->actors, i))[0];
        WorldThing th = a->T;
        double vx, vy;
        game_Game_toView(g, a->X, a->Y, &vx, &vy);
        const char *frame = game_Actor_Frame(a);
        int up = strcmp(frame, "pounce") == 0 ? (int)round(a->lift) : 0; // a leaping fox, and only once it has the pose
        gameDrawable e = {
            .s = art_Turned(world_Kind_Creature(th.Kind), frame, game_Game_viewTurn(g, a->turn)),
            .x = (int)round(vx) - ox,
            .y = ground(g, a->X, a->Y, vy, oy) - up,
            .row = (int)floor(vy),
            // ponytail: no shadow in the air rather than one left on the ground; draw a ground shadow if leaps look odd
            .shadow = (th.Shadow || th.Kind == world_Heron) && up == 0, // a wading heron's falls on the water
            .afloat = th.Kind == world_Duck};
        vec_push(&g->ds, e);
    }
    GamePlayer *p = &g->Player;
    bool hasDog = false;
    gameDrawable dogE = {0};
    if (g->dog != NULL) {
        const GameDog *dg = g->dog;
        bool left;
        const char *f = game_Dog_Frame(dg, g->Tick, p, &left);
        double vx, vy;
        game_Game_toView(g, dg->X, dg->Y, &vx, &vy);
        gameDrawable e = {.s = art_Turned("dog", f, game_Game_viewTurn(g, dg->turn)),
                          .x = (int)round(vx) - ox,
                          .y = ground(g, dg->X, dg->Y, vy, oy),
                          .row = (int)floor(vy),
                          .shadow = !dg->Swimming};
        double dep = world_World_Depth(g->World, dg->X, dg->Y);
        if (dep > 0 && !dg->Swimming) {
            e.wade = 2 + (int)dep; // paddling through the shallows: legs under the water
            e.shadow = false;
        }
        vec_push(&g->ds, e);
        dogE = e;
        hasDog = true;
    }
    int lift = p->Lift;
    if (g->boat != NULL) {
        const GameBoat *b = g->boat;
        const char *oars = "rest";
        if (p->Rowing && p->Moving) {
            oars = ((int)(b->strokes * 2) % 2) ? "pullA" : "pullB";
        }
        int bob = (int)round(sin(b->X * 0.1 + ((double)g->Tick * 0.05)) * 0.7);
        WorldThing bt = b->home;
        bt.WX = (int)b->X; // beached where we left it
        bt.WY = (int)b->Y;
        double vx, vy;
        game_Game_toView(g, b->X, b->Y, &vx, &vy);
        gameDrawable e = {.s = art_Turned("rowboat", oars, game_Game_viewTurn(g, b->turn)),
                          .x = (int)round(vx) - ox,
                          .y = ground(g, b->X, b->Y, vy, oy) + bob,
                          .row = (int)floor(vy) + boatNear,
                          .thing = bt,
                          .acts = !p->Rowing};
        if (p->Rowing) {
            e.x = W / 2 + g->lagX; // under its rower, who is held to a pixel of the screen
            e.y = H / 2 + g->lagV + bob;
        }
        vec_push(&g->ds, e);
        if (p->Rowing) {
            lift = 2 - bob; // sat on the boards, drawn over the hull; rides the same swell
        }
    }
    double pvx, pvy, slx, sly;
    game_Game_toView(g, p->X, p->Y, &pvx, &pvy);
    game_Game_toView(g, p->X + p->SlideX, p->Y + p->SlideY, &slx, &sly);
    slx -= pvx;
    sly -= pvy;
    int wt = game_Player_Turn(p);
    if (p->Sitting && p->Seat >= 0) {
        wt = game_Game_viewTurn(g, p->Seat);
    } else if (!game_Player_Posed(p)) {
        wt = game_Game_viewTurn(g, wt);
    } else if (fabs(slx) > 0.5 && g->yaw != 0) {
        wt = slx > 0 ? art_Turns * 3 / 4 : art_Turns / 4; // sliding onto a bench, which faces the camera from any side
    }
    gameDrawable wk = {.s = art_Walker(game_Player_Pose(p), wt),
                       .x = W / 2 + g->lagX, // its held place on screen, at most a pixel from its place in the world
                       .y = H / 2 + g->lagV - lift,
                       .row = imax((int)floor(pvy) + (p->Rowing ? boatNear : 0),
                                   seatRow), // same row as the boat or seat, pushed after it
                       .shadow = !p->Wading && !p->Rowing,
                       .walker = true};
    wk.x += (int)round(slx);
    wk.y += (int)round(sly * art_Squash);
    vec_push(&g->ds, wk);
    game_Game_lingerSprites(g, ox, oy);
    for (int i = 0; hazy && i < g->ds.len; i++) {
        gameDrawable *e = &g->ds.data[i];
        e->haze = hazeOf(g->camZ, (double)e->row * art_Squash - (double)(oy + e->y), hazeMost(g)); // by its ground
    }
    stableSort(g->ds.data, g->ds.len);
    size_t nrows = (size_t)W * (size_t)H;
    if (g->view.w * g->view.h != W * H || g->view.rows == NULL) {
        free(g->view.rows);
        g->view.rows = xmalloc(sizeof(int32_t) * (nrows ? nrows : 1));
    }
    memcpy(g->view.rows, d->Row, sizeof(int32_t) * nrows);
    g->view.w = W;
    g->view.h = H;
    g->view.ox = ox;
    g->view.oy = oy;
    vec_clear(&g->view.hits);
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        if (e->acts || e->walker) {
            vec_push(&g->view.hits, ((gameHit){*e, e->thing, e->walker}));
        }
    }

    lap(r, game_StGather, &tm);
    // sprites are most of a frame's cost: draw horizontal bands at once, each casting its shadows and then its sprites
    // in depth order (one pass, so the cores wake once); the ripples follow
    gameHole holes[2];
    int nholes = 0;
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        if (e->walker) {
            holes[nholes++] = (gameHole){e->x, e->y - 9, 7, 0.7, i}; // tall enough for hat to boots
        } else if (hasDog && e->s == dogE.s && e->x == dogE.x && e->y == dogE.y && e->row == dogE.row) {
            holes[nholes++] = (gameHole){e->x, e->y - 6, 5, 1, i};
        }
    }
    for (int k = 0; k < nholes; k++) {
        bool used = false; // a hole no leaves cover is dropped, so it cannot spare a ghost behind a hill
        for (int i = holes[k].after + 1; i < g->ds.len && !used; i++) {
            used = reaches(&holes[k], &g->ds.data[i], i);
        }
        if (!used) {
            holes[k--] = holes[--nholes];
        }
    }
    for (int k = 0; k < nholes; k++) { // once here, not once per band: only leaves that reach a hole test pixels
        for (int i = holes[k].after + 1; i < g->ds.len; i++) {
            g->ds.data[i].holes |= (uint8_t)(reaches(&holes[k], &g->ds.data[i], i) << k);
        }
    }
    spriteJob sj = {g, img, d, H, holes, nholes};
    game_inRows(H, spriteBand, &sj);
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        if (e->walker && g->Player.Wading) {
            ripple(img, e->x, e->y - 4, 5 + (double)(g->Tick / 8 % 4));
        } else if (e->wade > 0) {
            ripple(img, e->x, e->y - imin(e->wade, 4), 4 + (double)(g->Tick / 8 % 3));
        }
    }
    game_Game_starsInWater(g, img, d, ox, oy, t); // found now, while open water still has its own colour
    lap(r, game_StSprites, &tm);
    mask walker = {0};
    if (g->Player.Wading) {
        walker = silhouette(img, &wk, wk.y - 4, NULL, holes, nholes); // above the waterline only
    } else {
        walker = silhouette(img, &wk, img->rect.max.y, NULL, holes, nholes);
    }
    if (hasDog && !g->dog->Swimming) {
        int below = img->rect.max.y;
        if (dogE.wade > 0) {
            below = dogE.y - imin(dogE.wade, 4);
        }
        mask m = silhouette(img, &dogE, below, &walker, holes, nholes); // never ghosted over the walker before it
        free(m.bits);
    }
    if (g->spinT > 0) {
        blend(r, &walker, 0.45); // time stands still and the land smears round the walker
    }
    free(walker.bits);
    drawDogSplash(g, img, ox, oy);
    drawFlock(g, img, ox, oy);
    lap(r, game_StPost, &tm);
    game_Game_clouds(g, img, d, ox);
    lap(r, game_StSky, &tm);
    double sn = game_Game_snowing(g);
    if (sn > 0.01) {
        game_Game_snowfall(g, img, sn);
    } else {
        game_Game_rain(g, img);
    }
    lap(r, game_StWeather, &tm);
    g->lights.data[0].x = wk.x;
    g->lights.data[0].y = wk.y - 8;
    game_Game_grade(g, img, g->lights.data, g->lights.len);
    if (lit) {
        game_Game_windows(img, g->lights.data + 1, g->lights.len - 1);
    }
    game_Game_lingerLights(g, img, d, ox, oy);
    lap(r, game_StGrade, &tm);
    game_Game_starsShine(g, img);
    game_Game_fireflies(g, img, ox, oy);
    game_Game_dreamDraw(g, img);
    game_Game_drawPointer(g, img, ox, oy);
    lap(r, game_StOverlay, &tm);
}
