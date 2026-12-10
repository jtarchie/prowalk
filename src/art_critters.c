// Port of go/art/critters.go: hand-drawn region maps, each region lit along its own ramp from the shared sun.
#include "art_internal.h"

#include <math.h>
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

static const char *const foxBody[] = {
    "...................s....s.",  "..................sFs..sFs",  "..................sFFFFFFs",
    ".................FFFFFFFFF",  ".................FFFeFFFFCC", "...TT...........FFFFFFCCCCn",
    "..TTTT..........FFFFFCCCC..", ".TTTTTT..FFFFFFFFFFFCCCC...", ".TTTTTTTFFFFFFFFFFFFCCC....",
    "CTTTTTFFFFFFFFFFFFFFCC.....", "CCTTTFFFFFFFFFFFFFFFC......", ".CC..FFFFFFFFFFFFFFF.......",
    "......ss..ss...ss.ss.......", "......ss..ss...ss.ss.......", "......ss...ss..ss..ss......"};
static const char *const dogBody[] = {"...............EE.....", "..............EDDDD...", "..............DDDeDD..",
                                      "..............DDDDDDn.", "..TT..........DDDCC...", ".TT...........DDCC....",
                                      ".T..DDDDDDDDDDDDCC....", "..DDDDDDDDDDDDDDC.....", "..DDDDDDDDDDDDDD......",
                                      "...DDDDDDDDDDDD.......", "...DD.DD....DD.DD.....", "...DD.DD....DD.DD.....",
                                      "...DD.DD....DD.DD.....", "...ss.ss....ss.ss....."};
static const char *const dogSniff[] = {"......................", "......................", "......................",
                                       "......................", "..TT..................", ".TT...................",
                                       ".T..DDDDDDDDDDDE......", "..DDDDDDDDDDDDDEDD....", "..DDDDDDDDDDDDDDDeD...",
                                       "...DDDDDDDDDDDDCDDDn..", "...DD.DD....DD.DD.....", "...DD.DD....DD.DD.....",
                                       "...DD.DD....DD.DD.....", "...ss.ss....ss.ss....."};
static const char *const dogSit[] = {"......................", "............EE........", "...........EDDDD......",
                                     "..........DDDDeDD.....", "..........DDDDDDDn....", "..........DDDDCC......",
                                     ".........DDDDDCC......", "........DDDDDDCC......", "..T....DDDDDDDCC......",
                                     "..TT...DDDDDDDCC......", "...TTDDDDDDDDD.CC.....", ".....DDDDDDDDs.ss.....",
                                     ".....ssss.....ss......"};
static const Color fur_marmot_[] = {ART_RGB(0x5a4038), ART_RGB(0x86644a), ART_RGB(0xae8a5e), ART_RGB(0xcaa878)};
static const ArtRamp fur_marmot = ART_RAMP_OF(fur_marmot_);

static const char *const goatBody[] = {"...............H..H...", "...............HH.HH..", "................GGGG..",
                                       "...............EGGeG..", "................GGGGCn", "................GGGCC.",
                                       "...............GGGGb..", "..TGGGGGGGGGGGGGGG.b..", ".TGGGGGGGGGGGGGGGG....",
                                       "..GGGGGGGGGGGGGGGG....", "..GGGGGGGGGGGGGGG.....", "...GGCCCCCCCCCGG......",
                                       "...GG.GG....GG.GG.....", "...GG.GG....GG.GG.....", "...ss.ss....ss.ss....."};
static const char *const marmotUp[] = {"....MMMM...", "...MMMeMn..", "...MMMMCC..", "....MMCC...",
                                       "...MMMCCC..", "..MMMMCCCp.", "..MMMMCCC..", "..MMMMCCC..",
                                       "..MMMMMCC..", ".MMMMMMMM..", "TMMMMMMMMM.", "TT.ss..ss.."};
static const char *const heronBody[] = {".......KK....", "......WWWW...", "......WWeWYYY", "......WWW....",
                                        ".......WW....", ".......WW....", "......WW.....", "......WW.....",
                                        ".....WWWW....", "...WWWWWWW...", "..WWWBBWWWW..", ".WWBBBBBWWW..",
                                        ".KBBBBBBWW...", "KK.BBBWW.....", "......L.L....", "......L.L....",
                                        "......L.L....", "......L.L....", "......L.L...."};
