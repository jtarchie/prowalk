// Port of go/art/views.go: eight-way walker and dog frames, climbing, swimming, and the props that light the night.
#include "art_internal.h"

#include <math.h>
#include <string.h>

static const char *const front3[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", ".....KKKK.....", ".....KeKe.....",
    ".....KKKK.....", "....SSSSSS....", "...PCCCSSCC...", "..PPCCCCSCCC..", "..PPCCCCCCCC..", "..PPCCCCCCCK..",
    "...PCCCCCCC...", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};
static const char *const back3[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", ".....RRRK.....", ".....RRRK.....",
    ".....KKKK.....", "....SSSSSS....", "...PPPPPCCC...", "..PPPPPPCCCC..", "..PPPPPPCCCC..", "..PPPPPPCCCK..",
    "...PPPPCCCC...", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};
static const char *const climb[] = {
    ".....HHHH.....", "....HHHHHH....", "...HHHHHHHH...", "HHHHHHHHHHHHHH", "..K..RRRR..K..", "..C..RRRR..C..",
    "..C..KKKK..C..", "..CCSSSSSSCC..", "...CPPPPPPC...", "....PPPPPP....", "....PPPPPP....", "....PPPPPP....",
    "....CPPPPC....", "....CCCCCC....", ".....LL.LL....", ".....LL.LL....", ".....bb.bb...."};
static const char *const side[] = {"..............EE......", ".............EDDDD....", ".............DDDeDD...",
                                   "....T........DDDDDDn..", "...TT........DDDCC....", "...T..DDDDDDDDDCC.....",
                                   "....DDDDDDDDDDDCC.....", "....DDDDDDDDDDDD......", ".....DDDDDDDDDD.......",
                                   ".....DD.DD..DD.DD.....", ".....DD.DD..DD.DD.....", ".....ss.ss..ss.ss....."};
static const char *const dogFront[] = {"....E....E....", "....EDDDDE....", "....DDDDDD....", "....DeDDeD....",
                                       "....DDCCDD....", ".....CnnC.....", "....DDCCDD....", "...DDDCCDDD...",
                                       "...DDDDDDDD...", "...DDDDDDDD...", "....DD..DD....", "....DD..DD....",
                                       "....ss..ss...."};
static const char *const dogBack[] = {"....E....E....", "....EDDDDE....", ".....DDDD.....", "....DDDDDD..T.",
                                      "...DDDDDDDD.T.", "...DDDDDDDDTT.", "..DDDDDDDDDD..", "..DDDDDDDDDD..",
                                      "..DDDDCCDDDD..", "...DD....DD...", "...DD....DD...", "...ss....ss..."};
static const char *const dogFront3[] = {"...........E..E...", "..........EDDDDE..", "..........DDeDeD..",
                                        "..TT......DDDCCD..", "...T.....DDDCnC...", "....DDDDDDDDCC....",
                                        "...DDDDDDDDDCC....", "...DDDDDDDDDD.....", "....DDDDDDDDD.....",
                                        "....DD.DD..DD.DD..", "....DD.DD..DD.DD..", "....ss.ss..ss.ss.."};
static const char *const dogBack3[] = {"............EE....", "...........EDDD...", "...........DDDD...",
                                       "..TT......DDDDD...", "...TT....DDDD.....", "....TDDDDDDDD.....",
                                       "...DDDDDDDDDD.....", "...DDDDDDDDD......", "...DDDDDDDD.......",
                                       "...DD.DD.DD.DD....", "...DD.DD.DD.DD....", "...ss.ss.ss.ss...."};

static const char dots[] = "................................";

// walking toward or away from the camera: the body dips a pixel on each stride and the arms swing, or it slides
static ArtRows bob(ArtRows rows) {
    ArtRows out = {{0}, 0};
    out.r[out.n++] = dots + (sizeof dots - 1 - strlen(rows.r[0]));
    out = art_append(out, rows.r, 14);
    return art_append(out, rows.r + 15, rows.n - 15);
}

static ArtRows swing(ArtRows rows, const char *a, const char *b, const char *c) {
    rows.r[10] = a;
    rows.r[11] = b;
    rows.r[12] = c;
    return rows;
}

// shaking off water: fur flicks up along the back, first at one spot then the next, and the ears fly
static ArtRows shake(const char *ears, const char *tufts) {
    ArtRows out = ART_ROWS(side);
    out.r[0] = ears;
    out.r[4] = tufts;
    return out;
}

