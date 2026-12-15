// Port of go/art/critters.go: hand-drawn region maps, each region lit along its own ramp from the shared sun.
#include "art_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const Color fur_fox_[] = {ART_RGB(0x6a2e36), ART_RGB(0xa8483a), ART_RGB(0xd46e3c), ART_RGB(0xee9a4e),
                                 ART_RGB(0xf8c27a)};
static const ArtRamp fur_fox = ART_RAMP_OF(fur_fox_);
static const Color fur_cream_[] = {ART_RGB(0xa08c8c), ART_RGB(0xd4c4b4), ART_RGB(0xf0e6d6), ART_RGB(0xfcf6ec)};
static const ArtRamp fur_cream = ART_RAMP_OF(fur_cream_);
static const Color fur_sock_[] = {ART_RGB(0x2e2232), ART_RGB(0x48343e), ART_RGB(0x64484a)};
static const ArtRamp fur_sock = ART_RAMP_OF(fur_sock_);
static const Color fur_deer_[] = {ART_RGB(0x5a3438), ART_RGB(0x8a5442), ART_RGB(0xb07a52), ART_RGB(0xcc9c68),
                                  ART_RGB(0xe4bc88)};
static const ArtRamp fur_deer = ART_RAMP_OF(fur_deer_);
static const Color fur_antler_[] = {ART_RGB(0x7a6458), ART_RGB(0xb4a08a), ART_RGB(0xdccab0)};
static const ArtRamp fur_antler = ART_RAMP_OF(fur_antler_);
static const Color fur_rabbit_[] = {ART_RGB(0x5c4a54), ART_RGB(0x8a7a78), ART_RGB(0xae9e94), ART_RGB(0xccbeb0),
                                    ART_RGB(0xe6dccc)};
static const ArtRamp fur_rabbit = ART_RAMP_OF(fur_rabbit_);
static const Color fur_raven_[] = {ART_RGB(0x14121a), ART_RGB(0x1e1c28), ART_RGB(0x2c2a3a), ART_RGB(0x40405a)};
static const ArtRamp fur_raven = ART_RAMP_OF(fur_raven_);
static const Color fur_condorBand_[] = {ART_RGB(0x8a8a96), ART_RGB(0xb8b8c2), ART_RGB(0xdcdce2)};
static const ArtRamp fur_condorBand = ART_RAMP_OF(fur_condorBand_);
static const Color fur_ringtail_[] = {ART_RGB(0x4a3e3e), ART_RGB(0x76665a), ART_RGB(0xa08c74), ART_RGB(0xc4b092),
                                      ART_RGB(0xdccaa8)};
static const ArtRamp fur_ringtail = ART_RAMP_OF(fur_ringtail_);
static const Color cabinTin_[] = {ART_RGB(0x3e3c48), ART_RGB(0x5e5a66), ART_RGB(0x82808a), ART_RGB(0xa8a4ac),
                                  ART_RGB(0xc8c4cc)};
static const ArtRamp cabinTin = ART_RAMP_OF(cabinTin_);
static const Color fur_bighorn_[] = {ART_RGB(0x5a3a3a), ART_RGB(0x8a5e48), ART_RGB(0xb08460), ART_RGB(0xcca67c),
                                     ART_RGB(0xe2c69c)};
static const ArtRamp fur_bighorn = ART_RAMP_OF(fur_bighorn_);
static const Color fur_horn_[] = {ART_RGB(0x6a5248), ART_RGB(0x9a8068), ART_RGB(0xc4ae8e), ART_RGB(0xe0d0b0)};
static const ArtRamp fur_horn = ART_RAMP_OF(fur_horn_);
static const Color fur_jack_[] = {ART_RGB(0x5a4646), ART_RGB(0x8a7262), ART_RGB(0xb09a80), ART_RGB(0xcebc9e),
                                  ART_RGB(0xe6d8bc)};
static const ArtRamp fur_jack = ART_RAMP_OF(fur_jack_);
static const Color fur_coyote_[] = {ART_RGB(0x4a3a40), ART_RGB(0x76605a), ART_RGB(0xa08670), ART_RGB(0xc2a888),
                                    ART_RGB(0xdcc8a6)};
