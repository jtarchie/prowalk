// Rare moments are picked by world and day, never the shared dice, so smoke runs and the behaviour hash hold.
#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

#define viewW 480 // the frame a moment must be inside to count as seen, until the renderer has drawn one
#define viewH 270
#define owlUp 45 // the owl sits this far above its tower's foot

static const unsigned odds[game_mKinds] = {0, 60, 60, 100, 70}; // in a hundred: the share of days each may come on

// momentDay runs noon to noon, so one night is one day and a moment never flips at midnight.
static int momentDay(const Game *g) { return (int)floor(g->Sky->Day + 0.5); }

static bool offered(const Game *g, int kind) {
    const GameMoments *m = &g->Moments;
    int day = momentDay(g);
    if (m->Seen == day + 1) {
        return m->kind == kind; // the day's moment may go on showing
    }
    return m->Cool == 0 && art_Hash(g->World->Seed + 135, day, kind) % 100 < odds[kind];
}

// spend marks the moment under way as seen: the budget is used only by what was on screen.
static void spend(Game *g) {
    GameMoments *m = &g->Moments;
    int day = momentDay(g);
    if (m->Seen == day + 1) {
        return;
    }
    m->Seen = day + 1;
    m->Cool = game_momentGap;
    m->kind = m->now;
    m->Shown++;
}

// onView is where a world spot, raised by up px, lies from the middle of the last frame, and whether it is inside.
static bool onView(Game *g, double wx, double wy, double up, double *sx) {
    if (g->tilt > 0) {
        return false; // the land is sliding away under the sky, or gone
    }
    int W = g->view.w > 0 ? g->view.w : viewW, H = g->view.h > 0 ? g->view.h : viewH;
    double vx, vy, cx, cy;
    game_Game_toView(g, wx, wy, &vx, &vy);
    game_Game_toView(g, g->camX, g->camY, &cx, &cy);
    double x = vx - cx, y = (vy - cy) * art_Squash - (world_World_Surface(g->World, wx, wy) - g->camZ) - up;
    if (sx != NULL) {
        sx[0] = x / W;
    }
    return fabs(x) < W / 2.0 - 4 && fabs(y) < H / 2.0 - 4;
}

static GameActor *actorAt(Game *g, int x, int y) {
    gameKey k = {x, y};
    GameActor **a = map_get(&g->actors, &k);
    return a != NULL ? a[0] : NULL;
}

// flank is the fawn's place by its mother: at her shoulder on the side toward the camera, where she cannot hide it.
static void flank(const GameActor *doe, double *x, double *y) {
    // ponytail: toward the camera is world +y, so a turned view may see it behind her; use the view's axis if so
    double side = doe->HX >= 0 ? 1 : -1;
    x[0] = doe->X - doe->HY * 10 * side + doe->HX * 2;
    y[0] = doe->Y + doe->HX * 10 * side + doe->HY * 2 + 3;
}

// fawn starts beside the nearest deer in view, then keeps to her side.
static void fawn(Game *g, double tod) {
    GameMoments *m = &g->Moments;
    if (m->now == game_mNone && tod >= 0.15 && tod < 0.25 && offered(g, game_mFawn)) {
        GameActor *best = NULL;
        double bd = 260;
        for (size_t i = 0; i < g->actors.cap; i++) {
            if (!map_used(&g->actors, i)) {
                continue;
            }
            GameActor *a = ((GameActor **)map_val(&g->actors, i))[0];
            double d = hypot(a->X - g->Player.X, a->Y - g->Player.Y);
            if (a->T.Kind == world_Deer && d < bd && onView(g, a->X, a->Y, 10, NULL)) {
                bd = d;
                best = a;
            }
        }
        if (best == NULL) {
            return;
        }
        m->now = game_mFawn;
        m->doeX = best->T.WX;
        m->doeY = best->T.WY;
        flank(best, &m->fx, &m->fy);
        m->fhx = m->fex = best->HX;
        m->fhy = m->fey = best->HY;
        m->fturn = best->turn;
        m->onScreen = 0;
    }
    if (m->now != game_mFawn) {
        return;
    }
    const GameActor *doe = actorAt(g, m->doeX, m->doeY);
    bool seen = doe != NULL && onView(g, m->fx, m->fy, 6, NULL);
    if (doe == NULL || (tod > 0.4 && !seen)) {
        m->now = game_mNone; // she has gone, or the morning has, while nobody watched
        return;
    }
    double tx, ty;
    flank(doe, &tx, &ty);
    double dx = tx - m->fx, dy = ty - m->fy, dl = hypot(dx, dy);
    m->fmoving = dl > 1.5;
    if (m->fmoving) {
        double v = fmin(dl, fmax(0.3, dl * 0.08)); // it hurries to catch up and dawdles when close
        m->fx += dx / dl * v;
        m->fy += dy / dl * v;
        m->fdist += v;
        m->fhx = dx / dl;
        m->fhy = dy / dl;
    } else {
        m->fhx = doe->HX;
        m->fhy = doe->HY;
    }
    m->fturn = game_easeTurn(&m->fex, &m->fey, m->fhx, m->fhy, m->fturn);
    m->onScreen = seen ? m->onScreen + 1 : 0;
    if (m->onScreen >= 120) {
        spend(g);
    }
}

