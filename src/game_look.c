// Looking up: from a seat the view tilts off the land to the sky above the real skyline, at any hour.
#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

enum {
    lookTicks = 60,   // the tilt takes a second each way
    lookWait = 18,    // and waits this long first, while the land ahead is traced a little each frame
    lookStars = 4200, // one sky per world
    lookPW = 1440,    // the land strip's columns in a wide frame: the whole circle, a quarter of a degree each
    lookMaxPW = 4096, // and the most it has, on an upright phone, whose view is narrower and so finer
    lookLow = 40,     // rows of land kept under the horizon
    lookFar = 2400,   // how far out the skyline is traced, in world pixels
    lookEye = 8,      // the eye's height over the ground the walker sits on
    lookNear = 300,   // trees and other standing things are drawn out to here
    lookGrid = 4,     // clouds are worked out every fourth pixel and smoothed between
};
#define lookFx ((double)lookPW / (2 * M_PI)) // a wide frame's pixels per radian: 120 degrees fill a 480 px frame
#define lookHighH 1400.0                     // the thin high cloud that is always there, and shades nothing
#define lookHighAt 0.47                      // how thick that cloud's noise must be to show
#define lookCloudH 420.0                     // how high the clouds that shade the land float over the walker
#define lookMinAlt 0.03                      // the sine of the height under which they are lost in the haze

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
    double gal[3];            // the pole of the band most faint stars keep to
    Image *pano;              // the land as a strip of the whole circle: its day colour, and in alpha how far off it is
    uint8_t state[lookMaxPW]; // per column: 0 not traced, 1 land traced, 2 standing things drawn too
    uint16_t ridge[lookMaxPW]; // the highest land row in each column
    int pw, ph, hz, fw, fh;    // the strip's columns and rows, its horizon row, and the frame it was shaped for
    double fy, f;              // the strip's rows per radian of height, and the camera's pixels per radian
    double swing, aim, sil;    // how far the view has turned to face a low sun and is turning to, and how backlit
    double px, py, z0;         // where it was traced from
    bool valid, placed;
    int fill;         // how far round the rest of the circle has been traced in the background
    double lift, yaw; // rows the horizon is pushed down so a hollow still shows sky, and the eased facing
    uint8_t *mask;    // this frame: 0 open sky, 1 cloud, 2 thin high cloud, 255 land
    float *cloud, *slope, *cir, *colS, *colC;
    float *dens;   // this frame: how thick the land's cloud is over each pixel's spot on the cloud base
    uint16_t *hit; // and the row of the heap seen there: its own for an underside, one below for a side or a top
    double *lim;   // per row, the tangent of each row's own height (its first half is spare)
    int *pcol;
    int mw, mh;
    double cirYaw, cirHz; // the view the cloud grids were last worked out for
    int cirTurn, cirFrom; // which share of their rows is worked out this frame, and the first row they hold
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
    free(l->slope);
    free(l->dens);
    free(l->hit);
    free(l->lim);
    free(l->colS);
    free(l->colC);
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
        g->lookOwn = false;
        g->lookT = 0;
    }
}