static const ArtRamp fur_coyote = ART_RAMP_OF(fur_coyote_);
static const Color fur_pink_[] = {ART_RGB(0xa8687a), ART_RGB(0xd4949c), ART_RGB(0xf0bcbc)};
static const ArtRamp fur_pink = ART_RAMP_OF(fur_pink_);
static const Color fur_duckG_[] = {ART_RGB(0x1e4040), ART_RGB(0x2a6450), ART_RGB(0x3e8a5e), ART_RGB(0x6ab070)};
static const ArtRamp fur_duckG = ART_RAMP_OF(fur_duckG_);
static const Color fur_duckB_[] = {ART_RGB(0x5e4848), ART_RGB(0x8a6656), ART_RGB(0xac8a6c)};
static const ArtRamp fur_duckB = ART_RAMP_OF(fur_duckB_);
static const Color fur_duckW_[] = {ART_RGB(0x7a7c8c), ART_RGB(0xa8acb4), ART_RGB(0xccd0d0), ART_RGB(0xeceee8)};
static const ArtRamp fur_duckW = ART_RAMP_OF(fur_duckW_);
static const Color fur_bill_[] = {ART_RGB(0xa46a2a), ART_RGB(0xdca040), ART_RGB(0xf4cc6a)};
static const ArtRamp fur_bill = ART_RAMP_OF(fur_bill_);
static const Color fur_hat_[] = {ART_RGB(0x8a5e36), ART_RGB(0xc08e48), ART_RGB(0xe2b85e), ART_RGB(0xf6dc8e)};
static const ArtRamp fur_hat = ART_RAMP_OF(fur_hat_);
static const Color fur_skin_[] = {ART_RGB(0xb47a6a), ART_RGB(0xe0a488), ART_RGB(0xf4c8a8)};
static const ArtRamp fur_skin = ART_RAMP_OF(fur_skin_);
static const Color fur_cloak_[] = {ART_RGB(0x2e4650), ART_RGB(0x3e6a6c), ART_RGB(0x529088), ART_RGB(0x7cb4a0)};
static const ArtRamp fur_cloak = ART_RAMP_OF(fur_cloak_);
static const Color fur_scarf_[] = {ART_RGB(0x7a2e3a), ART_RGB(0xb4443e), ART_RGB(0xdc6a4e)};
static const ArtRamp fur_scarf = ART_RAMP_OF(fur_scarf_);
static const Color fur_pack_[] = {ART_RGB(0x5a3e3a), ART_RGB(0x84604a), ART_RGB(0xa88462)};
static const ArtRamp fur_pack = ART_RAMP_OF(fur_pack_);
static const Color fur_hair_[] = {ART_RGB(0x3e2a2a), ART_RGB(0x5e4036), ART_RGB(0x7e5a46)};
static const ArtRamp fur_hair = ART_RAMP_OF(fur_hair_);
static const Color fur_bird_[] = {ART_RGB(0x2e2a40), ART_RGB(0x4a4660), ART_RGB(0x6e6a84)};
static const ArtRamp fur_bird = ART_RAMP_OF(fur_bird_);
static const Color fur_breast_[] = {ART_RGB(0xb86a4a), ART_RGB(0xe09868)};
static const ArtRamp fur_breast = ART_RAMP_OF(fur_breast_);
static const Color fur_dog_[] = {ART_RGB(0x5e3632), ART_RGB(0x8e5a3e), ART_RGB(0xba8450), ART_RGB(0xdaaa6c),
                                 ART_RGB(0xf0cc94)};
static const ArtRamp fur_dog = ART_RAMP_OF(fur_dog_);
static const Color fur_ear_[] = {ART_RGB(0x3e2a2e), ART_RGB(0x60402e), ART_RGB(0x805640)};
static const ArtRamp fur_ear = ART_RAMP_OF(fur_ear_);

static const Color wood_wreck_[] = {ART_RGB(0x3e2c3a), ART_RGB(0x5c4044), ART_RGB(0x7c5a4c), ART_RGB(0x9a7a60),
                                    ART_RGB(0xb49874)};
static const ArtRamp wood_wreck = ART_RAMP_OF(wood_wreck_);
static const Color fur_marmot_[] = {ART_RGB(0x5a4038), ART_RGB(0x86644a), ART_RGB(0xae8a5e), ART_RGB(0xcaa878)};
static const ArtRamp fur_marmot = ART_RAMP_OF(fur_marmot_);