// owl perches on the nearest tower at night, and stays while it is watched.
static void owl(Game *g, double tod) {
    GameMoments *m = &g->Moments;
    const GamePlayer *p = &g->Player;
    bool night = tod >= 0.8 || tod < 0.2;
    if (m->now == game_mNone && night && offered(g, game_mOwl)) {
        int cx = floor_div((int)p->X, world_LmW), cy = floor_div((int)p->Y, world_LmH);
        for (int j = cy - 1; j <= cy + 1 && m->now == game_mNone; j++) {
            for (int i = cx - 1; i <= cx + 1 && m->now == game_mNone; i++) {
                WorldLandmark l = world_World_Landmark(g->World, i, j);
                if (l.Kind == world_LTower && hypot(l.X - p->X, l.Y - p->Y) < 400) {
                    m->now = game_mOwl;
                    m->towerX = (int)l.X;
                    m->towerY = (int)l.Y;
                    m->onScreen = 0;
                }
            }
        }
    }
    if (m->now != game_mOwl) {
        return;
    }
    bool seen = onView(g, m->towerX, m->towerY, owlUp, NULL);
    if (!seen && (!night || hypot(m->towerX - p->X, m->towerY - p->Y) > 600)) {
        m->now = game_mNone; // flown off unseen with the day, or left behind
        return;
    }
    m->onScreen = seen ? m->onScreen + 1 : 0;
    if (m->onScreen >= 120) {
        spend(g);
    }
}

// sky's moments come only with the view fully up, so they are seen the moment they begin.
static void sky(Game *g) {
    GameMoments *m = &g->Moments;
    double sa, sz;
    game_Sky_Sun(g->Sky, &sa, &sz);
    const gameWeather *n = &g->Sky->Now;
    bool up = g->Up && g->tilt >= 1;
    bool clear =
        up && sa < -10 * M_PI / 180 && n->Cloud < 0.5 && n->Rain < 0.05 && n->Fog < 0.1 && game_Game_snowing(g) < 0.01;
    m->upT = up ? m->upT + 1 : 0;
    if (!up) {
        m->starDone = false;
    }
    if (m->streak > 0 && ++m->streak > 48) {
        m->streak = 0;
        m->starDone = true;
        m->now = game_mNone;
    }
    int wait = 20 * 60 + (int)(art_Hash(g->World->Seed + 136, momentDay(g), 0) % (20 * 60));
    if (m->now == game_mNone && clear && !m->starDone && m->upT >= wait && offered(g, game_mStar)) {
        m->now = game_mStar;
        m->streak = 1;
        spend(g);
    }
    bool snow = clear && world_World_AtF(g->World, g->Player.X, g->Player.Y, NULL).Kind == art_KSnow;
    if (snow && (m->now == game_mNone || m->now == game_mAurora) && offered(g, game_mAurora)) {
        m->now = game_mAurora;
        m->aurora = fmin(1, m->aurora + 1.0 / 180);
        if (m->aurora > 0.3) {
            spend(g);
        }
    } else if (m->now == game_mAurora) {
        m->aurora = fmax(0, m->aurora - 1.0 / 120);
        m->now = m->aurora > 0 ? game_mAurora : game_mNone;
    }
}