static const char *const squirrelSit[] = {".TTT........", "TTTTT...QQ..", "TTTTT..QQeQ.", "TTTT...QQQQn",
                                          ".TTT..QQQC..", ".TTT.QQQQCp.", "..TTQQQQQC..", "..TQQQQQQC..",
                                          "...QQQQQQ...", "...ss..ss..."};
static const char *const dogLie[] = {"......................", "......................", "........DDDDDDD.......",
                                     "......DDDDDDDDDDD.....", ".....DDDDDDDDDDDDDEE..", "....DDDDDDDDDDDDDDEDD.",
                                     "...TDDDDDDDDDDDDDDDDDn", "...TTDDDDDDDDDDDDDCCs.", "....TTTTCCCCCCCCCCss.."};
static const char *const deerBody[] = {
    "................A...A....", "................AA.AA....", ".................AAA.....", "...............EDDDE.....",
    "................DDDD.....", "................DDeDD....", "................DDDDDCn..", "...............DDDDCC....",
    "...............DDDD......", "...DDDDDDDDDDDDDDDD......", "..WDDDDDDDDDDDDDDDD......", "..WDDDDDDDDDDDDDDD.......",
    "...DDDDDDDDDDDDDDD.......", "....DDCCCCCCCCDDD........", "....DD.DD....DD.DD.......", "....DD.DD....DD.DD.......",
    "....DD.DD....DD.DD.......", "....ss.ss....ss.ss......."};
static const char *const rabbitBody[] = {"..........RR.",   ".........RPR.",   ".........RPRR",   ".........RRPR",
                                         "........RRRRR",   ".......RRRRRRR",  "..RRRRRRRRReRRn", ".RRRRRRRRRRRRR.",
                                         "CRRRRRRRRRRRR..", "CRRRRRRRRRRR...", ".RRRRRRRCCR....", "..RR.....RR...."};
static const char *const duckBody[] = {".........GGG...", "........GGGGG..", "........GGeGGYY",
                                       "........GGGGG..", ".........WWW...", "BB......BBBB...",
                                       "BBWWWWWWBBBBB..", ".WWWWWWWWWWBB..", "..WWWWWWWWWW..."};
static const char *const walkerSide[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", ".....KKKK.....", ".....KKKeK....",
    ".....KKKK.....", "....SSSSSS....", "...PCCCCSS....", "..PPCCCCCC....", "..PPCCCCCCC...", "..PPCCCCCCC...",
    "...PCCCCCCK...", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};
static const char *const walkerFront[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", ".....KKKK.....", ".....eKKe.....",
    ".....KKKK.....", "....SSSSSS....", "...CCCSSCCC...", "..CCCCSCCCCC..", "..CCCCCCCCCC..", "..KCCCCCCCCK..",
    "...CCCCCCCC...", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};
static const char *const walkerBack[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", ".....RRRR.....", ".....RRRR.....",
    ".....KKKK.....", "....SSSSSS....", "...CPPPPPPC...", "..CCPPPPPPCC..", "..CCPPPPPPCC..", "..KCPPPPPPCK..",
    "...CCPPPPCC...", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};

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
} creature;

static creature creatures[16];
static int ncreatures;
static ArtSprite *nobody;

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

ArtRows art_append(ArtRows a, const char *const *more, int n) {
    if (a.n + n > ART_MAXROWS) {
        abort();
    }
    for (int i = 0; i < n; i++) {
        a.r[a.n++] = more[i];
    }
    return a;
}