#define MAXFRAMES 40

typedef struct {
    const char *name;
    ArtRows rows;
    ArtSprite *sprite;
} creatureFrame;

typedef struct {
    const char *name;
    const ArtRamp *ramps[128];
    const char *flat[128]; // unshaded details: eyes, noses
    creatureFrame frames[MAXFRAMES];
    int nframes;
    int shadow;
    double fit;   // an animal: its shadow is this share of how wide it looks in each pose and turn, measured at start
    bool masonry; // its stone is coursed: joints are drawn on, since a model has only shapes
} creature;

static creature creatures[40];
static int ncreatures;
static ArtSprite *nobody;

// turned lists the creatures drawn from 3D models, the walker first; the hare is the rabbit's model in its own colours.
static const struct {
    const char *name;
    const artTurns *t;
} turned[] = {{"walker", &art_walkerTurns},   {"fox", &art_foxTurns},           {"deer", &art_deerTurns},
              {"rabbit", &art_rabbitTurns},   {"hare", &art_rabbitTurns},       {"goat", &art_goatTurns},
              {"marmot", &art_marmotTurns},   {"heron", &art_heronTurns},       {"squirrel", &art_squirrelTurns},
              {"duck", &art_duckTurns},       {"dog", &art_dogTurns},           {"rowboat", &art_rowboatTurns},
              {"bench", &art_benchTurns},     {"log", &art_logTurns},           {"signarm", &art_signarmTurns},
              {"den", &art_denTurns},         {"wreck", &art_wreckTurns},       {"gate", &art_gateTurns},
              {"hall", &art_hallTurns},       {"arch", &art_archTurns},         {"archlet", &art_archletTurns},
              {"bighorn", &art_bighornTurns}, {"jackrabbit", &art_rabbitTurns}, {"coyote", &art_foxTurns},
              {"cabin", &art_cabinTurns},     {"ringtail", &art_ringtailTurns}};
#define NTURNED ((int)(sizeof turned / sizeof turned[0]))
static ArtSprite **turnedSprites[sizeof turned / sizeof turned[0]];

ArtRows art_rows(const char *const *r, int n) {
    if (n > ART_MAXROWS) {
        abort();
    }
    ArtRows out = {{0}, n};
    for (int i = 0; i < n; i++) {
        out.r[i] = r[i];
    }
    return out;
}

static creature *findCreature(const char *name) {
    for (int i = 0; i < ncreatures; i++) {
        if (strcmp(creatures[i].name, name) == 0) {
            return &creatures[i];
        }
    }
    return NULL;
}

static creatureFrame *findFrame(creature *c, const char *frame) {
    for (int i = 0; i < c->nframes; i++) {
        if (strcmp(c->frames[i].name, frame) == 0) {
            return &c->frames[i];
        }
    }
    return NULL;
}

void art_setFrame(const char *name, const char *frame, ArtRows rows) {
    creature *c = findCreature(name);
    if (!c) {
        abort();
    }
    creatureFrame *f = findFrame(c, frame);
    if (!f) {
        if (c->nframes == MAXFRAMES) {
            abort();
        }
        f = &c->frames[c->nframes++];
        f->name = frame;
    }
    f->rows = rows;
}

static creature *newCreature(const char *name, int shadow) {
    if (ncreatures == (int)(sizeof creatures / sizeof creatures[0])) {
        fprintf(stderr, "art: more creatures than the table holds\n");
        abort();
    }
    creature *c = &creatures[ncreatures++];
    c->name = name;
    c->shadow = shadow;
    return c;
}

static char region(const ArtRows *s, int x, int y) {
    if (y < 0 || y >= s->n || x < 0 || x >= (int)strlen(s->r[y])) {
        return '.';
    }
    return s->r[y][x];
}