void game_Game_moments(Game *g) {
    GameMoments *m = &g->Moments;
    if (m->Cool > 0) {
        m->Cool--;
    }
    double tod = game_Sky_TimeOfDay(g->Sky);
    fawn(g, tod);
    owl(g, tod);
    sky(g);
}

bool game_Game_owlHeard(Game *g, double *pan) {
    const GameMoments *m = &g->Moments;
    double sx;
    if (m->now != game_mOwl || !onView(g, m->towerX, m->towerY, owlUp, &sx)) {
        return false;
    }
    pan[0] = fmax(0, fmin(1, 0.5 + sx));
    return true;
}

// ---------- drawing ----------

// halfOf is a fawn: the deer's own sprite at half size, warmer, with a few pale spots along its back; made once each.
static const ArtSprite *halfOf(const ArtSprite *s) {
    enum { slots = 512 };
    static const ArtSprite *from[slots];
    static ArtSprite *made[slots];
    size_t h = ((uintptr_t)s >> 4) % slots;
    while (from[h] != NULL && from[h] != s) {
        h = (h + 1) % slots;
    }
    if (from[h] == s) {
        return made[h];
    }
    int w = rect_dx(s->Img->rect), hh = rect_dy(s->Img->rect);
    ArtSprite *f = xcalloc(1, sizeof *f);
    f->Img = image_new(rect(0, 0, (w + 1) / 2, (hh + 1) / 2));
    f->AX = s->AX / 2;
    f->AY = s->AY / 2;
    f->ShadowRX = s->ShadowRX / 2;
    f->ShadowRY = imax(1, s->ShadowRY / 2);
    f->ShadowOX = s->ShadowOX / 2;
    int fw = (w + 1) / 2, fh = (hh + 1) / 2;
    for (int y = 0; y < fh; y++) {
        for (int x = 0; x < fw; x++) {
            const uint8_t *p = NULL; // any solid pixel of the four, so thin legs survive the halving
            for (int k = 0; k < 4 && p == NULL; k++) {
                int sx = imin(w - 1, x * 2 + k % 2), sy = imin(hh - 1, y * 2 + k / 2);
                const uint8_t *q = s->Img->pix + image_off(s->Img, s->Img->rect.min.x + sx, s->Img->rect.min.y + sy);
                p = q[3] >= 128 ? q : NULL;
            }
            if (p != NULL) {
                uint8_t *o = f->Img->pix + image_off(f->Img, x, y);
                o[0] = game_clampByte(p[0] * 1.08);
                o[1] = p[1];
                o[2] = game_clampByte(p[2] * 0.92);
                o[3] = 255;
            }
        }
    }
    for (int x = fw / 4; x < fw - fw / 4; x += 2) { // pale spots a pixel under the line of its back
        int y = 0;
        while (y < fh && f->Img->pix[image_off(f->Img, x, y) + 3] == 0) {
            y++;
        }
        if (y + 2 < fh && f->Img->pix[image_off(f->Img, x, y + 2) + 3] != 0) {
            memcpy(f->Img->pix + image_off(f->Img, x, y + 1 + (x / 2) % 2), &(Color){236, 222, 196, 255}, 4);
        }
    }
    from[h] = s;
    made[h] = f;
    return f;
}

// owlSprite is a small owl seen from in front: it needs no facing, so it is drawn in code rather than modelled.
static const ArtSprite *owlSprite(void) {
    static ArtSprite s;
    if (s.Img != NULL) {
        return &s;
    }
    static const char *const rows[9] = {".b..b.", "bbbbbb", "bEbbEb", "bbYbbb", "bwbbwb",
                                        "bwwwbb", "bwwwbb", ".bbbb.", "..y.y."};
    s.Img = image_new(rect(0, 0, 6, 9));
    s.AX = 3;
    s.AY = 8;
    for (int y = 0; y < 9; y++) {
        for (int x = 0; x < 6; x++) {
            static const Color pal[5] = {
                {92, 70, 52, 255}, {150, 120, 88, 255}, {240, 200, 70, 255}, {60, 48, 36, 255}};
            char c = rows[y][x];
            int k = c == 'b' ? 0 : c == 'w' ? 1 : c == 'E' ? 2 : c == 'Y' || c == 'y' ? 3 : -1;
            if (k >= 0) {
                memcpy(s.Img->pix + image_off(s.Img, x, y), &pal[k], 4);
            }
        }
    }
    return &s;
}