void art_viewsInit(void) {
    ArtRows climbA = ART_ROWS(climb);
    climbA.r[4] = "..K..RRRR.....";
    climbA.r[5] = "..C..RRRR.....";
    climbA.r[6] = "..C..KKKK..K..";
    climbA = art_with(climbA, ART_LIST(".....LL.LL....", ".....bb.LL....", "........bb...."));
    ArtRows f3 = ART_ROWS(front3), b3 = ART_ROWS(back3);
    art_setFrame("walker", "front3", f3);
    art_setFrame("walker", "back3", b3);
    art_setFrame("walker", "climb", ART_ROWS(climb));
    art_setFrame("walker", "climbA", climbA);
    art_setFrame("walker", "front3A", art_with(f3, ART_LIST("....LL..LL....", "....LL...LL...", "...bb....bb...")));
    art_setFrame("walker", "front3B", art_with(f3, ART_LIST("......LLL.....", "......LL......", "......bb......")));
    art_setFrame("walker", "back3A", art_with(b3, ART_LIST("....LL..LL....", "....LL...LL...", "...bb....bb...")));
    art_setFrame("walker", "back3B", art_with(b3, ART_LIST("......LLL.....", "......LL......", "......bb......")));

    art_setFrame("walker", "frontA",
                 bob(swing(art_getFrame("walker", "frontA"), "..KCCCCCCCCC..", "..CCCCCCCCCC..", "...CCCCCCCCK..")));
    art_setFrame("walker", "frontB",
                 bob(swing(art_getFrame("walker", "frontB"), "..CCCCCCCCCK..", "..CCCCCCCCCC..", "..KCCCCCCCC...")));
    art_setFrame("walker", "backA",
                 bob(swing(art_getFrame("walker", "backA"), "..KCPPPPPPCC..", "..CCPPPPPPCC..", "...CCPPPPCCK..")));
    art_setFrame("walker", "backB",
                 bob(swing(art_getFrame("walker", "backB"), "..CCPPPPPPCK..", "..CCPPPPPPCC..", "..KCCPPPPCC...")));

    // the side view, sized like the others (22 px long and leggy read as a deer), on the shared 22-wide canvas
    ArtRows sd = ART_ROWS(side);
    art_setFrame("dog", "idle", sd);
    art_setFrame("dog", "walkA",
                 art_with(sd, ART_LIST("....DD..DD..DD..DD....", "...DD....DDDD....DD...", "...ss.....ssss....ss..")));
    art_setFrame("dog", "walkB",
                 art_with(sd, ART_LIST("......DDDD...DDDD.....", "......DD.DD..DD.DD....", "......ss.ss..ss.ss....")));
    art_setFrame("dog", "shakeA", shake("............E.EE......", "...TT.D.D.D..DDDCC...."));
    art_setFrame("dog", "shakeB", shake("..............EE.E....", "..TT...D.D.D.DDDCC...."));
    ArtRows wag = art_rows(ART_LIST(side[0], side[1], side[2], "..TT.........DDDDDDn..", "...TT........DDDCC....",
                                    "....T.DDDDDDDDDCC....."));
    art_setFrame("dog", "wag", art_append(wag, side + 6, ART_N(side) - 6));
    art_setFrame("dog", "sniff",
                 art_rows(ART_LIST("......................", "......................", "......................",
                                   "....T.................", "...TT.................", "...T..DDDDDDDDDE......",
                                   "....DDDDDDDDDDDEDD....", "....DDDDDDDDDDDDDeD...", ".....DDDDDDDDDDCDDDn..",
                                   ".....DD.DD..DD.DD.....", ".....DD.DD..DD.DD.....", ".....ss.ss..ss.ss.....")));
    ArtRows df = ART_ROWS(dogFront), db = ART_ROWS(dogBack), df3 = ART_ROWS(dogFront3), db3 = ART_ROWS(dogBack3);
    art_setFrame("dog", "front", df);
    art_setFrame("dog", "back", db);
    art_setFrame("dog", "front3", df3);
    art_setFrame("dog", "back3", db3);
    art_setFrame("dog", "frontA", art_with(df, ART_LIST("....DD..DD....", "....ss..DD....", "........ss....")));
    art_setFrame("dog", "frontB", art_with(df, ART_LIST("....DD..DD....", "....DD..ss....", "....ss........")));
    art_setFrame("dog", "backA", art_with(db, ART_LIST("...DD....DD...", "...ss....DD...", ".........ss...")));
    art_setFrame("dog", "backB", art_with(db, ART_LIST("...DD....DD...", "...DD....ss...", "...ss.........")));
    art_setFrame("dog", "front3A",
                 art_with(df3, ART_LIST("...DD..DD..DD..DD.", "...ss...DD.ss..DD.", "........ss.....ss.")));
    art_setFrame("dog", "back3A",
                 art_with(db3, ART_LIST("..DD..DD..DD..DD..", "..ss...DD.ss..DD..", ".......ss.....ss..")));
    art_setFrame("dog", "front3B",
                 art_with(df3, ART_LIST("....DD..DD..DD..DD", "....DD..ss..DD..ss", "....ss......ss....")));
    art_setFrame("dog", "back3B",
                 art_with(db3, ART_LIST("...DD..DD..DD..DD.", "...DD..ss..DD..ss.", "...ss......ss.....")));
    // swimming: head and a line of back above the water, tail as a rudder
    art_setFrame("dog", "swim",
                 art_rows(ART_LIST("..............EE....", ".............EDDDD..", ".............DDDeDD.",
                                   "..TT.........DDDDDDn", "...TTDDDDDDDDDDDCC..")));
    art_setFrame("dog", "swimB",
                 art_rows(ART_LIST("..............EE....", ".............EDDDD..", ".............DDDeDD.",
                                   "...TT........DDDDDDn", "....TDDDDDDDDDDDCC..")));
}

