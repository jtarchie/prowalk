// Looking up: from a seat the view tilts off the land to the sky above the real skyline, at any hour.
#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

enum {
    lookTicks = 60,   // the tilt takes a second each way
    lookWait = 18,    // and waits this long first, while the land ahead is traced a little each frame
    lookStars = 4200, // one sky per world
    lookPW = 1440,    // the land strip's columns: the whole circle, a quarter of a degree each
    lookLow = 40,     // rows of land kept under the horizon
    lookFar = 2400,   // how far out the skyline is traced, in world pixels
    lookEye = 8,      // the eye's height over the ground the walker sits on
    lookNear = 300,   // trees and other standing things are drawn out to here
    lookGrid = 4,     // clouds are worked out every fourth pixel and smoothed between
};
#define lookFx ((double)lookPW / (2 * M_PI)) // sky pixels per radian across: 120 degrees fill a 480 px frame
#define lookHighH 1400.0                     // the thin high cloud that is always there, and shades nothing
#define lookHighAt 0.47                      // how thick that cloud's noise must be to show
#define lookCloudH 420.0                     // how high the clouds that shade the land float over the walker

typedef struct {
    float x, y, z, b;
    uint8_t tint;
} lookStar;

typedef struct {
    double d, col, base;
    const ArtSprite *s;
    bool flip;
} lookThing;

typedef struct {
    int x, y;
    double a;
} lookWet;

struct gameLook {
    bool made;
    uint64_t seed;
    lookStar stars[lookStars];
    double gal[3];          // the pole of the band most faint stars keep to
    Image *pano;            // the land as a strip of the whole circle: its day colour, and in alpha how far off it is
    uint8_t state[lookPW];  // per column: 0 not traced, 1 land traced, 2 standing things drawn too
    uint16_t ridge[lookPW]; // the highest land row in each column
    int ph, hz, fh;         // the strip's rows, its horizon row, and the frame height it was shaped for
    double fy;              // rows per radian of height
    double px, py, z0;      // where it was traced from
    bool valid, placed;
    int fill;         // how far round the rest of the circle has been traced in the background
    double lift, yaw; // rows the horizon is pushed down so a hollow still shows sky, and the eased facing
    uint8_t *mask;    // this frame: 0 open sky, 1 cloud, 2 thin high cloud, 255 land
    float *cloud, *cir, *cosd, *band;
    int *pcol;
    int mw, mh;
    double cirYaw, cirHz; // the view the high cloud was last worked out for
    int cirTurn;          // which twelfth of its rows is worked out this frame
    VEC(lookWet) wet;     // stars lying on still water in the land view's last frame
};

void game_look_free(struct gameLook *l) {
    if (l == NULL) {
        return;
    }
    image_free(l->pano);
    free(l->mask);
    free(l->cloud);
    free(l->cir);
    free(l->cosd);
    free(l->band);
    free(l->pcol);
    vec_free(&l->wet);
    free(l);
}