// towerTop is where the owl perches: the first solid pixel of the tower's sprite a little right of its middle.
static bool towerTop(Game *g, int ox, int oy, int *x, int *y, int *row) {
    const GameMoments *m = &g->Moments;
    int i;
    const gameChunk *ch = game_Chunks_at(g->Chunks, m->towerX, m->towerY, &i);
    const ArtSprite *s = NULL;
    for (int k = 0; k < ch->things.len && s == NULL; k++) {
        WorldThing t = ch->things.data[k];
        if (t.Kind == world_Tower && t.WX == m->towerX && t.WY == m->towerY) {
            s = ch->sprites[k];
        }
    }
    if (s == NULL) {
        return false;
    }
    double vx, vy;
    game_Game_toView(g, m->towerX, m->towerY, &vx, &vy);
    int c = imin(rect_dx(s->Img->rect) - 1, rect_dx(s->Img->rect) / 2 + 6), top = 0;
    while (top < rect_dy(s->Img->rect) - 1 &&
           s->Img->pix[image_off(s->Img, s->Img->rect.min.x + c, s->Img->rect.min.y + top) + 3] < 128) {
        top++;
    }
    x[0] = (int)floor(vx) - ox - s->AX + c;
    y[0] = (int)floor(vy * art_Squash - (double)ch->surf[i]) - oy - s->AY + top;
    row[0] = (int)floor(vy) + 1; // drawn just after its tower
    return true;
}

void game_Game_lingerSprites(Game *g, int ox, int oy) {
    const GameMoments *m = &g->Moments;
    if (m->now == game_mFawn) {
        gameKey k = {m->doeX, m->doeY};
        GameActor **doe = map_get(&g->actors, &k);
        const char *frame = "idle";
        if (m->fmoving) {
            static const char *const cycle[4] = {"walkA", "idle", "walkB", "idle"};
            frame = cycle[(int)(m->fdist / 3) % 4]; // short legs: quicker steps
        } else if (doe != NULL && strcmp(game_Actor_Frame(doe[0]), "graze") == 0) {
            frame = "graze";
        }
        double vx, vy;
        game_Game_toView(g, m->fx, m->fy, &vx, &vy);
        vec_push(&g->ds,
                 ((gameDrawable){.s = halfOf(art_Turned("deer", frame, game_Game_viewTurn(g, m->fturn))),
                                 .x = (int)round(vx) - ox,
                                 .y = (int)floor(vy * art_Squash - world_World_Surface(g->World, m->fx, m->fy)) - oy,
                                 .row = (int)floor(vy),
                                 .shadow = true}));
    }
    int x, y, row;
    if (m->now == game_mOwl && towerTop(g, ox, oy, &x, &y, &row)) {
        vec_push(&g->ds, ((gameDrawable){.s = owlSprite(), .x = x, .y = y, .row = row}));
    }
}

static void add(Image *img, int x, int y, double r, double gg, double b, double a) {
    if (a <= 0 || !pt_in(pt(x, y), img->rect)) {
        return;
    }
    uint8_t *o = img->pix + image_off(img, x, y);
    o[0] = game_clampByte(o[0] + r * a);
    o[1] = game_clampByte(o[1] + gg * a);
    o[2] = game_clampByte(o[2] + b * a);
}