static ArtSprite *shadeRegions(const ArtRows *rows, const creature *c) {
    int w = 0;
    for (int i = 0; i < rows->n; i++) {
        w = imax(w, (int)strlen(rows->r[i]));
    }
    int h = rows->n;
    ArtSprite *s = art_newSprite(w, h, w / 2, h - 1);
    for (int y = 0; y < h; y++) {
        int n = (int)strlen(rows->r[y]);
        for (int x = 0; x < n; x++) {
            unsigned char k = (unsigned char)rows->r[y][x];
            if (k < 128 && c->flat[k]) {
                art_Sprite_set(s, x, y, art_hex(c->flat[k]));
                continue;
            }
            const ArtRamp *r = k < 128 ? c->ramps[k] : NULL;
            if (!r) {
                continue;
            }
            // light from the upper-left: lit where the region continues down-right, shaded where it ends there
            double v = 0.55;
            for (int d = 1; d <= 2; d++) {
                if ((unsigned char)region(rows, x - d, y - d) != k) {
                    v += 0.16 / (double)d;
                }
                if ((unsigned char)region(rows, x + d, y + d) != k) {
                    v -= 0.2 / (double)d;
                }
            }
            v -= (double)y / (double)h * 0.12;
            if (c->masonry && r == &art_Stone && (y % 4 == 0 || (x + y / 4 * 3) % 7 == 0)) {
                v -= 0.14;
            }
            Color col = art_Ramp_Pick(r, v, x, y, 0.25);
            // soft outline: only where the silhouette meets empty space below or right
            if (region(rows, x, y + 1) == '.' || region(rows, x + 1, y) == '.') {
                col = r->data[0];
            }
            if (r == &fur_hat && (region(rows, x, y - 1) == '.' || region(rows, x - 1, y) == '.')) {
                col = art_hex("5a3a30"); // the straw hat edged all round, so it parts from golden grass
            }
            art_Sprite_set(s, x, y, col);
        }
    }
    s->ShadowRX = c->shadow;
    s->ShadowRY = imax(2, c->shadow / 3);
    s->ShadowOX = 1;
    return s;
}