void game_Game_look(Game *g, GameInput *in) {
    GamePlayer *p = &g->Player;
    bool press = in->Pointer && in->Down && !g->lookHeld;
    g->lookHeld = in->Pointer && in->Down;
    if (g->Up && !g->heardUp) {
        game_Game_heard(g, sound_Swell, p->X, p->Y); // Up is set in a few places; its first tick is heard here, once
    }
    g->heardUp = g->Up;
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
        g->lookOwn = false;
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
            g->lookOwn = true;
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

static void shape(struct gameLook *l, int W, int H) {
    // an upright phone is taller than the sky is high: zoom in until its top is 70 degrees up, where shapes are still
    // under three times their size at the horizon
    l->f = fmin((double)lookMaxPW / (2 * M_PI), fmax(lookFx, (double)(H - lookLow) / 1.735));
    l->pw = imin(lookMaxPW, ((int)lround(2 * M_PI * l->f) + 1) & ~1);
    l->fy = l->f;
    l->hz = (int)ceil(l->fy * M_PI / 2);
    l->ph = l->hz + lookLow;
    l->fw = W;
    l->fh = H;
    if (l->pano == NULL || rect_dy(l->pano->rect) != l->ph || rect_dx(l->pano->rect) != l->pw) {
        image_free(l->pano);
        l->pano = image_new(rect(0, 0, l->pw, l->ph));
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
    double az = (double)c * 2 * M_PI / (double)l->pw, ux = sin(az), uy = -cos(az);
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
                ts[n++] = (lookThing){d, atan2(dx, -dy) * (double)l->pw / (2 * M_PI),
                                      world_World_Surface(g->World, (double)t->WX, (double)t->WY), s, t->Flip};
            }
        }
    }
    qsort(ts, (size_t)n, sizeof ts[0], farFirst);
    uint8_t *pix = l->pano->pix;
    size_t stride = (size_t)l->pano->stride;
    for (int c = 0; c < l->pw; c++) {
        if (l->state[c] != 1) {
            continue;
        }
        l->state[c] = 2;
        for (int i = 0; i < n; i++) {
            const lookThing *t = &ts[i];
            const Image *si = t->s->Img;
            int sw = rect_dx(si->rect), sh = rect_dy(si->rect);
            double de = fmax(t->d, l->f / 3); // nearer than this a sprite's pixels would show as blocks
            double sx = l->f / de, sy = sx;
            double dc = remainder((double)c - t->col, (double)l->pw);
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

static int wrapCol(const struct gameLook *l, int c) { return ((c % l->pw) + l->pw) % l->pw; }

// sunSwing is how far the view turns from the land's facing to put a low sun a third of the way into the frame.
static double sunSwing(const Game *g, const struct gameLook *l, int W) {
    double sa, sz;
    game_Sky_Sun(g->Sky, &sa, &sz);
    const gameWeather *n = &g->Sky->Now;
    // it aims at where the sun meets the horizon, not where it is now: that is where it will be when it matters most
    double deg = sa * 180 / M_PI, off = remainder(game_Sky_SunEdge(g->Sky) - g->yaw, 2 * M_PI);
    double third = (double)W / 6 / l->f;
    if (g->lookOwn || deg < -7 || deg > 12 || n->Rain > 0.3 || n->Fog > 0.3 || fabs(off) <= third) {
        return 0; // the player chose a facing, there is no sunrise or sunset to face, or it is in the frame already
    }
    return off - copysign(third, off);
}

void game_Game_lookTrace(Game *g, GameRenderer *r, bool all) {
    struct gameLook *l = lookOf(g);
    const GamePlayer *p = &g->Player;
    int W = rect_dx(r->Img->rect), H = rect_dy(r->Img->rect);
    if (!l->valid || l->fw != W || l->fh != H || l->px != p->X || l->py != p->Y) {
        shape(l, W, H);
        memset(l->state, 0, sizeof l->state);
        l->px = p->X;
        l->py = p->Y;
        l->z0 = world_World_Surface(g->World, p->X, p->Y) + (double)lookEye + p->Lift;
        l->valid = true;
        l->placed = false;
        l->fill = 0;
    }
    if (!all) {
        l->placed = false; // not tilted yet: this is a new look, which picks its own facing
        l->cirHz = -1;     // and the clouds have moved on since the last
    }
    // what the frame shows comes first, from its middle out; then a little more of the circle each frame, for turning
    double face = l->placed ? l->yaw : g->yaw + sunSwing(g, l, W);
    int c0 = (int)lround(face * (double)l->pw / (2 * M_PI)) & ~1, half = W / 2 + 4;
    int budget = all ? l->pw : (W + 8) / (2 * lookWait) + 1;
    bool seen = true;
    for (int k = 0; k <= half && budget > 0; k += 2) {
        for (int sgn = -1; sgn <= 1 && budget > 0; sgn += 2) {
            int c = wrapCol(l, c0 + sgn * k);
            if (l->state[c] == 0) {
                traceColumn(g, l, c);
                budget--;
                seen = seen && budget > 0;
            }
        }
    }
    for (int n = 0; seen && n < 6 && l->fill < l->pw; l->fill += 2) {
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

// The sky is laid out as a Mercator map is: a column is one bearing, a row one height, and no shape is pulled out
// of true, only drawn larger toward the top. rowOf gives a row's height above the horizon as sine, cosine and tangent.
static void rowOf(const struct gameLook *l, double horizon, int ys, double *salt, double *calt, double *talt) {
    double u = (horizon - (double)ys) / l->f;
    salt[0] = tanh(u);
    calt[0] = 1 / cosh(u);
    talt[0] = sinh(u);
}

// toFrame is where a direction (east, north, up) lands: its column and its row in the whole sky picture
static bool toFrame(const struct gameLook *l, double horizon, int W, const double d[3], double *x, double *y) {
    if (d[2] > 0.999) {
        return false; // straight up is off the top of any map
    }
    x[0] = (double)W / 2 + remainder(atan2(d[0], -d[1]) - l->yaw, 2 * M_PI) * l->f;
    y[0] = horizon - l->f * atanh(d[2]);
    return true;
}

// sunlight after its path through the air (Kasten and Young's air mass): white high up, gold, orange, red at the rim
static void sunColour(double deg, double dawn, double c[3]) {
    static const double dusk[3] = {0.042, 0.10, 0.21}, clean[3] = {0.036, 0.092, 0.17}; // morning air is clearer
    double e = fmax(deg, -0.8), m = 1.0 / (sin(e * M_PI / 180) + 0.50572 * pow(e + 6.07995, -1.6364)), pk = 0;
    for (int i = 0; i < 3; i++) {
        c[i] = exp(-(dusk[i] + (clean[i] - dusk[i]) * dawn) * m);
        pk = fmax(pk, c[i]);
    }
    double I = pow(pk, 0.3) * 255 / pk;
    for (int i = 0; i < 3; i++) {
        c[i] *= I;
    }
}

static double grid4(const float *a, const float *b, int gx, double fx, double fy) {
    return ((double)a[gx] * (1 - fx) + (double)a[gx + 1] * fx) * (1 - fy) +
           ((double)b[gx] * (1 - fx) + (double)b[gx + 1] * fx) * fy;
}

// steps turns a light into three dithered levels, the land's own pixel language
static double steps(double v, double bayer) {
    v = fmin(1.4, v) * 3;
    double lv = floor(v);
    return (lv + (v - lv > 0.35 + 0.3 * bayer ? 1 : 0)) / 3;
}

enum { lookAlts = 512, lookHeaps = 256, lookNone = 0xffff };

// a heap's height over the cloud base by how thick the land's cloud is there, from a table. It climbs from the edge
// about as fast as the cloud widens, then rounds off: a mound with a flat base, never a spire
static double heap(const double *heaps, double d) {
    return d > 0 ? heaps[imin(lookHeaps, (int)(d * (double)lookHeaps / 0.4))] : 0;
}

// aurora's curtains are worked out once a column, so each pixel is only a table lookup and a multiply.
static void aurora(Game *g, Image *img, const struct gameLook *l, double horizon, int shift, int rows, double k) {
    int W = rect_dx(img->rect);
    double t = (double)g->Tick / 60, *base = xmalloc(sizeof(double) * (size_t)W * 3), *lit = base + W, *top = lit + W;
    for (int x = 0; x < W; x++) {
        double az = l->yaw + ((double)x - (double)W / 2) / l->f;
        base[x] = 11 + 5 * sin(az * 2.3 + t * 0.4) + 3 * art_Noise(77, az * 3, t * 0.25);
        double ray = 0.45 + 0.55 * art_Noise(91, az * 26 + t * 0.4, t * 0.2); // the curtains' folds, rippling
        lit[x] = ray * ray * (0.5 + 0.5 * art_Noise(93, az * 1.2, t * 0.05)) * 0.62 * k * 6;
        top[x] = fmin(69, 13 * log(fmax(1, lit[x] / 0.1))); // above this only a stray dither pixel would show
    }
    enum { span = 280 }; // a quarter degree a step, up to 70 degrees over a curtain's foot
    const double per = 4;
    double fall[span];
    int tint[span][3];
    for (int i = 0; i < span; i++) {
        double ab = (double)i / per, hi = clamp01(ab / 22);
        fall[i] = exp(-ab / 13);
        tint[i][0] = (int)(70 + 150 * hi) / 6;
        tint[i][1] = (int)(255 - 170 * hi) / 6;
        tint[i][2] = (int)(140 + 60 * hi) / 6;
    }
    for (int y = 0; y < rows; y++) {
        double salt, calt, talt, b[4];
        rowOf(l, horizon, y + shift, &salt, &calt, &talt);
        double alt = asin(salt) * 180 / M_PI;
        for (int i = 0; i < 4; i++) {
            b[i] = art_Bayer(i, y + shift);
        }
        uint8_t *o = img->pix + (size_t)y * (size_t)img->stride;
        const uint8_t *m = l->mask + (size_t)y * (size_t)W;
        for (int x = 0; x < W; x++) {
            double ab = alt - base[x];
            if (ab < -1.5 || ab > top[x] || m[x] == 255) {
                continue;
            }
            int i = ab < 0 ? 0 : (int)(ab * per);
            double v = (ab < 0 ? (ab + 1.5) / 1.5 : fall[i]) * lit[x] * (m[x] == 1 ? 0.35 : 1); // dimmed by cloud
            int lv = (int)(v + b[x & 3]); // in sixths, dithered: the land's own pixel steps
            for (int c = 0; lv > 0 && c < 3; c++) {
                o[x * 4 + c] = (uint8_t)imin(255, o[x * 4 + c] + tint[i][c] * lv);
            }
        }
    }
    free(base);
}

// shootingStar: a short bright streak with a fading tail, across the stars in under a second.
static void shootingStar(Game *g, Image *img, const struct gameLook *l, int rows) {
    int W = rect_dx(img->rect);
    uint64_t h = art_Hash(g->World->Seed + 137, (int)floor(g->Sky->Day + 0.5), g->Moments.upT / 600);
    double u = (double)g->Moments.streak / 48, fade = u < 0.8 ? 1 : (1 - u) / 0.2;
    double vx = (h & 1 ? 170 : -170) * (0.8 + 0.4 * (double)(h >> 8 & 255) / 255), vy = 50 + (double)(h >> 16 & 31);
    double x0 = W * (0.25 + 0.5 * (double)(h >> 24 & 255) / 255),
           y0 = rows * (0.08 + 0.2 * (double)(h >> 32 & 255) / 255);
    double hx = x0 + vx * u, hy = y0 + vy * u, len = hypot(vx, vy);
    static const double head[3] = {255, 255, 255}, tail[3] = {255, 250, 230};
    for (int k = 1; k < 26; k++) {
        double f = (double)k / 26;
        glint(img, l->mask, W, rows, (int)lround(hx - vx / len * 26 * f), (int)lround(hy - vy / len * 26 * f), tail,
              fade * (1 - f) * (1 - f));
    }
    glint(img, l->mask, W, rows, (int)lround(hx), (int)lround(hy), head, fade);
}

// skyJob is one frame's sky worked out up front, so its rows and columns can be painted on every core at once.
typedef struct {
    Game *g;
    Image *img;
    struct gameLook *l;
    int W, gw, gh, g0, had, shift, rows;
    bool clouds, shade;
    double horizon, th, sx, sy, bite, fog, grey, fogl, greyl, lr, lg, lb, low, day, dawn, tw, below, starA, litLo,
        litHi, under, tmax, sunRise;
    const double *L, *sunH, *pole, *zc, *hc, *far, *sunLo, *sunHi, *amb, *rtan;
    const double *glow1, *glow2, *silver, *veil, *haze, *aT, *aHot, *aYel, *aSh, *aPk, *heaps;
} skyJob;

// the low cloud's grid rows: how thick the land's cloud is, and how it thickens toward the sun
static void skyLowRows(void *ctx, int r0, int r1) {
    const skyJob *j = ctx;
    Game *g = j->g;
    struct gameLook *l = j->l;
    int gw = j->gw, had = j->had;
    double horizon = j->horizon, th = j->th, sx = j->sx, sy = j->sy, bite = j->bite;
    bool shade = j->shade;
    for (int gy = j->g0 + r0; gy < j->g0 + r1; gy++) {
        if (gy >= had && gy % 3 != l->cirTurn % 3) {
            continue;
        }
        double salt, calt, talt;
        rowOf(l, horizon, gy * lookGrid, &salt, &calt, &talt);
        for (int gx = 0; gx < gw; gx++) {
            float n = 0, dn = 0;
            double d[3] = {calt * (double)l->colS[gx * lookGrid], -calt * (double)l->colC[gx * lookGrid], salt};
            if (d[2] > lookMinAlt) {
                double dist = lookCloudH / d[2], x = l->px + d[0] * dist - g->Sky->WindX,
                       y = l->py + d[1] * dist - g->Sky->WindY;
                double v = art_FBM(g->World->Seed + 40, x / 240, y / 180, 3);
                if (shade && v > th - 0.06) { // thicker toward the sun means this side is in its shade
                    dn = (float)(art_FBM(g->World->Seed + 40, (x + sx) / 240, (y + sy) / 180, 3) - v);
                }
                if (v > th - 0.09) { // finer billows bite the edge; the cover stays the land's on average
                    v += bite * (art_FBM(g->World->Seed + 45, x / 52, y / 46, 2) - 0.5);
                }
                n = (float)v;
            }
            l->cloud[(size_t)gy * (size_t)gw + (size_t)gx] = n;
            l->slope[(size_t)gy * (size_t)gw + (size_t)gx] = dn;
        }
    }
}

// the high cloud's grid rows: streaks here, ripples there
static void skyHighRows(void *ctx, int r0, int r1) {
    const skyJob *j = ctx;
    Game *g = j->g;
    struct gameLook *l = j->l;
    int gw = j->gw, had = j->had;
    double horizon = j->horizon;
    for (int gy = j->g0 + r0; gy < j->g0 + r1; gy++) {
        if (gy >= had && gy % 12 != l->cirTurn) {
            continue; // the high cloud drifts slower still: a twelfth of its rows a frame keeps up
        }
        double salt, calt, talt;
        rowOf(l, horizon, gy * lookGrid, &salt, &calt, &talt);
        for (int gx = 0; gx < gw; gx++) {
            float n = 0;
            double d[3] = {calt * (double)l->colS[gx * lookGrid], -calt * (double)l->colC[gx * lookGrid], salt};
            if (d[2] > 0.02) {
                double dist = lookHighH / d[2]; // a flat sheet: no rule of its own to pull it into streaks overhead
                double wx = l->px + d[0] * dist - g->Sky->WindX * 0.3, wy = l->py + d[1] * dist - g->Sky->WindY * 0.3;
                double kind = clamp01((art_FBM(g->World->Seed + 42, wx / 5200, wy / 5200, 2) - 0.44) /
                                      0.12); // streaks here, ripples there
                double streak = 0, pf = 0;
                if (kind > 0) {
                    double bend = (art_FBM(g->World->Seed + 43, wx / 4200, wy / 4200, 2) - 0.5) *
                                  5200; // so streaks curve and never all point one way
                    streak = art_FBM(g->World->Seed + 41, (wx + bend * 0.4) / 2400, (wy + bend) / 800, 3) - 0.07;
                }
                if (kind < 1) {
                    pf = art_FBM(g->World->Seed + 44, wx / 300, wy / 250, 3) - 0.05;
                }
                n = (float)(streak * kind + pf * (1 - kind));
            }
            l->cir[(size_t)gy * (size_t)gw + (size_t)gx] = n;
        }
    }
}

// each pixel's cloud thickness on the cloud base, and each row's height
static void skyDensRows(void *ctx, int y0, int y1) {
    const skyJob *j = ctx;
    struct gameLook *l = j->l;
    int W = j->W, gw = j->gw;
    double *rtan = l->lim + rect_dy(j->img->rect);
    for (int y = y0; y < y1; y++) {
        int ys = y + j->shift, gy = ys / lookGrid;
        double salt, calt, fy = (double)(ys % lookGrid) / (double)lookGrid;
        rowOf(l, j->horizon, ys, &salt, &calt, &rtan[y]);
        const float *c0 = l->cloud + (size_t)gy * (size_t)gw, *c1 = c0 + gw;
        float *dn = l->dens + (size_t)y * (size_t)W;
        for (int x = 0; j->clouds && x < W; x++) {
            double fx = (double)(x % lookGrid) / (double)lookGrid;
            dn[x] = salt > lookMinAlt ? (float)(grid4(c0, c1, x / lookGrid, fx, fy) - j->th) : -1;
        }
    }
}

// a band keeps its own stack and limits: they are scratch for one column's sweep, so bands can't share them
static void skyHeapCols(void *ctx, int x0, int x1) {
    const skyJob *j = ctx;
    struct gameLook *l = j->l;
    int W = j->W, rows = j->rows;
    const double *rtan = j->rtan, *heaps = j->heaps;
    double *lim = xmalloc(sizeof(double) * (size_t)imax(1, rows));
    int *stk = xmalloc(sizeof(int) * (size_t)imax(1, rows));
    for (int x = x0; x < x1; x++) {
        int n = 0;
        for (int y = rows - 1; y >= 0; y--) {
            double d = (double)l->dens[(size_t)y * (size_t)W + (size_t)x], t = rtan[y];
            uint16_t *h = &l->hit[(size_t)y * (size_t)W + (size_t)x];
            if (d <= 0) {
                while (n > 0 && lim[stk[n - 1]] < t) {
                    n--; // too low to reach this row, and so every row above it
                }
                h[0] = n > 0 ? (uint16_t)stk[n - 1] : lookNone;
                continue;
            }
            h[0] = (uint16_t)y;                             // its own flat underside
            lim[y] = t * (1 + heap(heaps, d) / lookCloudH); // the tangent of the height its top is seen at
            while (n > 0 && lim[stk[n - 1]] <= lim[y]) {
                n--; // farther and no taller: never seen past this one
            }
            stk[n++] = y;
        }
    }
    free(lim);
    free(stk);
}

static void skyPixelRows(void *ctx, int y0, int y1);
static void skyFinish(Game *g, Image *img, struct gameLook *l, int shift, int rows, double horizon, double deg,
                      double grey, double fog, double starA, double low, double ch, double sh, const double *L);

// only rows shift..shift+rows-1 of the sky view are painted, at the frame's top: the tilt shows the rest as land
static void drawSky(Game *g, Image *img, struct gameLook *l, int shift, int rows, double up) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    int gw = W / lookGrid + 2, gh = H / lookGrid + 2;
    if (l->mw != W || l->mh != H) {
        l->mw = W;
        l->mh = H;
        size_t cells = sizeof(float) * (size_t)gw * (size_t)(gh + 1);
        l->mask = xrealloc(l->mask, (size_t)W * (size_t)H);
        l->cloud = xrealloc(l->cloud, cells);
        l->slope = xrealloc(l->slope, cells);
        l->dens = xrealloc(l->dens, sizeof(float) * (size_t)W * (size_t)H);
        l->hit = xrealloc(l->hit, sizeof(uint16_t) * (size_t)W * (size_t)H);
        l->lim = xrealloc(l->lim, sizeof(double) * (size_t)H * 2);
        l->cir = xrealloc(l->cir, cells);
        l->cirHz = -1; // a new frame size: work the clouds out afresh
        l->colS = xrealloc(l->colS, sizeof(float) * (size_t)(W + 2 * lookGrid));
        l->colC = xrealloc(l->colC, sizeof(float) * (size_t)(W + 2 * lookGrid));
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
    // dawn is not dusk run backwards: cleaner air, so cooler and rosier. Only near the horizon, and never a jump
    double dawn = game_Sky_TimeOfDay(g->Sky) < 0.5 ? clamp01((20 - deg) / 10) * clamp01((deg + 14) / 6) : 0;
    hc[0] *= 1 - 0.08 * dawn;
    hc[1] *= 1 - 0.03 * dawn;
    hc[2] = fmin(255, hc[2] * (1 + 0.12 * dawn));
    double grey = fmin(0.85, (now->Rain + game_Game_snowing(g) * 0.5) * 1.4), fog = fmin(0.85, now->Fog);
    double starA = clamp01((-deg - 3) / 9) * (1 - grey) * (1 - fog);
    double cover = now->Cloud, th = 1 - cover * 0.55; // the land's own cloud threshold
    double horizon = (double)(H - lookLow) + l->lift;
    double st = starTurn(g), ch = cos(st), sh = sin(st), pole[3];
    toLocal(l->gal, ch, sh, pole);
    pole[1] = -pole[1];
    double L[3] = {cos(sa) * sin(sz), -cos(sa) * cos(sz), sin(sa)}, sunH[2] = {sin(sz), -cos(sz)};
    double glow1[257], glow2[257], silver[257], veil[257];
    for (int i = 0; i <= 256; i++) {
        double q = (double)i / 256, cs = 1 - 2 * q * q; // q is the sine of half the angle from the sun
        glow1[i] = exp((cs - 1) / 0.04) * (0.35 + 0.65 * low);
        glow2[i] = exp((cs - 1) / 0.3) * low * 0.5;
        silver[i] = exp((cs - 1) / 0.035) * 2.2; // thin cloud between us and the sun shines: a silver lining
        veil[i] = exp((cs - 1) / 0.05);
    }
    double haze[256];
    for (int i = 0; i < 256; i++) {
        double d = 3 * pow((double)lookFar / 3.0, (double)(i - 1) / 254);
        haze[i] = pow(clamp01((d - 60) / 1800), 0.7) * 0.75;
    }
    double tw = clamp01(1 - fabs(deg + 1) / 11); // how much of a sunrise or sunset it is
    double hs = clamp01(-deg / 7) * 7 * M_PI / 180 + 0.03, below = clamp01(-deg / 4);
    // what the sky does by height alone, looked up by the sine of the height: both cameras share it
    double aT[lookAlts + 1], aHot[lookAlts + 1], aYel[lookAlts + 1], aSh[lookAlts + 1], aPk[lookAlts + 1];
    for (int i = 0; i <= lookAlts; i++) {
        double alt = asin((double)i / (double)lookAlts);
        aT[i] = pow(clamp01(alt / 0.9), 0.6);
        aHot[i] = exp(-alt / 0.09);
        aYel[i] = exp(-(alt - 0.17) * (alt - 0.17) / 0.017) * 0.6;
        aSh[i] = clamp01((hs - alt) / 0.05) * 0.6;
        aPk[i] = exp(-(alt - hs - 0.07) * (alt - hs - 0.07) / 0.008) * 0.7;
    }
    for (int x = 0; x < W + 2 * lookGrid; x++) {
        double az = l->yaw + ((double)x - (double)W / 2) / l->f;
        l->colS[x] = (float)sin(az);
        l->colC[x] = (float)cos(az);
        if (x < W) {
            l->pcol[x] = wrapCol(l, (int)floor(az * (double)l->pw / (2 * M_PI) + 0.5));
        }
    }
    // the low cloud's light: sunlight reddened by the air it crossed, let go of when the sun is under the cloud's rim
    double sunLo[3], sunHi[3];
    sunColour(deg + 1, dawn, sunLo);
    sunColour(deg + 4, dawn, sunHi);                                             // high cloud still sees a higher sun
    double litLo = clamp01((deg + 1.6) / 1.4), litHi = clamp01((deg + 6) / 2.5); // and keeps it for longer
    double under = clamp01(-L[2] / 0.03); // the sun is below the cloud base: it lights the undersides
    double amb[3] = {zc[0] * 0.55 + hc[0] * 0.45, zc[1] * 0.55 + hc[1] * 0.45, zc[2] * 0.55 + hc[2] * 0.45};
    bool clouds = cover > 0.05, shade = litLo > 0 && under < 1;
    double sl = fmax(0.2, hypot(L[0], L[1])), sx = L[0] * 70 / sl, sy = L[1] * 70 / sl; // a step toward the sun
    // fair weather piles small tall heaps; a grey day spreads wide flat decks
    double tmax = cover < 0.45  ? 100 + 70 * clamp01((cover - 0.25) / 0.2)
                  : cover < 0.7 ? 170 - 80 * (cover - 0.45)
                                : fmax(70, 150 - 400 * (cover - 0.7));
    double heaps[lookHeaps + 1];
    for (int i = 0; i <= lookHeaps; i++) {
        heaps[i] = tmax * (1 - exp(-1200 * (0.4 * i / (double)lookHeaps) / tmax));
    }
    double bite = cover < 0.7 ? 0.09 : fmax(0.05, 0.09 - 0.2 * (cover - 0.7));
    // both cloud grids are kept from frame to frame. A still view works out the rows the tilt has just shown and a
    // share of the rest, since clouds drift slowly; a view that has turned works them all out
    bool stale = l->cirYaw != l->yaw || l->cirHz != horizon;
    int g0 = shift / lookGrid, had = stale ? gh + 1 : l->cirFrom;
    l->cirYaw = l->yaw;
    l->cirHz = horizon;
    l->cirTurn = (l->cirTurn + 1) % 12;
    l->cirFrom = imin(had, g0);
    skyJob j = {.g = g,
                .img = img,
                .l = l,
                .W = W,
                .gw = gw,
                .gh = gh,
                .g0 = g0,
                .had = had,
                .shift = shift,
                .rows = rows,
                .clouds = clouds,
                .shade = shade,
                .horizon = horizon,
                .th = th,
                .sx = sx,
                .sy = sy,
                .bite = bite};
    if (clouds && gh >= g0) {
        game_inRows(gh + 1 - g0, skyLowRows, &j);
    }
    if (gh >= g0) {
        game_inRows(gh + 1 - g0, skyHighRows, &j);
    }
    double fogl = 60 + 150 * day, greyl = 50 + 105 * day;
    double dark = 1 - 0.08 * cover * (1 - night) - 0.32 * now->Rain * (1 - 0.7 * night); // as the land's own grade
    double far[3] = {hc[0] + (greyl - hc[0]) * grey, hc[1] + (greyl + 2 - hc[1]) * grey,
                     hc[2] + (greyl + 10 - hc[2]) * grey};
    lr *= dark;
    lg *= dark;
    lb *= dark;
    // toward a low sun the land is seen against the light and goes dark; it comes in with the tilt, so no seam shows
    l->sil = 1.4 * clamp01((7 - deg) / 6) * clamp01((deg + 9) / 4) * (1 - grey) * (1 - fog) * up;
    // the heaps: how thick the cloud is over every pixel's spot on the cloud base, then one sweep up each column.
    // A column is one bearing, so what a ray meets as it climbs through the cloud layer lies in the rows under it:
    // the nearest heap below whose top stands this high is the one seen. Nearer and taller hides farther and lower.
    double *rtan = l->lim + H;
    j.rtan = rtan;
    j.heaps = heaps;
    if (rows > 0) {
        game_inRows(rows, skyDensRows, &j);
    }
    if (clouds && rows > 0) {
        game_inRows(W, skyHeapCols, &j);
    }
    double sunRise = 70 * L[2] / sl; // how far a ray to the sun climbs over the step the slope was taken across
    j.fog = fog;
    j.grey = grey;
    j.fogl = fogl;
    j.greyl = greyl;
    j.lr = lr;
    j.lg = lg;
    j.lb = lb;
    j.low = low;
    j.day = day;
    j.dawn = dawn;
    j.tw = tw;
    j.below = below;
    j.starA = starA;
    j.litLo = litLo;
    j.litHi = litHi;
    j.under = under;
    j.tmax = tmax;
    j.sunRise = sunRise;
    j.L = L;
    j.sunH = sunH;
    j.pole = pole;
    j.zc = zc;
    j.hc = hc;
    j.far = far;
    j.sunLo = sunLo;
    j.sunHi = sunHi;
    j.amb = amb;
    j.glow1 = glow1;
    j.glow2 = glow2;
    j.silver = silver;
    j.veil = veil;
    j.haze = haze;
    j.aT = aT;
    j.aHot = aHot;
    j.aYel = aYel;
    j.aSh = aSh;
    j.aPk = aPk;
    if (rows > 0) {
        game_inRows(rows, skyPixelRows, &j);
    }
    skyFinish(g, img, l, shift, rows, horizon, deg, grey, fog, starA, low, ch, sh, L);
}

// the sky's colour, cloud and land over every pixel of rows y0..y1
static void skyPixelRows(void *ctx, int y0, int y1) {
    const skyJob *j = ctx;
    struct gameLook *l = j->l;
    Image *img = j->img;
    int W = j->W, gw = j->gw, shift = j->shift;
    bool clouds = j->clouds;
    double horizon = j->horizon, fog = j->fog, grey = j->grey, fogl = j->fogl, greyl = j->greyl, lr = j->lr, lg = j->lg,
           lb = j->lb, low = j->low, day = j->day, dawn = j->dawn, tw = j->tw, below = j->below, starA = j->starA,
           litLo = j->litLo, litHi = j->litHi, under = j->under, tmax = j->tmax, sunRise = j->sunRise;
    const double *L = j->L, *sunH = j->sunH, *pole = j->pole, *zc = j->zc, *hc = j->hc, *far = j->far;
    const double *sunLo = j->sunLo, *sunHi = j->sunHi, *amb = j->amb, *rtan = j->rtan;
    const double *glow1 = j->glow1, *glow2 = j->glow2, *silver = j->silver, *veil = j->veil, *haze = j->haze;
    const double *aT = j->aT, *aHot = j->aHot, *aYel = j->aYel, *aSh = j->aSh, *aPk = j->aPk, *heaps = j->heaps;
    for (int y = y0; y < y1; y++) {
        int ys = y + shift, gy = ys / lookGrid;
        double salt, calt, talt;
        rowOf(l, horizon, ys, &salt, &calt, &talt);
        int pr = imax(0, imin(l->ph - 1, (int)floor((double)l->hz - asin(salt) * l->fy)));
        int ai = (int)(clamp01(salt) * (double)lookAlts);
        double fy = (double)(ys % lookGrid) / (double)lookGrid, t = aT[ai];
        const float *h0 = l->cir + (size_t)gy * (size_t)gw, *h1 = h0 + gw;
        const uint8_t *prow = l->pano->pix + (size_t)pr * (size_t)l->pano->stride;
        uint8_t *o = img->pix + (size_t)y * (size_t)img->stride, *m = l->mask + (size_t)y * (size_t)W;
        for (int x = 0; x < W; x++, o += 4) {
            double d[3] = {calt * (double)l->colS[x], -calt * (double)l->colC[x], salt};
            double cd = (double)l->colS[x] * sunH[0] - (double)l->colC[x] * sunH[1]; // toward the sun's bearing or away
            const uint8_t *p = prow + (size_t)l->pcol[x] * 4;
            if (p != NULL && p[3] != 0) {
                // land: its own colours under the hour's light, paling into the horizon with distance
                double hz = haze[p[3]], f = fog * (0.3 + 0.7 * hz / 0.75);
                double R = p[0] * lr, G = p[1] * lg, B = p[2] * lb;
                if (l->sil > 0) {
                    double k = fmin(1.4, l->sil * fmax(0, cd + 0.3) / 1.3), w = l->sil * litLo * fmax(0, -cd) * 0.16;
                    R *= 1 - 0.62 * k;
                    G *= 1 - 0.66 * k;
                    B *= 1 - 0.52 * k;
                    R += (sunLo[0] - R) * w; // and land facing the sun, away from us, warms
                    G += (sunLo[1] - G) * w;
                    B += (sunLo[2] - B) * w;
                }
                R += (far[0] - R) * hz;
                G += (far[1] - G) * hz;
                B += (far[2] - B) * hz;
                put(o, R + (fogl - R) * f, G + (fogl - G) * f, B + (fogl + 6 - B) * f);
                m[x] = 255;
                continue;
            }
            double bayer = art_Bayer(x, ys), fx = (double)(x % lookGrid) / (double)lookGrid;
            double cs = d[0] * L[0] + d[1] * L[1] + d[2] * L[2];
            int qi = (int)(sqrt(clamp01((1 - cs) / 2)) * 256), gx = x / lookGrid;
            int src = clouds ? l->hit[(size_t)y * (size_t)W + (size_t)x] : lookNone;
            double dn = src != lookNone ? (double)l->dens[(size_t)src * (size_t)W + (size_t)x] : 0;
            bool heaped = src != lookNone && bayer < clamp01(dn / 0.025 + 0.35); // a hard dithered edge
            double fa = heaped ? clamp01((lookCloudH / rtan[src] - 1800) / 9000) * 0.85 : 1;
            double R = 0, G = 0, B = 0;
            m[x] = 0;
            if (fa > 0) { // the sky itself, unless a near heap hides all of it
                R = hc[0] + (zc[0] - hc[0]) * t;
                G = hc[1] + (zc[1] - hc[1]) * t;
                B = hc[2] + (zc[2] - hc[2]) * t;
            }
            if (fa > 0 && tw > 0) {
                double ws = cd > 0 ? cd * sqrt(cd) * tw : 0, wa = cd < 0 ? -cd * tw : 0;
                double a = aYel[ai] * ws;
                R += (255 - R) * a;
                G += (208 - G) * a;
                B += (120 - B) * a;
                a = aHot[ai] * ws;
                R += (244 - R) * a;
                G += (98 - 24 * below - G) * a;
                B += (50 + 30 * below - B) * a;
                a = aPk[ai] * wa;
                R += (232 - 6 * dawn - R) * a;
                G += (150 + 2 * dawn - G) * a;
                B += (176 + 20 * dawn - B) * a;
                a = aSh[ai] * wa;
                R += (98 - R) * a;
                G += (104 - G) * a;
                B += (152 - B) * a;
            }
            if (fa > 0) {
                double gl = glow1[qi] + glow2[qi] * (1 - t), ga = fmin(gl, 0.85) * clamp01(day + 0.3);
                R += (255 - R) * ga;
                G += (200 - 50 * low - G) * ga;
                B += (140 - 60 * low - B) * ga;
            }
            if (fa > 0 && starA > 0) {
                double gb = d[0] * pole[0] + d[1] * pole[1] + d[2] * pole[2];
                if (fabs(gb) < 0.3) { // the Milky Way's own faint light
                    double mw = exp(-(gb * gb) / 0.012) * fmin(1, asin(clamp01(d[2])) / 0.25 + 0.2) * starA;
                    R += mw * 22;
                    G += mw * 18;
                    B += mw * 26;
                }
            }
            if (!heaped && d[2] > 0.02) {
                double n = grid4(h0, h1, gx, fx, fy);
                double a = clamp01((n - lookHighAt + 0.03) / 0.09) * clamp01((d[2] - 0.02) / 0.06);
                if (a > 0.3 && bayer < a * 1.1) { // hard dithered edges, as the land's clouds have
                    double thick = floor(clamp01((n - lookHighAt - 0.04) / 0.14) * 2.99) / 2; // in steps
                    double li = litHi * (0.75 + 0.6 * veil[qi] * (1 - thick)) * (1 - 0.35 * thick);
                    // high cloud lets the sky through; at night it is barely there
                    double op = 0.55 + 0.3 * tw - 0.35 * (1 - day) * (1 - tw);
                    R += (amb[0] * 0.55 + sunHi[0] * li - R) * op;
                    G += (amb[1] * 0.55 + sunHi[1] * li - G) * op;
                    B += (amb[2] * 0.55 + sunHi[2] * li - B) * op;
                    m[x] = starA > 0.5 ? 0 : 2; // by night the stars show through it
                }
            }
            if (heaped) {
                int sy2 = src + shift, sg = sy2 / lookGrid;
                const float *s0 = l->slope + (size_t)sg * (size_t)gw;
                double up2 = grid4(s0, s0 + gw, gx, fx, (double)(sy2 % lookGrid) / (double)lookGrid);
                double z = lookCloudH * (talt / rtan[src] - 1), hf = clamp01(z / tmax), thin = 1 - clamp01(dn / 0.08);
                // in shade if the cloud toward the sun stands higher than the sun's ray has climbed by there
                double occ = clamp01((heap(heaps, dn + up2) - z - sunRise) / 60);
                // by day tops and sun sides catch it; after sundown the undersides, brightest toward where it went
                double q =
                    steps(litLo * ((1 - 0.6 * occ) * (0.6 + 0.4 * hf) * (1 - under) +
                                   under * (0.55 + 0.45 * fmax(0, cd) + 0.3 * thin - 0.25 * hf) + silver[qi] * thin),
                          bayer);
                double ab = 0.62 + 0.35 * hf, near = 1 - fa; // bellies see less sky; far ones sink into the haze
                R = R * fa + (amb[0] * ab + sunLo[0] * q * 0.85) * near;
                G = G * fa + (amb[1] * ab + sunLo[1] * q * 0.85) * near;
                B = B * fa + (amb[2] * ab + sunLo[2] * q * 0.85) * near;
                m[x] = 1;
            }
            R += (greyl - R) * grey; // rain greys the whole sky over
            G += (greyl + 2 - G) * grey;
            B += (greyl + 10 - B) * grey;
            put(o, R + (fogl - R) * fog, G + (fogl - G) * fog, B + (fogl + 6 - B) * fog);
        }
    }
}

// what lies over the painted sky: the aurora, the stars, a shooting star, the sun
static void skyFinish(Game *g, Image *img, struct gameLook *l, int shift, int rows, double horizon, double deg,
                      double grey, double fog, double starA, double low, double ch, double sh, const double *L) {
    int W = rect_dx(img->rect);
    if (g->Moments.aurora > 0) {
        aurora(g, img, l, horizon, shift, rows, g->Moments.aurora * clamp01((-deg - 8) / 6) * (1 - grey) * (1 - fog));
    }
    // stars come out as the sun sinks, the brightest first
    for (int i = 0; starA > 0 && i < lookStars; i++) {
        const lookStar *s = &l->stars[i];
        double e[3] = {(double)s->x, (double)s->y, (double)s->z}, v[3], fx, fy;
        toLocal(e, ch, sh, v);
        v[1] = -v[1];
        if (v[2] < 0 || !toFrame(l, horizon, W, v, &fx, &fy)) {
            continue;
        }
        int x = (int)lround(fx), y = (int)lround(fy) - shift;
        double b = (double)s->b * fmin(1, 0.35 + asin(v[2]) * 1.6);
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
    if (g->Moments.streak > 0) {
        shootingStar(g, img, l, rows);
    }
    // the sun: a hard pixel disc, redder low down, hidden by land, cloud, rain and fog
    double cx, cy, sun = (1 - grey) * (1 - fog);
    if (deg > -9 && sun > 0.3 && toFrame(l, horizon, W, L, &cx, &cy)) {
        double rad = 5.2 + 2.3 * low;
        cy -= (double)shift;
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
                double dd = hypot((double)x + 0.5 - cx, (double)y + 0.5 - cy);
                double a = dd <= rad ? 1 : dd <= rad + 1.5 ? 0.45 : 0;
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
    double lr, lg, lb, night, sa, sz;
    game_Sky_Light(g->Sky, &lr, &lg, &lb, &night);
    game_Sky_Sun(g->Sky, &sa, &sz);
    double k = fmin(1.4, g->look->sil * fmax(0, cos(sz - g->look->yaw) + 0.3) / 1.3); // backlit, as the land is
    lr *= 1 - 0.62 * k;
    lg *= 1 - 0.66 * k;
    lb *= 1 - 0.52 * k;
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

double game_Game_lookYaw(const Game *g) { return g->look != NULL && g->look->placed ? g->look->yaw : g->yaw; }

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
    // the facing is chosen as the look begins, and again only when a sunrise or sunset starts or ends under it: then
    // the view pans over a few seconds. It does not follow the sun, which would rework every cloud every frame
    double aim = sunSwing(g, l, W);
    if (!l->placed || g->lookOwn) {
        l->swing = l->aim = aim;
    } else if ((aim != 0) != (l->aim != 0)) {
        l->aim = aim;
    }
    l->swing = g->Calm || fabs(l->aim - l->swing) < 0.002 ? l->aim : l->swing + (l->aim - l->swing) * 0.02;
    int c0 = (int)lround((g->yaw + l->swing) * (double)l->pw / (2 * M_PI)), top = l->ph;
    for (int k = -W / 3; k <= W / 3; k++) {
        int c = wrapCol(l, c0 + k);
        top = l->state[c] != 0 ? imin(top, l->ridge[c]) : top;
    }
    double lift = fmax(0, fmin((double)(l->hz - (H - lookLow)), 0.45 * H - (double)(H - lookLow - (l->hz - top))));
    if (!l->placed) {
        l->yaw = g->yaw;
        l->lift = lift;
        l->placed = true;
    }
    double face = g->yaw + l->swing * e; // it swings to the sun as it tilts up, and back as it comes down to the land
    l->yaw += remainder(face - l->yaw, 2 * M_PI) * 0.12; // a turn swings the sky round, eased
    l->lift += (lift - l->lift) * 0.12;
    if (!g->lookOwn || fabs(remainder(face - l->yaw, 2 * M_PI)) < 0.002) {
        l->yaw = face; // the swing to the sun is eased by the tilt already, and must end square on the land
    }
    game_Game_lookTrace(g, r, true);
    // one tall picture, the sky over the land, slid past the frame
    enum { seam = 12 }; // the two meet in a dithered band, not a hard line
    drawSky(g, img, l, H - sky, sky, e);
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