// ringGlow: after dark each clump of a mushroom ring breathes a cold light, a little out of step with the next.
static void ringGlow(Game *g, Image *img, const ArtDepth *d, const WorldLandmark *l, int ox, int oy, double k) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    WorldThings ts = world_Landmark_Things(l);
    double t = (double)g->Tick / 60 / 4; // a slow breath, four seconds
    for (int i = 0; i < ts.len; i++) {
        if (ts.data[i].Kind != world_Shroom) {
            continue;
        }
        double vx, vy, wx = ts.data[i].WX, wy = ts.data[i].WY;
        game_Game_toView(g, wx, wy, &vx, &vy);
        int sx = (int)floor(vx) - ox, sy = (int)floor(vy * art_Squash - world_World_Surface(g->World, wx, wy)) - oy;
        if (sx < -20 || sy < -20 || sx > W + 20 || sy > H + 20) {
            continue;
        }
        double p = (0.55 + 0.45 * sin(2 * M_PI * (t + i * 0.09))) * k;
        for (int yy = -17; yy <= 3; yy++) {
            for (int xx = -14; xx <= 14; xx++) {
                int X = sx + xx, Y = sy + yy;
                if (X < 0 || Y < 0 || X >= W || Y >= H || abs(d->Row[Y * W + X] - (int)floor(vy) - yy * 2) > 14) {
                    continue; // a pool on the ground round it: not on a hill behind, nor one in front
                }
                double r = hypot(xx, (yy + 3) * 1.4) / 13, a = (1 - r) * (1 - r) * 0.55 * p;
                add(img, X, Y, 90, 230, 200, r < 1 ? floor(a * 6 + art_Bayer(X, Y)) / 6 : 0);
            }
        }
        for (int yy = -5; yy <= -1; yy++) { // the caps themselves lit
            for (int xx = -3; xx <= 3; xx++) {
                add(img, sx + xx, sy + yy, 60, 200, 170, p * 0.7);
            }
        }
    }
    vec_free(&ts);
}

// occluders is the nearest view row drawn at each pixel of a box: the land's, or a sprite's where one covers it.
static int32_t *occluders(Game *g, const ArtDepth *d, int W, int x0, int y0, int x1, int y1) {
    int bw = x1 - x0, bh = y1 - y0;
    int32_t *occ = xmalloc(sizeof(int32_t) * (size_t)(bw * bh));
    for (int y = y0; y < y1; y++) {
        memcpy(occ + (size_t)((y - y0) * bw), d->Row + (size_t)(y * W + x0), sizeof(int32_t) * (size_t)bw);
    }
    // ponytail: a swaying tree's bend and a wader's hidden legs are not followed; the beam may slip a pixel there
    for (int i = 0; i < g->ds.len; i++) {
        const gameDrawable *e = &g->ds.data[i];
        const Image *si = e->s->Img;
        int sw = rect_dx(si->rect), sh = rect_dy(si->rect);
        for (int sy = imax(0, y0 - e->y + e->s->AY); sy < imin(sh, y1 - e->y + e->s->AY); sy++) {
            const uint8_t *src = si->pix + (size_t)sy * (size_t)si->stride;
            int32_t *o = occ + (size_t)((e->y + sy - e->s->AY - y0) * bw);
            for (int sx = 0; sx < sw; sx++) {
                int x = e->x + (e->flip ? e->s->AX - sx : sx - e->s->AX);
                if (src[sx * 4 + 3] != 0 && x >= x0 && x < x1 && o[x - x0] < e->row) {
                    o[x - x0] = e->row;
                }
            }
        }
    }
    return occ;
}

