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
    game_Chunks_Warm(g->Chunks, game_floorDiv(ox - 40, game_CS), game_floorDiv(ox + w + 40, game_CS),
                     game_floorDiv((int)((double)(oy - game_maxRise) / art_Squash) - 2, game_CS),
                     game_floorDiv(near, game_CS));
}

// same compares things by kind and place, since flags like Snowy are added when a chunk bakes.
bool game_same(WorldThing a, WorldThing b) { return a.Kind == b.Kind && a.WX == b.WX && a.WY == b.WY; }

#define hazeFrom 50.0  // ground this far below the camera's ground starts to fade
#define hazeSpan 120.0 // and over this much more reaches the full haze
#define hazeFull 128   // of 256: at most half way to the haze colour, so far land keeps its own colours
static const uint8_t hazeRGB[3] = {0xC4, 0xB4, 0xCC};

// hazeOf is how hazy something standing on ground of height h looks from ground at camZ.
static int hazeOf(double camZ, double h) {
    return iclamp((int)((camZ - h - hazeFrom) * hazeFull / hazeSpan), 0, hazeFull);
}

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
    for (int y = y0; y < y1; y++) {
        const int32_t *rows = j->d->Row + (size_t)y * (size_t)W;
        uint8_t *px = j->img->pix + (size_t)y * (size_t)j->img->stride;
        int line4 = cam4 - from4 + 4 * (j->oy + y);
        for (int x = 0; x < W; x++) {
            int below4 = line4 - rows[x] * 3; // 3 quarters: a world row is art_Squash of a screen row
            if (below4 > 0) {
                hazePx(px + x * 4, imin(hazeFull, below4 * hazeFull / span4));
            }
        }
    }
}