static void defineCreatures(void) {
    creature *b = newCreature("rowboat", 0); // not an animal, but shaded the same way from the same kind of table
    b->ramps['h'] = &art_Bark;
    b->flat['b'] = "7c5a4c";
    b->flat['i'] = "3e2c3a";
    b->flat['B'] = "b89a72";
    b->flat['o'] = "5c4044";
    creature *s = newCreature("bench", 9); // the seats turn with the camera, so they come from models too
    s->ramps['s'] = &art_Bark;
    s->ramps['l'] = &art_Bark;
    s = newCreature("log", 13);
    s->ramps['k'] = &art_Bark;
    s->ramps['m'] = &art_Grass;
    s->ramps['r'] = &art_Dirt;
    s->flat['h'] = "2a1e2a";
    s = newCreature("signarm", 0); // a signpost's boards point at real places, so they must turn with the camera
    s->flat['p'] = "d2b480";
    s->flat['d'] = "6a4c40";
    s = newCreature("den", 16);
    s->ramps['d'] = &art_Dirt;
    s->ramps['g'] = &art_Grass;
    s->ramps['s'] = &art_Sand;
    s->ramps['r'] = &art_Stone;
    s->flat['h'] = "1c1420";
    static const char *const ruins[2] = {"gate", "hall"};
    for (int i = 0; i < 2; i++) {
        s = newCreature(ruins[i], 22);
        s->masonry = true;
        s->ramps['p'] = &art_Stone;
        s->ramps['w'] = &art_Stone;
        s->ramps['a'] = &art_Stone;
        s->ramps['c'] = &art_Stone;
        s->ramps['f'] = &art_Stone;
        s->ramps['g'] = &art_Leaf;
    }
    s = newCreature("cabin", 30); // grey weathered boards, a rusted tin roof
    s->ramps['w'] = &art_Bark;
    s->ramps['r'] = &cabinTin;
    s->flat['d'] = "2a1e22";
    s->flat['k'] = "1e1a22";
    static const char *const arches[2] = {"arch", "archlet"};
    for (int i = 0; i < 2; i++) {
        s = newCreature(arches[i], 24); // pale slickrock, so it stands out from the red sand round it
        s->ramps['a'] = &art_Slick;
        s->ramps['l'] = &art_Slick;
        s->ramps['b'] = &art_Slick;
    }
    s = newCreature("wreck", 0);
    s->ramps['h'] = &wood_wreck;
    s->flat['i'] = "2a2028";
    s->flat['r'] = "c8b08a";
    s->flat['b'] = "dcc8a0";
    s->flat['m'] = "5c4044";
    creature *c = newCreature("fox", 11);
    c->fit = 0.5;
    c->ramps['F'] = &fur_fox;
    c->ramps['T'] = &fur_fox;
    c->ramps['C'] = &fur_cream;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("deer", 12);
    c->fit = 0.5;
    c->ramps['D'] = &fur_deer;
    c->ramps['A'] = &fur_antler;
    c->ramps['C'] = &fur_cream;
    c->ramps['W'] = &fur_cream;
    c->ramps['E'] = &fur_deer;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("rabbit", 6);
    c->fit = 0.5;
    c->ramps['R'] = &fur_rabbit;
    c->ramps['P'] = &fur_pink;
    c->ramps['C'] = &fur_cream;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "c47a82";

    c = newCreature("hare", 6); // the rabbit in its winter coat
    c->fit = 0.5;
    c->ramps['R'] = &fur_cream;
    c->ramps['P'] = &fur_pink;
    c->ramps['C'] = &fur_duckW;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "c47a82";

    c = newCreature("goat", 10);
    c->fit = 0.5;
    c->ramps['G'] = &fur_cream;
    c->ramps['T'] = &fur_cream;
    c->ramps['C'] = &fur_rabbit;
    c->ramps['E'] = &fur_rabbit;
    c->ramps['b'] = &fur_rabbit;
    c->ramps['H'] = &fur_antler;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("bighorn", 10);
    c->fit = 0.5;
    c->ramps['G'] = &fur_bighorn;
    c->ramps['T'] = &fur_bighorn;
    c->ramps['C'] = &fur_cream;
    c->ramps['E'] = &fur_bighorn;
    c->ramps['H'] = &fur_horn;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("ringtail", 6); // buff and grey, pale round the eyes, the tail ringed black and white
    c->fit = 0.5;
    c->ramps['Q'] = &fur_ringtail;
    c->ramps['C'] = &fur_cream;
    c->ramps['T'] = &fur_raven;
    c->ramps['W'] = &fur_cream;
    c->flat['e'] = "0e0c10";
    c->flat['n'] = "2a1e26";

    c = newCreature("jackrabbit", 6); // the rabbit in desert grey-tan
    c->fit = 0.5;
    c->ramps['R'] = &fur_jack;
    c->ramps['P'] = &fur_pink;
    c->ramps['C'] = &fur_cream;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("coyote", 11); // the fox in grey-tawny
    c->fit = 0.5;
    c->ramps['F'] = &fur_coyote;
    c->ramps['T'] = &fur_coyote;
    c->ramps['C'] = &fur_cream;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("marmot", 5);
    c->fit = 0.5;
    c->ramps['M'] = &fur_marmot;
    c->ramps['T'] = &fur_marmot;
    c->ramps['C'] = &fur_cream;
    c->ramps['p'] = &fur_sock;
    c->ramps['s'] = &fur_sock;
    c->ramps['d'] = &art_Dirt;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    c->flat['h'] = "2a1e26";
    art_setFrame("marmot", "burrow", art_rows(ART_LIST("..ddddd..", ".ddhhhdd.", "ddhhhhhdd")));

    c = newCreature("heron", 3);
    c->fit = 0.3; // a slim one, under its body rather than its long bill
    c->ramps['W'] = &fur_duckW;
    c->ramps['B'] = &fur_bird;
    c->ramps['K'] = &fur_bird;
    c->ramps['Y'] = &fur_bill;
    c->ramps['L'] = &fur_bill;
    c->flat['e'] = "1a1a20";

    c = newCreature("squirrel", 5);
    c->fit = 0.5;
    c->ramps['Q'] = &fur_fox;
    c->ramps['T'] = &fur_fox;
    c->ramps['C'] = &fur_cream;
    c->ramps['p'] = &fur_sock;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("duck", 0);
    c->ramps['G'] = &fur_duckG;
    c->ramps['B'] = &fur_duckB;
    c->ramps['W'] = &fur_duckW;
    c->ramps['Y'] = &fur_bill;
    c->flat['e'] = "1a1a20";

    c = newCreature("bird", 0);
    c->ramps['B'] = &fur_bird;
    c->ramps['R'] = &fur_breast;
    art_setFrame("bird", "up",
                 art_rows(ART_LIST("BB.......BB", ".BBB...BBB.", "...BBRBB...", "....BBB....", ".....B.....")));
    art_setFrame("bird", "down",
                 art_rows(ART_LIST("...........", "....BRB....", "..BBBBBBB..", ".BB.....BB.", "BB.......BB")));

    c = newCreature("raven", 0); // broader than a songbird, all black, a wedge of a tail
    c->ramps['B'] = &fur_raven;
    art_setFrame("raven", "up",
                 art_rows(ART_LIST("BB.........BB", ".BBB.....BBB.", "..BBBB.BBBB..", "....BBBBB....", ".....BBB.....",
                                   "......B......")));
    art_setFrame("raven", "down",
                 art_rows(ART_LIST(".............", ".....BBB.....", "...BBBBBBB...", ".BBBB.B.BBBB.", "BB...BBB...BB",
                                   "......B......")));
    art_setFrame("raven", "roll",
                 art_rows(ART_LIST("......B......", ".....BBB.....", "BB...BBB...BB", ".BBBB.B.BBBB.", "...BBBBBBB...",
                                   ".............")));

    c = newCreature("condor", 0); // a broad flat plank of a bird, the pale bands under its wings showing
    c->ramps['B'] = &fur_raven;
    c->ramps['W'] = &fur_condorBand;
    art_setFrame("condor", "up",
                 art_rows(ART_LIST("..........B..........", "BBBBBBWWWBBBWWWBBBBBB", ".BBBBWWWBBBBBWWWBBBB.",
                                   "........BBBBB........", ".........BBB.........")));
    art_setFrame("condor", "down",
                 art_rows(ART_LIST("..........B..........", "....BBWWWBBBWWWBB....", "..BBBWWBBBBBBBWWBBB..",
                                   "BBB.....BBBBB.....BBB", ".........BBB.........")));

    c = newCreature("dog", 9);
    c->fit = 0.5;
    c->ramps['D'] = &fur_dog;
    c->ramps['T'] = &fur_dog;
    c->ramps['E'] = &fur_ear;
    c->ramps['C'] = &fur_cream;
    c->ramps['s'] = &fur_dog;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";

    c = newCreature("walker", 6);
    c->ramps['H'] = &fur_hat;
    c->ramps['K'] = &fur_skin;
    c->ramps['S'] = &fur_scarf;
    c->ramps['C'] = &fur_cloak;
    c->ramps['P'] = &fur_pack;
    c->ramps['L'] = &fur_sock;
    c->ramps['b'] = &fur_pack;
    c->ramps['R'] = &fur_hair;
    c->flat['e'] = "3a2a30";
}

