#include "game_internal.h"

#define torchR 40
#define postR 50
#define candleR 26
#define windowR 22

static void addLight(Game *g, gameLight l) { vec_push(&g->lights, l); }

// light swaps in a landmark's lit sprite and adds its pool; things that give no light pass through unchanged.
const ArtSprite *game_Game_light(Game *g, WorldThing th, const gameDrawable *e) {
    char frame[2] = {0, 0};
    switch (th.Kind) {
    case world_Torch: {
        double ph = (double)(th.Var % 97);
        addLight(g, (gameLight){e->x, e->y - 18, 3 * sin(((double)g->Tick) * 0.21 + ph) + torchR, 1, game_flame});
        frame[0] = (char)('0' + (g->Tick / 7 + (int)ph) % 3);
        return game_spriteCache_get(g->sprites, th, frame);
    }
    case world_Campfire: {
        double ph = (double)(th.Var % 89);
        addLight(g, (gameLight){e->x, e->y - 5, 4 * sin(((double)g->Tick) * 0.17 + ph) + 54, 1, game_flame});
        frame[0] = (char)('0' + (g->Tick / 6 + (int)ph) % 3);
        return game_spriteCache_get(g->sprites, th, frame);
    }
    case world_Lantern:
        addLight(g, (gameLight){e->x + art_LanternGlow.x, e->y + art_LanternGlow.y, postR, 1, game_plain});
        return game_spriteCache_get(g->sprites, th, "lit");
    case world_Shrine:
        addLight(g, (gameLight){e->x, e->y - 12, candleR, 1, game_plain});
        break;
    case world_Lighthouse:
        addLight(g,
                 (gameLight){e->x + art_LighthouseLamp.x, e->y + art_LighthouseLamp.y, game_lanternR, 1, game_plain});
        break;
    case world_Tower:
        addLight(g, (gameLight){e->x - 3, e->y - game_towerWin, windowR, 0.8, game_window});
        break;
    }
    return e->s;
}

static void warm(Image *img, int x, int y, double k) {
    if (!pt_in(pt(x, y), img->rect)) {
        return;
    }
    uint8_t *p = img->pix + image_off(img, x, y);
    p[0] = game_clampByte(246 * k + (double)p[0]);
    p[1] = game_clampByte(200 * k + (double)p[1]);
    p[2] = game_clampByte(106 * k + (double)p[2]);
}

// windows draws what the grade can't: a tower's lit window and a soft halo round each flame, added after the dark.
void game_Game_windows(Image *img, const gameLight *ls, int n) {
    for (int i = 0; i < n; i++) {
        gameLight l = ls[i];
        switch (l.deco) {
        case game_window:
            for (int y = l.y - 2; y <= l.y + 1; y++) {
                for (int x = l.x; x <= l.x + 1; x++) {
                    warm(img, x, y, 1);
                }
            }
            break;
        case game_flame:
            for (int dy = -3; dy <= 3; dy++) {
                for (int dx = -3; dx <= 3; dx++) {
                    double d = hypot((double)dx, (double)dy);
                    if (d <= 3 && art_Bayer(l.x + dx, l.y + dy) < 1 - d / 3.4) {
                        warm(img, l.x + dx, l.y + dy, 0.25);
                    }
                }
            }
            break;
        }
    }
}

// nearFire is how close the walker is to a shrine's torches or a stone circle's fire, for the crackle.
double game_Game_nearFire(Game *g) {
    const GamePlayer *p = &g->Player;
    double best = 0.0;
    int cx = game_floorDiv((int)p->X, world_LmW), cy = game_floorDiv((int)p->Y, world_LmH);
    for (int y = cy - 1; y <= cy + 1; y++) {
        for (int x = cx - 1; x <= cx + 1; x++) {
            WorldLandmark l = world_World_Landmark(g->World, x, y);
            if (l.Kind == world_LShrine || l.Kind == world_LStones) {
                best = fmax(best, pow(fmax(0, 1 - hypot(l.X - p->X, l.Y - p->Y) / 160), 2));
            }
        }
    }
    return best;
}