ArtSprite *art_Ladder(int h) {
    ArtSprite *s = art_newSprite(9, h, 4, h - 1);
    for (int y = 0; y < h; y++) {
        art_Sprite_set(s, 1, y, art_Bark.data[3]);
        art_Sprite_set(s, 2, y, art_Bark.data[1]);
        art_Sprite_set(s, 6, y, art_Bark.data[3]);
        art_Sprite_set(s, 7, y, art_Bark.data[1]);
        if (y % 4 == 1) {
            for (int x = 3; x <= 5; x++) {
                art_Sprite_set(s, x, y, art_Bark.data[4]);
                art_Sprite_set(s, x, y + 1, art_Bark.data[1]);
            }
        }
    }
    s->ShadowRX = 4;
    s->ShadowRY = 1;
    s->ShadowOX = 1;
    return s;
}

ArtSprite *art_LanternPost(bool lit) {
    ArtSprite *s = art_newSprite(11, 24, 3, 23);
    for (int y = 3; y < 24; y++) {
        art_Sprite_set(s, 2, y, art_Bark.data[3]);
        art_Sprite_set(s, 3, y, art_Bark.data[1]);
    }
    for (int x = 2; x <= 8; x++) {
        art_Sprite_set(s, x, 2, art_Bark.data[3]);
        art_Sprite_set(s, x, 3, art_Bark.data[1]);
    }
    art_Sprite_set(s, 8, 4, art_Bark.data[0]);
    Color glass = art_Stone.data[2], core = art_Stone.data[3];
    if (lit) {
        glass = art_hex("f6c86a");
        core = art_hex("fff0b0");
    }
    for (int y = 6; y <= 10; y++) {
        for (int x = 6; x <= 10; x++) {
            Color c = glass;
            if (x == 6 || x == 10 || y == 6 || y == 10) {
                c = art_Bark.data[0];
            }
            art_Sprite_set(s, x, y, c);
        }
    }
    art_Sprite_set(s, 8, 5, art_Bark.data[0]);
    art_Sprite_set(s, 8, 8, core);
    art_Sprite_set(s, 7, 8, core);
    s->ShadowRX = 3;
    s->ShadowRY = 1;
    s->ShadowOX = 1;
    return s;
}

const Point art_LanternGlow = {5, -15};

static const char *const flames[3][6] = {
    {"...o...", "..oy...", "..yyo..", ".oyWyo.", ".oyWyo.", "..oyo.."},
    {"....o..", "...yo..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
    {".......", "..o.o..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
};

// flame paints flame shape f with its top-left at (x0,y0).
static void flame(ArtSprite *s, int f, int x0, int y0) {
    const Color o = art_hex("dc6a3a"), yl = art_hex("f6c86a"), wh = art_hex("fff0b0");
    for (int y = 0; y < 6; y++) {
        const char *row = flames[f % 3][y];
        for (int x = 0; row[x] != '\0'; x++) {
            switch (row[x]) {
            case 'o':
                art_Sprite_set(s, x0 + x, y0 + y, o);
                break;
            case 'y':
                art_Sprite_set(s, x0 + x, y0 + y, yl);
                break;
            case 'W':
                art_Sprite_set(s, x0 + x, y0 + y, wh);
                break;
            }
        }
    }
}

ArtSprite *art_Torch(int f) {
    ArtSprite *s = art_newSprite(7, 22, 3, 21);
    for (int y = 8; y < 22; y++) {
        art_Sprite_set(s, 3, y, art_Bark.data[2]);
    }
    for (int y = 7; y <= 9; y++) {
        for (int x = 2; x <= 4; x++) {
            art_Sprite_set(s, x, y, art_Bark.data[0]);
        }
    }
    if (f < 0) {
        return s;
    }
    flame(s, f, 0, 1);
    return s;
}

ArtSprite *art_Campfire(int f) {
    ArtSprite *s = art_newSprite(13, 11, 6, 9);
    for (int x = 2; x <= 10; x++) { // two logs crossed
        art_Sprite_set(s, x, 8 - iabs(x - 6) / 3, art_Bark.data[2]);
        art_Sprite_set(s, x, 7 + iabs(x - 6) / 3, art_Bark.data[1]);
    }
    for (int i = 0; i < 8; i++) { // the stone ring, squashed to lie on the ground
        double a = (double)i / 8 * 2 * M_PI;
        int x = 6 + (int)(5.5 * art_cos(a)), y = 8 + (int)(2.2 * art_sin(a));
        art_Sprite_set(s, x, y, art_Stone.data[3]);
        art_Sprite_set(s, x + 1, y, art_Stone.data[1]);
    }
    if (f < 0) {
        art_Sprite_set(s, 6, 7, art_Stone.data[2]);
        return s;
    }
    flame(s, f, 3, 1);
    s->ShadowRX = 0;
    s->ShadowRY = 0;
    s->ShadowOX = 0;
    return s;
}