static uint64_t mix(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static double u01(uint64_t *s) {
    s[0] = mix(s[0]);
    return (double)(s[0] >> 11) / 9007199254740992.0;
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// makeStars scatters a world's stars: the same seed is the same sky, however often it is looked at.
static void makeStars(struct gameLook *l, uint64_t seed) {
    uint64_t s = mix(seed ^ 0x51a7);
    double gz = u01(&s) * 1.2 - 0.6, ga = u01(&s) * 2 * M_PI, gr = sqrt(1 - gz * gz);
    l->gal[0] = gr * cos(ga);
    l->gal[1] = gr * sin(ga);
    l->gal[2] = gz;
    for (int i = 0; i < lookStars; i++) {
        double z = u01(&s) * 2 - 1, a = u01(&s) * 2 * M_PI, r = sqrt(1 - z * z), x = r * cos(a), y = r * sin(a);
        if (i % 5 < 2) { // two in five crowd toward one great circle: the Milky Way
            double d = x * l->gal[0] + y * l->gal[1] + z * l->gal[2], k = d * (1 - pow(u01(&s), 0.4));
            x -= l->gal[0] * k;
            y -= l->gal[1] * k;
            z -= l->gal[2] * k;
            double n = sqrt(x * x + y * y + z * z);
            x /= n;
            y /= n;
            z /= n;
        }
        double b = pow(u01(&s), 5.0);
        int tint = u01(&s) < 0.12 ? 1 : (u01(&s) < 0.15 ? 2 : 0);
        l->stars[i] = (lookStar){(float)x, (float)y, (float)z, (float)b, (uint8_t)tint};
    }
    l->made = true;
    l->seed = seed;
}

static struct gameLook *lookOf(Game *g) {
    if (g->look == NULL) {
        g->look = xcalloc(1, sizeof *g->look);
    }
    if (!g->look->made || g->look->seed != g->World->Seed) {
        makeStars(g->look, g->World->Seed);
    }
    return g->look;
}

int game_Game_Look(const Game *g) {
    if (g->Up) {
        return 2;
    }
    return g->Player.Sitting && !g->Player.Rowing && g->tilt <= 0 && g->spinT == 0 ? 1 : 0;
}

void game_Game_lookIdle(Game *g) {
    if (!g->AutoLook) {
        return;
    }
    double sa, sz;
    game_Sky_Sun(g->Sky, &sa, &sz);
    const gameWeather *n = &g->Sky->Now;
    // by the seat and the day, never the dice the weather and the walker share: nothing else may shift
    uint64_t h = mix(art_Hash(g->World->Seed + 77, (int)g->Player.X, (int)g->Player.Y) ^ (uint64_t)floor(g->Sky->Day));
    if (sa < 12 * M_PI / 180 && n->Cloud < 0.5 && n->Rain < 0.05 && n->Fog < 0.1 && h % 2 == 0) {
        g->Up = true; // a clear evening or night
        g->lookT = 0;
    }
}

void game_Game_look(Game *g, GameInput *in) {
    GamePlayer *p = &g->Player;
    bool press = in->Pointer && in->Down && !g->lookHeld;
    g->lookHeld = in->Pointer && in->Down;
    if (!g->Up && g->tilt <= 0) {
        if (!in->Look || g->spinT > 0 || p->Wading || p->Rowing) {
            in->Look = false;
            return; // nowhere to sit in the water or a boat, and a turning view holds still
        }
        if (!p->Sitting) {
            game_Game_sit(g);
        }
        g->rest = 0;
        g->Wandering = false;
        g->chose = true;
        g->Up = true;
        g->lookT = 0;
        g->lookAfter = 0;
    } else if (g->Up && in->Look && !g->chose) {
        g->rest = 0; // the idle walker looked up by itself, and now the player has taken the view over
        g->Wandering = false;
        g->chose = true;
    } else if (g->Up) {
        bool walk = hypot(in->DX, in->DY) > 0.01;
        if (in->Look || in->Sit || in->ToggleWander || walk || press) {
            g->Up = false;
            g->lookAfter = in->Sit ? game_lookStand : in->ToggleWander ? game_lookWander : 0;
        } else if (in->Turn != 0 && g->tilt >= 1) {
            g->View = (g->View + (in->Turn > 0 ? 1 : -1) + 4) % 4; // only the sky swings: time keeps running
            g->yaw = (double)g->View * M_PI / 2;
            g->lookTurned = true;
        }
    } else if (in->Look) {
        g->Up = true; // pressed again on the way down: back up from where it is
        g->lookAfter = 0;
    }
    if (g->Up && (!p->Sitting || (!g->chose && g->rest < lookTicks + 30))) {
        g->Up = false; // stood up some other way, or the idle walker's rest is nearly over
    }
    if (g->Up) {
        g->lookT++;
        if (g->lookT > lookWait) {
            g->tilt = fmin(1, g->tilt + 1.0 / (double)lookTicks);
        }
    } else {
        g->tilt = fmax(0, g->tilt - 1.0 / (double)lookTicks);
        if (g->tilt <= 0 && g->lookAfter != 0) {
            game_Game_stand(g);
            if (g->lookAfter == game_lookWander) {
                g->Wandering = true;
                g->idle = 0;
            }
            g->lookAfter = 0;
        }
    }
    // whatever else was pressed waits for the land: a held walk key stands the walker once the view is back down
    in->DX = in->DY = 0;
    in->Sit = in->ToggleWander = in->Look = in->Pointer = in->Down = in->Run = false;
    in->Turn = 0;
}

static void shape(struct gameLook *l, int H) {
    // an upright phone is taller than the sky is high: stretch it so the frame's top is still short of straight up
    l->fy = fmax(lookFx, (double)(H - lookLow) / (85 * M_PI / 180));
    l->hz = (int)ceil(l->fy * M_PI / 2);
    l->ph = l->hz + lookLow;
    l->fh = H;
    if (l->pano == NULL || rect_dy(l->pano->rect) != l->ph) {
        image_free(l->pano);
        l->pano = image_new(rect(0, 0, lookPW, l->ph));
    }
}

static int distCode(double d) { return imax(1, imin(255, 1 + (int)(log(d / 3) / log((double)lookFar / 3.0) * 254))); }

// stretch paints the land at distance d along a column's bearing over whatever rows it stands above the nearer land.
static void stretch(Game *g, struct gameLook *l, int c, double d, double x, double y, ArtSample s, int *top) {
    World *w = g->World;
    int row = imax(0, (int)floor((double)l->hz - l->fy * atan2(fmax(s.H, s.WaterH) - l->z0, d)));
    if (row >= top[0]) {
        return;
    }
    Color k;
    if (s.WaterH > s.H) {
        k = art_WaterColor(s.WaterH - s.H, (int)floor(x), (int)floor(y), 0);
    } else {
        double ex = world_World_AtF(w, x + 3, y, NULL).H, sy = world_World_AtF(w, x, y + 3, NULL).H;
        k = art_LandColor(s, (int)floor(x), (int)floor(y), (ex - s.H) * 4 / 3, (sy - s.H) * 4 / 3);
    }
    uint8_t px[8] = {k.r, k.g, k.b, (uint8_t)distCode(d), k.r, k.g, k.b, (uint8_t)distCode(d)};
    for (int r = row; r < top[0]; r++) {
        memcpy(l->pano->pix + (size_t)r * (size_t)l->pano->stride + (size_t)c * 4, px, 8);
    }
    top[0] = row;
}

// columns c and c+1 share one trace: a slope hides the doubling in its own stair steps
static void traceColumn(Game *g, struct gameLook *l, int c) {
    double az = (double)c * 2 * M_PI / (double)lookPW, ux = sin(az), uy = -cos(az);
    for (int r = 0; r < l->ph; r++) {
        memset(l->pano->pix + (size_t)r * (size_t)l->pano->stride + (size_t)c * 4, 0, 8);
    }
    int top = l->ph;
    double last = 3, d = 3;
    while (d < (double)lookFar && top > 0) {
        ArtSample s = world_World_AtF(g->World, l->px + ux * d, l->py + uy * d, NULL);
        int gap = top - (int)floor((double)l->hz - l->fy * atan2(fmax(s.H, s.WaterH) - l->z0, d));
        for (int k = 1, n = imin(8, gap / 2); k < n; k++) {
            double e = last + (d - last) * k / n; // a face this steep: a path across it would be one block
            stretch(g, l, c, e, l->px + ux * e, l->py + uy * e,
                    world_World_AtF(g->World, l->px + ux * e, l->py + uy * e, NULL), &top);
        }
        stretch(g, l, c, d, l->px + ux * d, l->py + uy * d, s, &top);
        last = d;
        d *= 1.05;
    }
    l->state[c] = l->state[c + 1] = 1;
    l->ridge[c] = l->ridge[c + 1] = (uint16_t)top;
}

static int farFirst(const void *a, const void *b) {
    double x = ((const lookThing *)a)->d, y = ((const lookThing *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

// trees and other tall things keep their own sprites, grown as they near, behind any land in front of them
static void standing(Game *g, struct gameLook *l) {
    enum { most = 512 };
    static lookThing ts[most]; // only ever touched from the drawing thread
    int n = 0;
    for (int cy = floor_div((int)l->py - lookNear, game_CS); cy <= floor_div((int)l->py + lookNear, game_CS); cy++) {
        for (int cx = floor_div((int)l->px - lookNear, game_CS); cx <= floor_div((int)l->px + lookNear, game_CS);
             cx++) {
            const gameChunk *ch = game_Chunks_peek(g->Chunks, cx, cy);
            for (int i = 0; ch != NULL && i < ch->things.len && n < most; i++) {
                const WorldThing *t = &ch->things.data[i];
                const ArtSprite *s = ch->sprites[i];
                double dx = (double)t->WX - l->px, dy = (double)t->WY - l->py, d = hypot(dx, dy);
                if (s == NULL || d < 6 || d > (double)lookNear || rect_dy(s->Img->rect) < 14 ||
                    game_isAnimal(t->Kind) || t->Kind == world_Waterfall || t->Kind == world_Dock ||
                    t->Kind == world_Boat) {
                    continue; // too small to stand against the sky, lying flat, or drawn live
                }
                ts[n++] = (lookThing){d, atan2(dx, -dy) * (double)lookPW / (2 * M_PI),
                                      world_World_Surface(g->World, (double)t->WX, (double)t->WY), s, t->Flip};
            }
        }
    }
    qsort(ts, (size_t)n, sizeof ts[0], farFirst);
    uint8_t *pix = l->pano->pix;
    size_t stride = (size_t)l->pano->stride;
    for (int c = 0; c < lookPW; c++) {
        if (l->state[c] != 1) {
            continue;
        }
        l->state[c] = 2;
        for (int i = 0; i < n; i++) {
            const lookThing *t = &ts[i];
            const Image *si = t->s->Img;
            int sw = rect_dx(si->rect), sh = rect_dy(si->rect);
            double de = fmax(t->d, lookFx / 3); // nearer than this a sprite's pixels would show as blocks
            double sx = lookFx / de,
                   sy = sx; // square, even where a tall phone stretches the sky: a sprite keeps its shape
            double dc = remainder((double)c - t->col, (double)lookPW);
            int u = (int)floor((double)t->s->AX + 0.5 + (t->flip ? -dc : dc) / sx);
            if (u < 0 || u >= sw) {
                continue;
            }
            double base = (double)l->hz - l->fy * atan2(t->base - l->z0, t->d);
            int r0 = imax(0, (int)floor(base - (double)t->s->AY * sy)), r1 = imin(l->ph - 1, (int)ceil(base));
            uint8_t code = (uint8_t)distCode(t->d);
            for (int r = r0; r <= r1; r++) {
                int v = (int)floor((double)t->s->AY + ((double)r - base) / sy);
                if (v < 0 || v >= sh) {
                    continue;
                }
                const uint8_t *q = si->pix + image_off(si, si->rect.min.x + u, si->rect.min.y + v);
                uint8_t *o = pix + (size_t)r * stride + (size_t)c * 4;
                if (q[3] < 128 || (o[3] != 0 && o[3] < code)) {
                    continue; // clear, or land stands in front
                }
                o[0] = q[0];
                o[1] = q[1];
                o[2] = q[2];
                o[3] = code;
            }
        }
    }
}

static int wrapCol(int c) { return ((c % lookPW) + lookPW) % lookPW; }

void game_Game_lookTrace(Game *g, GameRenderer *r, bool all) {
    struct gameLook *l = lookOf(g);
    const GamePlayer *p = &g->Player;
    int W = rect_dx(r->Img->rect), H = rect_dy(r->Img->rect);
    if (!l->valid || l->fh != H || l->px != p->X || l->py != p->Y) {
        shape(l, H);
        memset(l->state, 0, sizeof l->state);
        l->px = p->X;
        l->py = p->Y;
        l->z0 = world_World_Surface(g->World, p->X, p->Y) + (double)lookEye + p->Lift;
        l->valid = true;
        l->placed = false;
        l->fill = 0;
    }
    // what the frame shows comes first, from its middle out; then a little more of the circle each frame, for turning
    int c0 = (int)lround((l->placed ? l->yaw : g->yaw) * (double)lookPW / (2 * M_PI)) & ~1, half = W / 2 + 4;
    int budget = all ? lookPW : (W + 8) / (2 * lookWait) + 1;
    bool seen = true;
    for (int k = 0; k <= half && budget > 0; k += 2) {
        for (int sgn = -1; sgn <= 1 && budget > 0; sgn += 2) {
            int c = wrapCol(c0 + sgn * k);
            if (l->state[c] == 0) {
                traceColumn(g, l, c);
                budget--;
                seen = seen && budget > 0;
            }
        }
    }
    for (int n = 0; seen && n < 6 && l->fill < lookPW; l->fill += 2) {
        if (l->state[l->fill] == 0) {
            traceColumn(g, l, l->fill);
            n++;
        }
    }
    standing(g, l);
}

// sky colour by the sun's height: straight up, then at the horizon
typedef struct {
    double a, zr, zg, zb, hr, hg, hb;
} skyKey;

static const skyKey skyKeys[] = {
    {-30, 24, 18, 34, 62, 46, 74},     {-14, 26, 20, 38, 66, 48, 78},     {-8, 46, 34, 66, 120, 76, 104},
    {-3, 74, 64, 116, 226, 128, 112},  {2, 92, 104, 164, 248, 162, 108},  {8, 104, 140, 196, 244, 200, 150},
    {20, 98, 150, 208, 214, 222, 222}, {90, 92, 148, 210, 200, 220, 230},
};

static void skyColours(double deg, double z[3], double h[3]) {
    size_t n = sizeof skyKeys / sizeof skyKeys[0], i = 1;
    while (i < n - 1 && deg > skyKeys[i].a) {
        i++;
    }
    const skyKey *a = &skyKeys[i - 1], *b = &skyKeys[i];
    double f = clamp01((deg - a->a) / (b->a - a->a));
    z[0] = a->zr + (b->zr - a->zr) * f;
    z[1] = a->zg + (b->zg - a->zg) * f;
    z[2] = a->zb + (b->zb - a->zb) * f;
    h[0] = a->hr + (b->hr - a->hr) * f;
    h[1] = a->hg + (b->hg - a->hg) * f;
    h[2] = a->hb + (b->hb - a->hb) * f;
}

static void put(uint8_t *o, double r, double g, double b) {
    o[0] = game_clampByte(r);
    o[1] = game_clampByte(g);
    o[2] = game_clampByte(b);
    o[3] = 255;
}

static void glint(Image *img, const uint8_t *mask, int W, int rows, int x, int y, const double c[3], double a) {
    if (x < 0 || y < 0 || x >= W || y >= rows || mask[(size_t)y * (size_t)W + (size_t)x] != 0) {
        return; // off the frame, or behind land or cloud
    }
    uint8_t *o = img->pix + (size_t)y * (size_t)img->stride + (size_t)x * 4;
    put(o, o[0] + c[0] * a, o[1] + c[1] * a, o[2] + c[2] * a);
}

// starTurn is how far the star field has turned: once round each day, so every night is the same night.
static double starTurn(const Game *g) { return game_Sky_TimeOfDay(g->Sky) * 2 * M_PI + 0.9 - 0.95 * 2 * M_PI; }

// out comes right, ahead in the first view, and up; the stars circle a point behind that view, 46 degrees up
static void toLocal(const double e[3], double ch, double sh, double o[3]) {
    static const double cl = 0.6946583704589973, sl = 0.7193398003386511;
    double x = ch * e[0] - sh * e[1], y = sh * e[0] + ch * e[1];
    o[0] = -x;
    o[1] = -(y * sl + e[2] * cl);
    o[2] = -y * cl + e[2] * sl;
}

// a cloud's lit colour and its shaded middle, by the sun's height: the sunset runs gold, orange, red, pink, dusk
typedef struct {
    double a, r, g, b;
} cKey;
static const cKey litKeys[] = {{-9, 64, 52, 86},  {-6, 150, 78, 132}, {-3.5, 232, 92, 118}, {-1.5, 252, 108, 72},
                               {1, 255, 156, 76}, {4, 255, 206, 128}, {8, 255, 236, 200},   {14, 252, 249, 244}};
static const cKey coreKeys[] = {
    {-9, 40, 32, 52}, {-4, 74, 58, 96}, {0, 104, 84, 120}, {6, 170, 168, 186}, {14, 226, 219, 222}};
static void keyAt(const cKey *k, size_t n, double d, double o[3]) {
    size_t i = 1;
    while (i < n - 1 && d > k[i].a)
        i++;
    double f = clamp01((d - k[i - 1].a) / (k[i].a - k[i - 1].a));
    o[0] = k[i - 1].r + (k[i].r - k[i - 1].r) * f;
    o[1] = k[i - 1].g + (k[i].g - k[i - 1].g) * f;
    o[2] = k[i - 1].b + (k[i].b - k[i - 1].b) * f;
}
// only rows shift..shift+rows-1 of the sky view are painted, at the frame's top: the tilt shows the rest as land
static void drawSky(Game *g, Image *img, struct gameLook *l, int shift, int rows) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    if (l->mw != W || l->mh != H) {
        l->mw = W;
        l->mh = H;
        l->mask = xrealloc(l->mask, (size_t)W * (size_t)H);
        l->cloud = xrealloc(l->cloud, sizeof(float) * (size_t)(W / lookGrid + 2) * (size_t)(H / lookGrid + 2));
        l->cirHz = -1; // a new frame size: work the high cloud out afresh
        l->cir = xrealloc(l->cir, sizeof(float) * (size_t)(W / lookGrid + 2) * (size_t)(H / lookGrid + 2));
        l->cosd = xrealloc(l->cosd, sizeof(float) * (size_t)W);
        l->band = xrealloc(l->band, sizeof(float) * (size_t)W);
        l->pcol = xrealloc(l->pcol, sizeof(int) * (size_t)W);
    }
    const gameWeather *now = &g->Sky->Now;
    double sa, sz, lr, lg, lb, night;
    game_Sky_Sun(g->Sky, &sa, &sz);
    game_Sky_Light(g->Sky, &lr, &lg, &lb, &night);
    double deg = sa * 180 / M_PI, zc[3], hc[3];
    skyColours(deg, zc, hc);
    double low = clamp01(1 - fabs(deg - 1) / 14); // how near the sun is to the horizon
    double day = clamp01((deg + 6) / 14);
    double grey = fmin(0.85, (now->Rain + game_Game_snowing(g) * 0.5) * 1.4), fog = fmin(0.85, now->Fog);
    double starA = clamp01((-deg - 3) / 9) * (1 - grey) * (1 - fog);
    double cover = now->Cloud, th = 1 - cover * 0.55; // the land's own cloud threshold
    double horizon = (double)(H - lookLow) + l->lift;
    double ssa = sin(sa), csa = cos(sa);
    double st = starTurn(g), ch = cos(st), sh = sin(st), pole[3];
    toLocal(l->gal, ch, sh, pole);
    double glow1[257], glow2[257];
    for (int i = 0; i <= 256; i++) {
        double q = (double)i / 256, cs = 1 - 2 * q * q; // q is the sine of half the angle from the sun
        glow1[i] = exp((cs - 1) / 0.08) * (0.35 + 0.65 * low);
        glow2[i] = exp((cs - 1) / 0.6) * low * 0.5;
    }
    double haze[256];
    for (int i = 0; i < 256; i++) {
        double d = 3 * pow((double)lookFar / 3.0, (double)(i - 1) / 254);
        haze[i] = pow(clamp01((d - 60) / 1800), 0.7) * 0.75;
    }
    for (int x = 0; x < W; x++) {
        double az = l->yaw + ((double)x - (double)W / 2) / lookFx;
        l->cosd[x] = (float)cos(az - sz);
        l->band[x] = (float)(sin(az) * pole[0] + cos(az) * pole[1]);
        l->pcol[x] = wrapCol((int)floor(az * (double)lookPW / (2 * M_PI) + 0.5));
    }
    int gw = W / lookGrid + 2;
    bool clouds = cover > 0.05;
    for (int gy = shift / lookGrid; clouds && gy <= (shift + rows) / lookGrid + 1; gy++) {
        double alt = (horizon - (double)(gy * lookGrid)) / l->fy;
        for (int gx = 0; gx < gw; gx++) {
            float n = 0;
            if (alt > 0.04) {
                double az = l->yaw + ((double)(gx * lookGrid) - (double)W / 2) / lookFx, dist = lookCloudH / tan(alt);
                n = (float)art_FBM(g->World->Seed + 40, (l->px + sin(az) * dist - g->Sky->WindX) / 240,
                                   (l->py - cos(az) * dist - g->Sky->WindY) / 180, 3);
            }
            l->cloud[(size_t)gy * (size_t)gw + (size_t)gx] = n;
        }
    }
    double tw = clamp01(1 - fabs(deg + 1) / 11); // how much of a sunrise or sunset it is
    bool stale = l->cirYaw != l->yaw || l->cirHz != horizon;
    l->cirYaw = l->yaw;
    l->cirHz = horizon;
    l->cirTurn = (l->cirTurn + 1) % 12;
    for (int gy = 0; gy <= H / lookGrid + 1; gy++) {
        if (!stale && gy % 12 != l->cirTurn) {
            continue; // it drifts slowly: a twelfth of its rows a frame keeps up
        }
        double alt = (horizon - (double)(gy * lookGrid)) / l->fy;
        for (int gx = 0; gx < gw; gx++) {
            float n = 0;
            if (alt > 0) {
                double az = l->yaw + ((double)(gx * lookGrid) - (double)W / 2) / lookFx,
                       dist = lookHighH / (sin(alt) + 0.25);
                double wx = l->px + sin(az) * dist - g->Sky->WindX * 0.3,
                       wy = l->py - cos(az) * dist - g->Sky->WindY * 0.3;
                double kind = clamp01((art_FBM(g->World->Seed + 42, wx / 5200, wy / 5200, 2) - 0.44) /
                                      0.12); // streaks here, ripples there
                double bend = (art_FBM(g->World->Seed + 43, wx / 4200, wy / 4200, 2) - 0.5) *
                              5200; // so streaks curve and never all point one way
                double streak = art_FBM(g->World->Seed + 41, (wx + bend * 0.4) / 2400, (wy + bend) / 800, 3) - 0.07;
                double pf = art_FBM(g->World->Seed + 44, wx / 300, wy / 250, 3) - 0.05;
                n = (float)(streak * kind + pf * (1 - kind));
            }
            l->cir[(size_t)gy * (size_t)gw + (size_t)gx] = n;
        }
    }
    double ramp[2][65][3], core[3];
    for (int i = 0; i <= 64; i++) {
        double c = (double)i / 32 - 1;
        keyAt(litKeys, sizeof litKeys / sizeof litKeys[0], deg + 3 * c, ramp[0][i]);
        keyAt(litKeys, sizeof litKeys / sizeof litKeys[0], deg + 1 + 2 * c, ramp[1][i]);
    }
    keyAt(coreKeys, sizeof coreKeys / sizeof coreKeys[0], deg, core);
    double hs = clamp01(-deg / 7) * 7 * M_PI / 180 + 0.03, below = clamp01(-deg / 4);
    double fogl = 60 + 150 * day, greyl = 50 + 105 * day;
    double dark = 1 - 0.08 * cover * (1 - night) - 0.32 * now->Rain * (1 - 0.7 * night); // as the land's own grade
    double far[3] = {hc[0] + (greyl - hc[0]) * grey, hc[1] + (greyl + 2 - hc[1]) * grey,
                     hc[2] + (greyl + 10 - hc[2]) * grey};
    lr *= dark;
    lg *= dark;
    lb *= dark;
    for (int y = 0; y < rows; y++) {
        int ys = y + shift, pr = ys - (int)lround(horizon) + l->hz;
        double alt = (horizon - (double)ys) / l->fy, t = pow(clamp01(alt / 0.9), 0.6), salt = sin(alt), calt = cos(alt);
        double R0 = hc[0] + (zc[0] - hc[0]) * t, G0 = hc[1] + (zc[1] - hc[1]) * t, B0 = hc[2] + (zc[2] - hc[2]) * t;
        double fade = clamp01((alt - 0.07) / 0.2), rise = fmin(1, alt / 0.25 + 0.2);
        const uint8_t *prow = pr >= 0 && pr < l->ph ? l->pano->pix + (size_t)pr * (size_t)l->pano->stride : NULL;
        uint8_t *o = img->pix + (size_t)y * (size_t)img->stride, *m = l->mask + (size_t)y * (size_t)W;
        int gy = ys / lookGrid;
        double fy = (double)(ys % lookGrid) / (double)lookGrid;
        const float *c0 = l->cloud + (size_t)gy * (size_t)gw, *c1 = c0 + gw;
        const float *h0 = l->cir + (size_t)gy * (size_t)gw, *h1 = h0 + gw;
        double hotA = exp(-fmax(alt, 0) / 0.09), yelA = exp(-(alt - 0.17) * (alt - 0.17) / 0.017) * 0.6;
        double shA = clamp01((hs - alt) / 0.05) * 0.6, pkA = exp(-(alt - hs - 0.07) * (alt - hs - 0.07) / 0.008) * 0.7;
        for (int x = 0; x < W; x++, o += 4) {
            const uint8_t *p = prow ? prow + (size_t)l->pcol[x] * 4 : NULL;
            if (p != NULL && p[3] != 0) {
                // land: its own colours under the hour's light, paling into the horizon with distance
                double hz = haze[p[3]], f = fog * (0.3 + 0.7 * hz / 0.75);
                double R = p[0] * lr, G = p[1] * lg, B = p[2] * lb;
                R += (far[0] - R) * hz;
                G += (far[1] - G) * hz;
                B += (far[2] - B) * hz;
                put(o, R + (fogl - R) * f, G + (fogl - G) * f, B + (fogl + 6 - B) * f);
                m[x] = 255;
                continue;
            }
            double R = R0, G = G0, B = B0;
            if (tw > 0) {
                double cd = (double)l->cosd[x], ws = cd > 0 ? cd * sqrt(cd) * tw : 0, wa = cd < 0 ? -cd * tw : 0;
                double a = yelA * ws;
                R += (255 - R) * a;
                G += (208 - G) * a;
                B += (120 - B) * a;
                a = hotA * ws;
                R += (244 - R) * a;
                G += (98 - 24 * below - G) * a;
                B += (50 + 30 * below - B) * a;
                a = pkA * wa;
                R += (232 - R) * a;
                G += (150 - G) * a;
                B += (176 - B) * a;
                a = shA * wa;
                R += (98 - R) * a;
                G += (104 - G) * a;
                B += (152 - B) * a;
            }
            double cs = salt * ssa + calt * csa * (double)l->cosd[x];
            int qi = (int)(sqrt(fmax(0, (1 - cs) / 2)) * 256);
            double gl = glow1[qi] + glow2[qi] * (1 - t), ga = fmin(gl, 0.85) * clamp01(day + 0.3);
            R += (255 - R) * ga;
            G += (200 - 50 * low - G) * ga;
            B += (140 - 60 * low - B) * ga;
            if (starA > 0) {
                double gb = calt * (double)l->band[x] + salt * pole[2];
                if (fabs(gb) < 0.3) {
                    double mw = exp(-(gb * gb) / 0.012) * rise * starA; // the Milky Way's own faint light
                    R += mw * 22;
                    G += mw * 18;
                    B += mw * 26;
                }
            }
            m[x] = 0;
            int ci = (int)((cs + 1) * 32);
            double fx = (double)(x % lookGrid) / (double)lookGrid;
            int gx = x / lookGrid;
            if (alt > 0) {
                double n = ((double)h0[gx] * (1 - fx) + (double)h0[gx + 1] * fx) * (1 - fy) +
                           ((double)h1[gx] * (1 - fx) + (double)h1[gx + 1] * fx) * fy;
                double a = clamp01((n - lookHighAt + 0.03) / 0.09) * fmin(1, alt / 0.03);
                if (a > 0.3 && art_Bayer(x, ys) < a * 1.1) { // hard dithered edges, as the land's clouds have
                    const double *c = ramp[1][ci];
                    double k = floor(clamp01((n - lookHighAt - 0.05) / 0.14) * 2.99) / 2 *
                               (0.3 + 0.5 * tw); // thick parts shade themselves, in steps
                    double thin =
                        0.78 + 0.22 * tw -
                        0.5 * (1 - day) * (1 - tw); // high cloud lets the sky through; at night it is barely there
                    R += (c[0] + (core[0] - c[0]) * k - R) * thin;
                    G += (c[1] + (core[1] - c[1]) * k - G) * thin;
                    B += (c[2] + (core[2] - c[2]) * k - B) * thin;
                    m[x] = starA > 0.5 ? 0 : 2; // by night the stars show through it
                }
            }
            if (clouds && alt > 0.04) {
                double n = ((double)c0[gx] * (1 - fx) + (double)c0[gx + 1] * fx) * (1 - fy) +
                           ((double)c1[gx] * (1 - fx) + (double)c1[gx + 1] * fx) * fy;
                double a = clamp01((n - th + 0.04) / 0.1) * fade; // far clouds shrink to specks: fade them out
                if (a > 0.4 && art_Bayer(x, ys) < a * 1.15) {     // thinner wisps would be lone specks
                    double thick = clamp01((n - th) / 0.12);      // thicker middles are darker underneath
                    const double *c = ramp[0][ci];
                    R = c[0] + (core[0] - c[0]) * thick;
                    G = c[1] + (core[1] - c[1]) * thick;
                    B = c[2] + (core[2] - c[2]) * thick;
                    m[x] = 1;
                }
            }
            R += (greyl - R) * grey; // rain greys the whole sky over
            G += (greyl + 2 - G) * grey;
            B += (greyl + 10 - B) * grey;
            put(o, R + (fogl - R) * fog, G + (fogl - G) * fog, B + (fogl + 6 - B) * fog);
        }
    }
    // stars come out as the sun sinks, the brightest first
    for (int i = 0; starA > 0 && i < lookStars; i++) {
        const lookStar *s = &l->stars[i];
        double e[3] = {(double)s->x, (double)s->y, (double)s->z}, v[3];
        toLocal(e, ch, sh, v);
        if (v[2] < 0) {
            continue;
        }
        double alt = asin(v[2]), da = remainder(atan2(v[0], v[1]) - l->yaw, 2 * M_PI);
        int x = (int)lround((double)W / 2 + da * lookFx), y = (int)lround(horizon - alt * l->fy) - shift;
        double b = (double)s->b * fmin(1, 0.35 + alt * 1.6);
        if (x < 0 || x >= W || y < 0 || y >= rows || b < (1 - starA) * 0.6) {
            continue;
        }
        b *= starA * (0.8 + 0.4 * (double)(mix((uint64_t)i * 977 + (uint64_t)(g->Tick / 10)) >> 40) / 16777216.0);
        static const double tints[3][3] = {{255, 244, 220}, {200, 218, 255}, {255, 206, 160}};
        const double *c = tints[s->tint];
        if (b < 0.02) {
            if ((mix((uint64_t)i) & 3) == 0) {
                glint(img, l->mask, W, rows, x, y, c, 0.18 * starA);
            }
            continue;
        }
        glint(img, l->mask, W, rows, x, y, c, fmin(1, 0.3 + b * 1.4));
        if (b > 0.45) {
            double a = fmin(0.7, (b - 0.4) * 1.4); // the few brightest are little crosses
            glint(img, l->mask, W, rows, x + 1, y, c, a);
            glint(img, l->mask, W, rows, x - 1, y, c, a);
            glint(img, l->mask, W, rows, x, y + 1, c, a);
            glint(img, l->mask, W, rows, x, y - 1, c, a);
        }
    }
    // the sun: a hard pixel disc, redder low down, hidden by land, cloud, rain and fog
    double sda = remainder(sz - l->yaw, 2 * M_PI), sun = (1 - grey) * (1 - fog);
    if (deg > -9 && sun > 0.3 && fabs(sda) < M_PI / 2) {
        double cx = (double)W / 2 + sda * lookFx, cy = horizon - sa * l->fy - (double)shift, rad = 5.2 + 2.3 * low;
        double sc[3] = {255, 244 - 44 * low, 214 - 110 * low};
        int vis = 0, hid = 0;
        for (int y = (int)(cy - rad); y <= (int)(cy + rad); y++) {
            for (int x = (int)(cx - rad); x <= (int)(cx + rad); x++) {
                if (hypot((double)x + 0.5 - cx, (double)y + 0.5 - cy) > rad)
                    continue;
                bool land =
                    y >= rows || (x >= 0 && x < W && y >= 0 && l->mask[(size_t)y * (size_t)W + (size_t)x] == 255);
                vis += !land;
                hid += land;
            }
        }
        bool flash = deg < 4 && vis > 0 && vis <= 18 && hid > vis * 3; // the last sliver over the land goes green
        if (flash) {
            sc[0] = 150;
            sc[1] = 255;
            sc[2] = 150;
        }
        for (int y = imax(0, (int)(cy - rad - 2)); y <= imin(rows - 1, (int)(cy + rad + 2)); y++) {
            for (int x = imax(0, (int)(cx - rad - 2)); x <= imin(W - 1, (int)(cx + rad + 2)); x++) {
                double d = hypot((double)x + 0.5 - cx, (double)y + 0.5 - cy);
                double a = d <= rad ? 1 : d <= rad + 1.5 ? 0.45 : 0;
                uint8_t mk = l->mask[(size_t)y * (size_t)W + (size_t)x];
                if (a == 0 || mk == 255 || mk == 1) {
                    continue;
                }
                if (mk == 2)
                    a *= 0.8;
                uint8_t *o = img->pix + (size_t)y * (size_t)img->stride + (size_t)x * 4;
                put(o, o[0] + (sc[0] - o[0]) * a, o[1] + (sc[1] - o[1]) * a, o[2] + (sc[2] - o[2]) * a);
            }
        }
    }
}

// a reflection keeps its place round the walker, so the stars slide over a lake as it is walked beside
void game_Game_starsInWater(Game *g, const Image *img, const ArtDepth *d, int ox, int oy, double t) {
    double sa, sz;
    game_Sky_Sun(g->Sky, &sa, &sz);
    const gameWeather *now = &g->Sky->Now;
    double starA = clamp01((-sa * 180 / M_PI - 3) / 9) * (1 - fmin(1, now->Cloud * 1.2 + now->Rain * 2 + now->Fog));
    struct gameLook *l = lookOf(g);
    vec_clear(&l->wet);
    if (starA <= 0.05) {
        return;
    }
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    double st = starTurn(g), ch = cos(st), sh = sin(st), pvx, pvy;
    game_Game_toView(g, g->Player.X, g->Player.Y, &pvx, &pvy);
    for (int i = 0; i < lookStars; i++) {
        const lookStar *s = &l->stars[i];
        if (s->b < 0.1f) {
            continue; // the faint ones are lost in the ripples
        }
        double e[3] = {(double)s->x, (double)s->y, (double)s->z}, v[3], vx, vy;
        toLocal(e, ch, sh, v);
        if (v[2] < 0.15) {
            continue;
        }
        // straight up lies on the walker; lower stars lie further out, the way they stand in the sky
        double k = 260 / (v[2] + 0.3);
        game_Game_toView(g, g->Player.X + v[0] * k, g->Player.Y - v[1] * k, &vx, &vy);
        int x = (int)floor(pvx + (vx - pvx)) - ox, y = (int)floor(vy * art_Squash) - oy;
        if (x < 0 || y < 0 || x >= W || y >= H) {
            continue;
        }
        double wx, wy;
        game_Game_fromView(g, (double)(ox + x), (double)d->Row[(size_t)y * (size_t)W + (size_t)x], &wx, &wy);
        int ci;
        const gameChunk *c = game_Chunks_at(g->Chunks, (int)floor(wx), (int)floor(wy), &ci);
        const uint8_t *o = img->pix + (size_t)y * (size_t)img->stride + (size_t)x * 4;
        Color wc = art_WaterColorN((double)c->depth[ci], (int)floor(wx), (int)floor(wy), t, (double)c->wn[ci]);
        if (c->depth[ci] < 1.5f || abs(o[0] - wc.r) + abs(o[1] - wc.g) + abs(o[2] - wc.b) > 30) {
            continue; // land, ice, shallows too broken to mirror anything, or something stands over the water here
        }
        double a = starA * fmin(1, 0.45 + (double)s->b) *
                   (0.7 + 0.3 * (double)(mix((uint64_t)i * 977 + (uint64_t)(g->Tick / 12)) >> 40) / 16777216.0);
        vec_push(&l->wet, ((lookWet){x, y, a}));
    }
}

// the stars found on the water are laid down last, over the night's grade, or it would dim them to nothing
void game_Game_starsShine(Game *g, Image *img) {
    for (int i = 0; g->look != NULL && i < g->look->wet.len; i++) {
        lookWet w = g->look->wet.data[i];
        uint8_t *o = img->pix + (size_t)w.y * (size_t)img->stride + (size_t)w.x * 4;
        put(o, o[0] + (255 - o[0]) * w.a, o[1] + (244 - o[1]) * w.a, o[2] + (220 - o[2]) * w.a);
    }
}

// lit draws a sprite under the hour's light, as the land's own grade would have.
static void lit(Image *img, const ArtSprite *s, int x, int y, double lr, double lg, double lb) {
    const Image *si = s->Img;
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    for (int v = 0; v < rect_dy(si->rect); v++) {
        for (int u = 0; u < rect_dx(si->rect); u++) {
            const uint8_t *q = si->pix + image_off(si, si->rect.min.x + u, si->rect.min.y + v);
            int X = x - s->AX + u, Y = y - s->AY + v;
            if (q[3] >= 128 && X >= 0 && Y >= 0 && X < W && Y < H) {
                put(img->pix + (size_t)Y * (size_t)img->stride + (size_t)X * 4, q[0] * lr, q[1] * lg, q[2] * lb);
            }
        }
    }
}

// company draws who is looking: the walker on its seat at the foot of the frame, the dog beside it, the lantern's glow.
static void company(Game *g, Image *img, int down) {
    const GamePlayer *p = &g->Player;
    int W = rect_dx(img->rect), H = rect_dy(img->rect), x = W / 2, y = H - 6 + down;
    double lr, lg, lb, night;
    game_Sky_Light(g->Sky, &lr, &lg, &lb, &night);
    WorldThing seat;
    int mt;
    const char *model = game_Game_nearestSeat(g, 6, &seat) ? world_Thing_Model(&seat, &mt) : NULL;
    if (model != NULL) {
        lit(img, art_Turned(model, "rest", game_Game_viewTurn(g, mt)), x, y, lr, lg, lb);
    }
    const GameDog *dg = g->dog;
    double dvx = 0, dvy = 0;
    bool dog = dg != NULL && !dg->Swimming && hypot(dg->X - p->X, dg->Y - p->Y) < 40;
    if (dog) {
        double px, py;
        game_Game_toView(g, p->X, p->Y, &px, &py);
        game_Game_toView(g, dg->X, dg->Y, &dvx, &dvy);
        dvx -= px;
        dvy = fmax(-6, fmin(4, (dvy - py) * art_Squash)); // it lies beside the walker, never up in the sky
    }
    bool left;
    const ArtSprite *ds =
        dog ? art_Turned("dog", game_Dog_Frame(dg, g->Tick, p, &left), game_Game_viewTurn(g, dg->turn)) : NULL;
    if (dog && dvy <= 0) {
        lit(img, ds, x + (int)round(dvx), y + (int)round(dvy), lr, lg, lb);
    }
    // on a seat the walker faces as the seat does; on the grass it has its back to us, looking where we look
    int turn = p->Seat >= 0 ? game_Game_viewTurn(g, p->Seat) : art_Turns / 2;
    lit(img, art_Walker(art_WalkerSit, turn), x, y - (int)p->Lift, lr, lg, lb);
    if (dog && dvy > 0) {
        lit(img, ds, x + (int)round(dvx), y + (int)round(dvy), lr, lg, lb);
    }
    for (int yy = -24; night > 0.2 && yy <= 24; yy++) {
        for (int xx = -24; xx <= 24; xx++) {
            int X = x + xx, Y = y - 8 + yy;
            double f = 1 - hypot(xx, yy) / 24;
            if (f > 0 && X >= 0 && Y >= 0 && X < W && Y < H) {
                uint8_t *o = img->pix + (size_t)Y * (size_t)img->stride + (size_t)X * 4;
                put(o, o[0] + 70 * f * f * night, o[1] + 44 * f * f * night, o[2] + 12 * f * f * night);
            }
        }
    }
}

void game_Game_drawLook(Game *g, GameRenderer *r) {
    Image *img = r->Img;
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    double e = g->tilt * g->tilt * (3 - 2 * g->tilt);
    int sky = imin(H, (int)lround(e * H)), want = g->Up ? 1 : 2;
    size_t bytes = (size_t)img->stride * (size_t)H;
    if (sky < H &&
        (r->held == NULL || rect_dx(r->held->rect) != W || rect_dy(r->held->rect) != H || r->heldFor != want)) {
        game_Game_drawLand(g, r); // the land as it is now, then held still while it slides
        if (r->held == NULL || rect_dx(r->held->rect) != W || rect_dy(r->held->rect) != H) {
            image_free(r->held);
            r->held = image_new(img->rect);
        }
        memcpy(r->held->pix, img->pix, bytes);
        r->heldFor = want;
    }
    game_Game_lookTrace(g, r, true);
    struct gameLook *l = g->look;
    // a hollow's sides would fill the frame: push the horizon down until the land ahead tops out under half way up
    int c0 = (int)lround(g->yaw * (double)lookPW / (2 * M_PI)), top = l->ph;
    for (int k = -W / 3; k <= W / 3; k++) {
        top = imin(top, l->ridge[wrapCol(c0 + k)]);
    }
    double lift = fmax(0, fmin((double)(l->hz - (H - lookLow)), 0.45 * H - (double)(H - lookLow - (l->hz - top))));
    if (!l->placed) {
        l->yaw = g->yaw;
        l->lift = lift;
        l->placed = true;
    }
    l->yaw += remainder(g->yaw - l->yaw, 2 * M_PI) * 0.12; // a turn swings the sky round, eased
    l->lift += (lift - l->lift) * 0.12;
    if (fabs(remainder(g->yaw - l->yaw, 2 * M_PI)) < 0.002) {
        l->yaw = g->yaw;
    }
    // one tall picture, the sky over the land, slid past the frame
    enum { seam = 12 }; // the two meet in a dithered band, not a hard line
    drawSky(g, img, l, H - sky, sky);
    for (int y = imax(0, sky - seam); sky < H && y < H; y++) {
        const uint8_t *land = r->held->pix + (size_t)imax(0, y - sky) * (size_t)img->stride;
        uint8_t *o = img->pix + (size_t)y * (size_t)img->stride;
        double a = (double)(y - (sky - seam)) / (double)seam;
        for (int x = 0; x < W; x++) {
            if (y >= sky || art_Bayer(x, y) < a) {
                memcpy(o + (size_t)x * 4, land + (size_t)x * 4, 4);
            }
        }
    }
    company(g, img, (int)((1 - clamp01((g->tilt - 0.75) / 0.25)) * 48));
    double sn = game_Game_snowing(g);
    if (sky < H) {
        // the held land has its weather in it already
    } else if (sn > 0.01) {
        game_Game_snowfall(g, img, sn);
    } else {
        game_Game_rain(g, img);
    }
}