// beam: a lighthouse's light turns once in ten seconds at its lamp's height, behind whatever stands nearer than it.
static void beam(Game *g, Image *img, const ArtDepth *d, const WorldLandmark *l, int ox, int oy, double night) {
    int W = rect_dx(img->rect), H = rect_dy(img->rect);
    double lvx, lvy, ax, ay, surf = world_World_Surface(g->World, l->FX, l->FY);
    game_Game_toView(g, l->FX, l->FY, &lvx, &lvy);
    double th = 2 * M_PI * (double)(g->Tick % 600) / 600;
    game_Game_toView(g, l->FX + cos(th), l->FY + sin(th), &ax, &ay);
    double ux = ax - lvx, uy = ay - lvy, z = surf - art_LighthouseLamp.y; // the lamp's height
    int lx = (int)floor(lvx) - ox + art_LighthouseLamp.x,
        ly = (int)floor(lvy * art_Squash - surf) - oy + art_LighthouseLamp.y;
    double ul = hypot(ux, uy), reach = 420, half = 0.14 * reach + 7;
    ux /= ul, uy /= ul;
    // the wedge's box on screen: the lamp, and the two corners of its far end
    double ex[3] = {0, ux * reach - uy * half, ux * reach + uy * half},
           ey[3] = {0, uy * reach + ux * half, uy * reach - ux * half};
    int x0 = W, x1 = 0, y0 = H, y1 = 0;
    for (int i = 0; i < 3; i++) {
        x0 = imin(x0, lx + (int)floor(ex[i]) - 1), x1 = imax(x1, lx + (int)ceil(ex[i]) + 1);
        y0 = imin(y0, ly + (int)floor(ey[i] * art_Squash) - 1), y1 = imax(y1, ly + (int)ceil(ey[i] * art_Squash) + 1);
    }
    x0 = imax(0, x0), x1 = imin(W, x1), y0 = imax(0, y0), y1 = imin(H, y1);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    int32_t *occ = occluders(g, d, W, x0, y0, x1, y1);
    int bw = x1 - x0;
    for (int y = y0; y < y1; y++) {
        double vy = (double)(y + oy) + z, ry = vy / art_Squash - lvy; // the beam's own view row at this screen row
        for (int x = x0; x < x1; x++) {
            double rx = (double)(x + ox) - lvx, along = rx * ux + ry * uy, across = fabs(rx * uy - ry * ux);
            if (along < 3 || across > along * 0.14 + 7) {
                continue; // past where the beam has faded to nothing
            }
            double ang = across / along, wdt = 0.07 + 3.0 / along; // narrow enough that the angle is its tangent
            double a = exp(-ang * ang / (wdt * wdt) - along / 170) * 0.85 * night;
            if (a < 0.03 || occ[(y - y0) * bw + (x - x0)] > (int)floor(lvy + ry)) {
                continue; // faint, or something nearer than the beam stands here
            }
            add(img, x, y, 255, 236, 180, floor(a * 5 + art_Bayer(x, y)) / 5);
        }
    }
    double face = uy; // swinging down the screen, toward us
    bool lampSeen = lx >= x0 && lx < x1 && ly >= y0 && ly < y1 && occ[(ly - y0) * bw + (lx - x0)] <= (int)floor(lvy);
    if (face > 0.85 && lampSeen) {
        double f = (face - 0.85) / 0.15 * night;
        for (int yy = -8; yy <= 8; yy++) {
            for (int xx = -8; xx <= 8; xx++) {
                add(img, lx + xx, ly + yy, 255, 245, 210, f * fmax(0, 1 - hypot(xx, yy) / 8));
            }
        }
    }
    free(occ);
}

void game_Game_lingerLights(Game *g, Image *img, const ArtDepth *d, int ox, int oy) {
    double night;
    game_Sky_Light(g->Sky, NULL, NULL, NULL, &night);
    double k = fmin(1, fmax(0, (night - 0.3) / 0.4));
    if (k > 0) {
        int cx = floor_div((int)g->camX, world_LmW), cy = floor_div((int)g->camY, world_LmH);
        for (int j = cy - 1; j <= cy + 1; j++) {
            for (int i = cx - 1; i <= cx + 1; i++) {
                WorldLandmark l = world_World_Landmark(g->World, i, j);
                if (l.Kind == world_LRing && hypot(l.X - g->camX, l.Y - g->camY) < 500) {
                    ringGlow(g, img, d, &l, ox, oy, k);
                } else if (l.Kind == world_LLighthouse && hypot(l.FX - g->camX, l.FY - g->camY) < 700) {
                    beam(g, img, d, &l, ox, oy, k);
                }
            }
        }
    }
    int x, y, row;
    if (g->Moments.now == game_mOwl && night > 0.3 && towerTop(g, ox, oy, &x, &y, &row)) {
        // ponytail: the eyes catch the light over anything in front of them; test the occluders if a tree hides an owl
        add(img, x - 2, y - 6, 200, 160, 50, night * 0.8);
        add(img, x + 1, y - 6, 200, 160, 50, night * 0.8);
    }
}