// framePast steps over one packed frame (layout in tools/sprites3d.py's pack), so copies can find what they copy.
static const unsigned char *framePast(const unsigned char *b) {
    if (b[0] != 0) {
        return b + 5;
    }
    int px = b[3] * b[4];
    for (b += 5; px > 0; b++) {
        px -= (b[0] & 15) + 1;
    }
    return b;
}

// unpackFrame lays frame i's letters onto an emptied canvas; a copy or mirror reads the frame it names, at its own
// spot.
static void unpackFrame(const artTurns *t, const unsigned char *const *at, int i, char *grid, size_t pitch) {
    const unsigned char *b = at[i];
    int x0 = b[1], y0 = b[2];
    bool flip = b[0] == 2;
    if (b[0] != 0) {
        x0 = b[3];
        y0 = b[4];
        b = at[b[1] | b[2] << 8];
    }
    int w = b[3], h = b[4];
    b += 5;
    for (int j = 0; j < w * h; b++) {
        int v = b[0] >> 4;
        for (int m = (b[0] & 15) + 1; m > 0; m--, j++) {
            if (v != 0) {
                int x = flip ? w - 1 - j % w : j % w;
                grid[(size_t)(y0 + j / w) * pitch + (size_t)(x0 + x)] = t->letters[v - 1];
            }
        }
    }
}

// fitShadow sizes a shadow to the body's width: a fox facing you sits on a narrow one, side-on on a long one.
static void fitShadow(ArtSprite *s, double share) {
    int x0 = INT_MAX, x1 = INT_MIN;
    for (int y = 0; y < rect_dy(s->Img->rect); y++) {
        for (int x = 0; x < rect_dx(s->Img->rect); x++) {
            if (image_at(s->Img, x, y).a != 0) {
                x0 = imin(x0, x);
                x1 = imax(x1, x);
            }
        }
    }
    if (x0 > x1) {
        return;
    }
    // never under about half the side-on width, and as deep as ever: head-on its body reaches toward the camera
    s->ShadowRX = imax(s->ShadowRX / 2 + 1, (int)lround((x1 - x0 + 1) * share));
    s->ShadowOX = (x0 + x1) / 2 - s->AX + 1;
}