// blitRows draws only rows y0..y1 of the frame, so bands of the frame can be drawn at once on separate cores.
static void blitRows(Image *dst, const ArtDepth *d, const gameDrawable *e, int cut, int y0, int y1) {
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
            if (x < 0 || x >= W || (int)rows[x] > e->row) {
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
static mask silhouette(Image *img, const gameDrawable *e, int below, const mask *skip) {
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
            if (pt_in(p, img->rect) && memcmp(&o, &c, sizeof c) != 0 && !maskHas(skip, p.x, p.y)) {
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

// drawFlock flies the birds 60 px above the land and drops their shadows straight down onto it.
static void drawFlock(Game *g, Image *img, int ox, int oy) {
    const GameFlock *f = g->flock;
    if (f == NULL) {
        return;
    }
    const ArtSprite *b = art_Creature("bird", (g->Tick / 8 % 2) ? "down" : "up");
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
        int x = (int)vx - ox, sy = (int)gy - oy, y = (int)(gy - 60) - oy;
        for (int yy = 0; yy < rect_dy(b->Img->rect); yy++) {
            for (int xx = 0; xx < rect_dx(b->Img->rect); xx++) {
                if (image_at(b->Img, xx, yy).a != 0) {
                    art_Shade(img, x + xx - b->AX, sy + yy - b->AY, 0.3);
                }
            }
        }
        art_Blit(img, b, x, y, f->VX < 0);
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
} terrainJob;

// terrainBand draws the ground for one band of screen columns. Each column is its own painter's walk from the nearest
// world row to the farthest, keeping the highest pixel it has covered (top). The rows are the outer loop and the
// columns the inner one, so chunk cells and pixels are read and written along memory rather than across it; a column
// at a time, every step was a cache miss, and the ground was most of a frame.
static void terrainBand(void *ctx, int band) {
    const terrainJob *j = ctx;
    Image *img = j->img;
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int s0 = band * j->W / j->bands, s1 = (band + 1) * j->W / j->bands;
    int *tops = j->tops;
    for (int sx = s0; sx < s1; sx++) {
        tops[sx] = H;
    }
    int live = s1 - s0;
    int cxi0 = game_floorDiv(s0 + j->ox, game_CS);
    int lx0 = s0 + j->ox - cxi0 * game_CS;
    double dawn = j->g->dawn;
    for (int wy = j->near; live > 0; wy--) {
        double base = (double)wy * art_Squash + (-(double)j->oy);
        if (base < 0) {
            break; // farther rows project above the frame
        }
        int cy = game_floorDiv(wy, game_CS);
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
            if (water) {
                c = art_WaterColorN((double)ch->depth[i], wx, wy, j->t, (double)ch->wn[i]);
            } else if (dawn > 0 && ch->rime[i] > 0 && art_Rand01(72, wx, wy) < dawn * (double)ch->rime[i] / 255 * 0.6) {
                c = art_Frosted(c, 0.5);
            }
            int span = top - y;
            for (int py = imax(y, 0); py < top; py++) {
                Color cc = c;
                if (water || py <= y + 1) {
                } else if (span > 8) {
                    cc = art_BankColor(ch->kind[i], wx, py - y, span); // a tall face: exposed earth
                } else if (span > 2) {
                    // a short face on a mid-steep slope is the same ground turned from the sun; earth here hatched
                    // in stripes
                    cc = art_Darken(c, 0.025 * (double)(py - y) + 0.1);
                }
                uint8_t *o = img->pix + py * img->stride + sx * 4; // straight into the pixels
                o[0] = cc.r;
                o[1] = cc.g;
                o[2] = cc.b;
                o[3] = 255;
                j->d->Row[py * W + sx] = (int32_t)wy;
            }
            tops[sx] = y;
            if (y <= 0) {
                live--;
            }
        }
    }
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
        if (water || py <= y + 1) {
        } else if (span > 8) {
            cc = art_BankColor(ch->kind[i], wx, py - y, span);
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
    box[0] = game_floorDiv((int)floor(x0), game_CS);
    box[1] = game_floorDiv((int)floor(x1), game_CS);
    box[2] = game_floorDiv((int)floor(y0), game_CS);
    box[3] = game_floorDiv((int)floor(y1), game_CS);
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
} spriteJob;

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
        } else if (e->wade > 0) {
            cut = e->y - imin(e->wade, 4);
        }
        blitRows(j->img, j->d, e, cut, y0, y1);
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
    int cx0 = game_floorDiv(ox, game_CS), cx1 = game_floorDiv(ox + W - 1, game_CS);
    int cy0 = game_floorDiv((int)((double)(oy - game_maxRise) / art_Squash) - 2, game_CS),
        cy1 = game_floorDiv(near, game_CS);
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
    for (int cy = cy0 - my; cy <= cy1 + my; cy++) {
        for (int cx = cx0 - mx; cx <= cx1 + mx; cx++) {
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
                     .quarter = turned && g->yaw == (double)g->View * M_PI / 2 ? g->View & 3 : 0};
    parallel_for(tj.bands, tj.quarter ? terrainBandQuarter : turned ? terrainBandTurned : terrainBand, &tj);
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
    int ty0 = game_floorDiv((int)((double)(oy - 60) / art_Squash), game_CS), ty1 = game_floorDiv(near, game_CS);
    int tx0 = game_floorDiv(ox - 40, game_CS), tx1 = game_floorDiv(ox + W + 40, game_CS);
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
                                  .shadow = th.Shadow};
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
        gameDrawable e = {
            .s = art_Turned(world_Kind_Creature(th.Kind), game_Actor_Frame(a), game_Game_viewTurn(g, a->turn)),
            .x = (int)round(vx) - ox,
            .y = ground(g, a->X, a->Y, vy, oy),
            .row = (int)floor(vy),
            .shadow = th.Shadow};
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
    for (int i = 0; hazy && i < g->ds.len; i++) {
        gameDrawable *e = &g->ds.data[i];
        e->haze = hazeOf(g->camZ, (double)e->row * art_Squash - (double)(oy + e->y)); // by the ground it stands on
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
    spriteJob sj = {g, img, d, H};
    game_inRows(H, spriteBand, &sj);
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        if (e->walker && g->Player.Wading) {
            ripple(img, e->x, e->y - 4, 5 + (double)(g->Tick / 8 % 4));
        } else if (e->wade > 0) {
            ripple(img, e->x, e->y - imin(e->wade, 4), 4 + (double)(g->Tick / 8 % 3));
        }
    }
    lap(r, game_StSprites, &tm);
    mask walker = {0};
    if (g->Player.Wading) {
        walker = silhouette(img, &wk, wk.y - 4, NULL); // above the waterline only
    } else {
        walker = silhouette(img, &wk, img->rect.max.y, NULL);
    }
    if (hasDog && !g->dog->Swimming) {
        int below = img->rect.max.y;
        if (dogE.wade > 0) {
            below = dogE.y - imin(dogE.wade, 4);
        }
        mask m = silhouette(img, &dogE, below, &walker); // never ghosted over the walker standing in front of it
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
    lap(r, game_StGrade, &tm);
    game_Game_fireflies(g, img, ox, oy);
    game_Game_drawPointer(g, img, ox, oy);
    lap(r, game_StOverlay, &tm);
}