ArtRows art_with(ArtRows body, const char *const *legs, int n) {
    body.n -= n;
    return art_append(body, legs, n);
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

ArtRows art_getFrame(const char *name, const char *frame) {
    creature *c = findCreature(name);
    creatureFrame *f = c ? findFrame(c, frame) : NULL;
    if (!f) {
        abort();
    }
    return f->rows;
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
            Color col = art_Ramp_Pick(r, v, x, y, 0.25);
            // soft outline: only where the silhouette meets empty space below or right
            if (region(rows, x, y + 1) == '.' || region(rows, x + 1, y) == '.') {
                col = r->data[0];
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
    creature *c = newCreature("fox", 11);
    c->ramps['F'] = &fur_fox;
    c->ramps['T'] = &fur_fox;
    c->ramps['C'] = &fur_cream;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    ArtRows fox = ART_ROWS(foxBody);
    art_setFrame("fox", "idle", fox);
    art_setFrame("fox", "walkA",
                 art_with(fox, ART_LIST(".....ss....ss..ss....ss....", ".....ss....ss..ss....ss....",
                                        "....ss.....ss.ss.....ss....")));
    art_setFrame("fox", "walkB",
                 art_with(fox, ART_LIST(".......ss.ss.....ss.ss.....", ".......ss.ss.....ss.ss.....",
                                        ".......ss.ss.....ss.ss.....")));

    c = newCreature("deer", 12);
    c->ramps['D'] = &fur_deer;
    c->ramps['A'] = &fur_antler;
    c->ramps['C'] = &fur_cream;
    c->ramps['W'] = &fur_cream;
    c->ramps['E'] = &fur_deer;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    ArtRows deer = ART_ROWS(deerBody);
    art_setFrame("deer", "idle", deer);
    art_setFrame("deer", "walkA",
                 art_with(deer, ART_LIST("...DD...DD..DD...DD......", "..DD.....DD.DD....DD.....",
                                         "..ss......ss.ss.....ss...")));
    art_setFrame("deer", "walkB",
                 art_with(deer, ART_LIST(".....DDDD......DDDD......", ".....DD.DD.....DD.DD.....",
                                         ".....ss.ss.....ss.ss.....")));

    c = newCreature("rabbit", 6);
    c->ramps['R'] = &fur_rabbit;
    c->ramps['P'] = &fur_pink;
    c->ramps['C'] = &fur_cream;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "c47a82";
    ArtRows rabbit = ART_ROWS(rabbitBody);
    art_setFrame("rabbit", "idle", rabbit);
    art_setFrame(
        "rabbit", "hop",
        art_append(art_with(rabbit, ART_LIST(".RR.......RR...")), ART_LIST("...............", "...............")));

    c = newCreature("hare", 6); // the rabbit in its winter coat
    c->ramps['R'] = &fur_cream;
    c->ramps['P'] = &fur_pink;
    c->ramps['C'] = &fur_duckW;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "c47a82";
    art_setFrame("hare", "idle", rabbit);
    art_setFrame("hare", "hop", art_getFrame("rabbit", "hop"));

    c = newCreature("goat", 10);
    c->ramps['G'] = &fur_cream;
    c->ramps['T'] = &fur_cream;
    c->ramps['C'] = &fur_rabbit;
    c->ramps['E'] = &fur_rabbit;
    c->ramps['b'] = &fur_rabbit;
    c->ramps['H'] = &fur_antler;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    ArtRows goat = ART_ROWS(goatBody);
    art_setFrame("goat", "idle", goat);
    art_setFrame(
        "goat", "walkA",
        art_with(goat, ART_LIST("..GG...GG..GG...GG....", ".GG.....GG.GG....GG...", ".ss......ss.ss....ss..")));
    art_setFrame(
        "goat", "walkB",
        art_with(goat, ART_LIST("....GGGG.....GGGG.....", "....GG.GG....GG.GG....", "....ss.ss....ss.ss....")));

    c = newCreature("marmot", 5);
    c->ramps['M'] = &fur_marmot;
    c->ramps['T'] = &fur_marmot;
    c->ramps['C'] = &fur_cream;
    c->ramps['p'] = &fur_sock;
    c->ramps['s'] = &fur_sock;
    c->ramps['d'] = &art_Dirt;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    c->flat['h'] = "2a1e26";
    art_setFrame("marmot", "idle", ART_ROWS(marmotUp));
    art_setFrame("marmot", "burrow", art_rows(ART_LIST("..ddddd..", ".ddhhhdd.", "ddhhhhhdd")));

    c = newCreature("heron", 0);
    c->ramps['W'] = &fur_duckW;
    c->ramps['B'] = &fur_bird;
    c->ramps['K'] = &fur_bird;
    c->ramps['Y'] = &fur_bill;
    c->ramps['L'] = &fur_bill;
    c->flat['e'] = "1a1a20";
    ArtRows heron = ART_ROWS(heronBody);
    art_setFrame("heron", "idle", heron);
    art_setFrame(
        "heron", "step",
        art_with(heron, ART_LIST("......L.L....", "......L..L...", "......L...L..", "......L......", "......L......")));

    c = newCreature("squirrel", 5);
    c->ramps['Q'] = &fur_fox;
    c->ramps['T'] = &fur_fox;
    c->ramps['C'] = &fur_cream;
    c->ramps['p'] = &fur_sock;
    c->ramps['s'] = &fur_sock;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    art_setFrame("squirrel", "idle", ART_ROWS(squirrelSit));
    art_setFrame("squirrel", "run",
                 art_rows(ART_LIST("TTT.......QQ..", "TTTT.....QQeQ.", ".TTTT....QQQQn", "..TTQQQQQQQC..",
                                   "...QQQQQQQQ...", "...QQCCCCQQ...", "..ss......ss..")));

    c = newCreature("duck", 0);
    c->ramps['G'] = &fur_duckG;
    c->ramps['B'] = &fur_duckB;
    c->ramps['W'] = &fur_duckW;
    c->ramps['Y'] = &fur_bill;
    c->flat['e'] = "1a1a20";
    art_setFrame("duck", "idle", ART_ROWS(duckBody));

    c = newCreature("bird", 0);
    c->ramps['B'] = &fur_bird;
    c->ramps['R'] = &fur_breast;
    art_setFrame("bird", "up",
                 art_rows(ART_LIST("BB.......BB", ".BBB...BBB.", "...BBRBB...", "....BBB....", ".....B.....")));
    art_setFrame("bird", "down",
                 art_rows(ART_LIST("...........", "....BRB....", "..BBBBBBB..", ".BB.....BB.", "BB.......BB")));

    c = newCreature("dog", 9);
    c->ramps['D'] = &fur_dog;
    c->ramps['T'] = &fur_dog;
    c->ramps['E'] = &fur_ear;
    c->ramps['C'] = &fur_cream;
    c->ramps['s'] = &fur_dog;
    c->flat['e'] = "2a1e26";
    c->flat['n'] = "2a1e26";
    ArtRows dog = ART_ROWS(dogBody);
    art_setFrame("dog", "idle", dog);
    ArtRows wag = art_rows(ART_LIST(dogBody[0], dogBody[1], dogBody[2], "TT............DDDDDDn.",
                                    ".TT...........DDDCC...", "..TT..........DDCC....", "...TDDDDDDDDDDDDCC...."));
    art_setFrame("dog", "wag", art_append(wag, dogBody + 7, ART_N(dogBody) - 7));
    art_setFrame("dog", "walkA",
                 art_with(dog, ART_LIST("...DD..DD...DD..DD....", "..DD....DD.DD....DD...", "..DD.....DDDD.....DD..",
                                        "..ss......ssss.....ss.")));
    art_setFrame("dog", "walkB",
                 art_with(dog, ART_LIST("....DDDD.....DDDD.....", "....DDDD.....DDDD.....", "....DD.DD....DD.DD....",
                                        "....ss.ss....ss.ss....")));
    art_setFrame("dog", "sniff", ART_ROWS(dogSniff));
    art_setFrame("dog", "sit", ART_ROWS(dogSit));
    art_setFrame("dog", "lie", ART_ROWS(dogLie));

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
    ArtRows front = ART_ROWS(walkerFront), back = ART_ROWS(walkerBack), side = ART_ROWS(walkerSide);
    art_setFrame("walker", "front", front);
    art_setFrame("walker", "frontA", art_with(front, ART_LIST(".....bb.LL....", "........bb....")));
    art_setFrame("walker", "frontB", art_with(front, ART_LIST(".....LL.bb....", ".....bb.......")));
    art_setFrame("walker", "back", back);
    art_setFrame("walker", "sit", art_append(art_rows(walkerSide, 14), ART_LIST("....CLLLLL....", "....bb...bb...")));
    art_setFrame("walker", "backA", art_with(back, ART_LIST(".....bb.LL....", "........bb....")));
    art_setFrame("walker", "backB", art_with(back, ART_LIST(".....LL.bb....", ".....bb.......")));
    art_setFrame("walker", "side", side);
    art_setFrame("walker", "walkA", art_with(side, ART_LIST("....LL...LL...", "...LL.....LL..", "...bb.....bb..")));
    art_setFrame("walker", "walkB", art_with(side, ART_LIST("......LLL.....", "......LL......", "......bb......")));
}

void art_initCreatures(void) {
    defineCreatures();
    art_viewsInit();
    creature none = {0};
    ArtRows empty = {{0}, 0};
    nobody = shadeRegions(&empty, &none);
    for (int i = 0; i < ncreatures; i++) {
        creature *c = &creatures[i];
        for (int j = 0; j < c->nframes; j++) {
            c->frames[j].sprite = shadeRegions(&c->frames[j].rows, c);
        }
    }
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