// shadeTurned shades every pose and turn of the modelled creatures; rows under the ground line lift the anchor.
static void shadeTurned(void) {
    for (int k = 0; k < NTURNED; k++) {
        const artTurns *t = turned[k].t;
        const creature *c = findCreature(turned[k].name);
        if (t->rows > ART_MAXROWS) {
            abort(); // a model's canvas outgrew ArtRows: raise ART_MAXROWS
        }
        turnedSprites[k] = xcalloc((size_t)t->nposes * art_Turns, sizeof(ArtSprite *));
        size_t pitch = (size_t)t->cols + 1;
        char *grid = xcalloc((size_t)t->rows * pitch, 1);
        ArtRows rows = {{0}, t->rows};
        for (int y = 0; y < t->rows; y++) {
            rows.r[y] = grid + (size_t)y * pitch;
        }
        int n = t->nposes * art_Turns;
        const unsigned char **at = xcalloc((size_t)n, sizeof *at);
        const unsigned char *b = t->packed;
        for (int i = 0; i < n; i++) {
            at[i] = b;
            b = framePast(b);
        }
        for (int i = 0; i < n; i++) {
            for (int y = 0; y < t->rows; y++) {
                memset(grid + (size_t)y * pitch, '.', (size_t)t->cols);
            }
            unpackFrame(t, at, i, grid, pitch);
            turnedSprites[k][i] = shadeRegions(&rows, c);
            turnedSprites[k][i]->AY -= t->below;
            if (c->fit > 0) {
                fitShadow(turnedSprites[k][i], c->fit);
            }
        }
        free((void *)at);
        free(grid);
    }
}

void art_initCreatures(void) {
    defineCreatures();
    creature none = {0};
    ArtRows empty = {{0}, 0};
    nobody = shadeRegions(&empty, &none);
    for (int i = 0; i < ncreatures; i++) {
        creature *c = &creatures[i];
        for (int j = 0; j < c->nframes; j++) {
            c->frames[j].sprite = shadeRegions(&c->frames[j].rows, c);
        }
    }
    shadeTurned();
}

bool art_HasPose(const char *name, const char *pose) {
    for (int k = 0; k < NTURNED; k++) {
        for (int p = 0; strcmp(turned[k].name, name) == 0 && p < turned[k].t->nposes; p++) {
            if (strcmp(turned[k].t->poses[p], pose) == 0) {
                return true;
            }
        }
    }
    return false;
}

ArtSprite *art_Turned(const char *name, const char *pose, int turn) {
    art_init();
    for (int k = 0; k < NTURNED; k++) {
        if (strcmp(turned[k].name, name) != 0) {
            continue;
        }
        for (int p = 0; p < turned[k].t->nposes; p++) {
            if (strcmp(turned[k].t->poses[p], pose) == 0) {
                return turnedSprites[k][p * art_Turns + art_posmod(turn, art_Turns)];
            }
        }
    }
    return art_Creature(name, pose);
}

ArtSprite *art_Walker(int pose, int turn) {
    art_init();
    return turnedSprites[0][imax(0, imin(art_WalkerPoses - 1, pose)) * art_Turns + art_posmod(turn, art_Turns)];
}

int art_creatureFrameCount(void) {
    art_init();
    int n = 0;
    for (int i = 0; i < ncreatures; i++) {
        n += creatures[i].nframes;
    }
    return n;
}

// Go builds frames lazily into a sync.Map; building them all in art_init leaves lookups read-only and lock-free.
ArtSprite *art_Creature(const char *name, const char *frame) {
    art_init();
    creature *c = findCreature(name);
    if (!c) {
        return nobody;
    }
    creatureFrame *f = findFrame(c, frame);
    if (!f) {
        // Go takes a random map entry for an unknown frame; the first defined one is as good and deterministic.
        f = &c->frames[0];
    }
    return f->sprite;
}
