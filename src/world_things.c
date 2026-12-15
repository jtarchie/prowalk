#include "world_internal.h"

#include <stdlib.h>
#include <string.h>

bool world_Thing_Eq(const WorldThing *a, const WorldThing *b) {
    return a->Kind == b->Kind && a->Var == b->Var && a->WX == b->WX && a->WY == b->WY && a->Flip == b->Flip &&
           a->Shadow == b->Shadow && a->Autumn == b->Autumn && a->Snowy == b->Snowy;
}

// Cell decides what, if anything, grows in a scatter cell.
WorldThing world_World_Cell(World *w, int cx, int cy) {
    if (!w->cells) {
        w->cells = xcalloc(worldCellMemoN, sizeof *w->cells);
    }
    struct worldCellMemo *m = &w->cells[art_Hash(0, cx, cy) % worldCellMemoN];
    if (!m->ok || m->cx != cx || m->cy != cy) {
        *m = (struct worldCellMemo){cx, cy, true, world_World_CellOn(w, cx, cy, NULL, 0)};
    }
    return m->t;
}

// CellOn is Cell given the trails within 7 px of its thing's spot, which a chunk bake has; NULL finds them.
WorldThing world_World_CellOn(World *w, int cx, int cy, const WorldSeg *segs, int nsegs) {
    uint64_t s = w->Seed;
    uint64_t h = art_Hash(s + 6, cx, cy);
    int wx = cx * world_CellW + (int)(h % world_CellW), wy = cy * world_CellH + (int)((h >> 8) % world_CellH);
    WorldTheme th;
    ArtSample sm = world_World_At(w, wx, wy, &th);
    double r = art_Rand01(s + 5, cx, cy);
    double g = art_FBM(s + 9, (double)wx / 260, (double)wy / 210, 3);
    double f = art_FBM(s + 11, (double)wx / 120, (double)wy / 100, 2);
    double grove = 0.73 - 0.13 * th.Wood;
    WorldThing t = {.Var = h, .WX = wx, .WY = wy, .Shadow = true};
    t.Autumn = th.Autumn + (art_Rand01(s + 12, cx, cy) - 0.5) * 0.6 > 0.5;
    double depth = sm.WaterH - sm.H;
    WorldLandmark l = world_World_Landmark(w, floor_div(wx, world_LmW), floor_div(wy, world_LmH));
    if (hypot((double)wx - l.X, (double)wy - l.Y) < world_Landmark_clearing(&l) ||
        (segs ? world_SegDist(segs, nsegs, (double)wx, (double)wy) : world_World_PathDist(w, (double)wx, (double)wy)) <
            7) {
        return (WorldThing){0}; // keep trails and landmark clearings open
    }
    if ((l.Kind == world_LLighthouse || l.Kind == world_LWreck) && hypot((double)wx - l.FX, (double)wy - l.FY) < 26) {
        return (WorldThing){0}; // and the shore where a lighthouse or a wreck stands
    }
    if (world_World_nearDock(w, (double)wx, (double)wy, 30)) {
        return (WorldThing){0};
    }
    bool even = h % 2 == 0;
    if (depth > 0 && depth < 2.5 && r < 0.12) {
        t.Kind = world_Reeds;
        t.Shadow = false;
    } else if (depth > 3 && r < 0.012) {
        t.Kind = world_Lily;
        t.Shadow = false;
    } else if (depth > 5 && r < 0.016) {
        t.Kind = world_Duck;
        t.Shadow = false;
        t.Flip = even;
    } else if (depth > 0.4 && depth < 2 && r > 0.992) {
        t.Kind = world_Heron;
        t.Shadow = false;
        t.Flip = even;
    } else if (depth > 0 || sm.Kind == art_KIce) {
        // Go's two empty arms merged (snow and ice are exclusive kinds), so water and ice never reach the land cases
    } else if (art_KindRed(sm.Kind)) {
        // red rock: sage and juniper on the sand, little on bare slickrock, hoodoos in clusters, the odd arch
        bool sand = sm.Kind == art_KRedSand;
        if (sand && r > 0.2 && r < 0.23 &&
            (world_World_WaterDepth(w, wx + 12, wy) > 0 || world_World_WaterDepth(w, wx - 12, wy) > 0 ||
             world_World_WaterDepth(w, wx, wy + 12) > 0 || world_World_WaterDepth(w, wx, wy - 12) > 0)) {
            t.Kind = world_Cottonwood;
        } else if (sand && r > 0.143 && r < 0.145) {
            t.Kind = world_Ringtail;
            t.Flip = even;
        } else if (!sand && r > 0.9993 && th.Dry > 0.8) {
            t.Kind = world_Archlet;
        } else if (g > grove - 0.1 && r < (sand ? 0.035 : 0.01)) {
            t.Kind = world_Juniper;
        } else if (r < (sand ? 0.1 : 0.02)) {
            t.Kind = world_Sage;
            t.Shadow = false;
        } else if (r > 0.1 && r < 0.104) {
            t.Kind = world_Boulder;
        } else if (r > 0.104 && r < 0.112 && f > 0.5) {
            t.Kind = world_Hoodoo;
        } else if (r > 0.13 && r < 0.134 && th.High > 0.6) {
            t.Kind = world_Bighorn;
            t.Flip = even;
        } else if (r > 0.134 && r < 0.137) {
            t.Kind = world_Jackrabbit;
            t.Flip = even;
        } else if (r > 0.137 && r < 0.1385) {
            t.Kind = world_Coyote;
            t.Flip = even;
        }
    } else if (sm.Kind == art_KSnow) {
        // under snow only evergreens, the odd stone and hardy animals show
        t.Snowy = true;
        if (g > grove && r < 0.42) {
            t.Kind = world_Conifer;
        } else if (r < 0.012) {
            t.Kind = world_Boulder;
        } else if (r < 0.0135) {
            t.Kind = world_Fox;
            t.Flip = even;
        } else if (r < 0.015) {
            t.Kind = world_Deer;
            t.Flip = even;
        } else if (r < 0.019) {
            t.Kind = world_Hare;
            t.Flip = even;
        }
    } else if (sm.Kind == art_KSand) {
        if (r < 0.01) {
            t.Kind = world_Boulder;
        }
    } else if (th.Wood > 0.6 && g > grove - 0.08 && r > 0.997) {
        t.Kind = world_HollowLog; // the odd fallen trunk in deep woods
        t.Flip = even;
    } else if (g > grove && r < 0.42) {
        t.Kind = world_Broadleaf;
        if (sm.H - sm.Base > 55 || (h >> 20) % 4 == 0) {
            t.Kind = world_Conifer;
        }
    } else if (g > grove - 0.05 && r > 0.99 && (th.Wood > 0.4 || th.Autumn > 0.4)) {
        t.Kind = world_Squirrel; // at the edge of a grove, never out in the open
        t.Flip = even;
    } else if (g > grove - 0.05 && r < 0.1) {
        t.Kind = world_Bush;
    } else if (r < 0.006) {
        t.Kind = world_Broadleaf; // lone tree in the open
    } else if (f > 0.62 && r < 0.06 + 0.26 * (1 - th.Gold)) {
        t.Kind = world_Flowers;
    } else if (r < 0.02) {
        t.Kind = world_Tuft;
    } else if (r < 0.024) {
        t.Kind = world_Boulder;
    } else if (r < 0.0265 && th.Wood > 0.4) {
        t.Kind = world_Deer;
        t.Flip = even;
    } else if (r < 0.029 && sm.Kind == art_KMeadow) {
        t.Kind = world_Rabbit;
        t.Flip = even;
    } else if (r < 0.0292 && th.Wood > 0.25) {
        t.Kind = world_Fox;
        t.Flip = even;
    } else if (r > 0.03 && r < 0.034 && th.High > 0.6) {
        t.Kind = world_Goat;
        t.Flip = even;
    } else if (r > 0.034 && r < 0.038 && th.High > 0.6) {
        t.Kind = world_Marmot;
        t.Flip = even;
    }
    if (th.Dry > 0.25 && !art_KindRed(sm.Kind)) {
        // where red rock fades into green land, its plants come first: no oak or flowers beside a hoodoo
        switch (t.Kind) {
        case world_Broadleaf:
        case world_Conifer:
            t.Kind = world_Juniper;
            break;
        case world_Bush:
        case world_Flowers:
        case world_Tuft:
            t.Kind = world_Sage;
            t.Shadow = false;
            break;
        default:
            break;
        }
    }
    return t;
}

// Frames lists a thing's animation frames; plants have one.
const char *const *world_Thing_Frames(const WorldThing *self, int *n) {
    static const char *const deer[] = {"idle", "idle", "walkA"};
    static const char *const rabbit[] = {"idle", "idle", "idle", "hop"};
    static const char *const plant[] = {""};
    static const char *const marmot[] = {"idle", "burrow"};
    static const char *const heron[] = {"idle", "idle", "step"};
    static const char *const squirrel[] = {"idle", "idle", "run"};
    switch (self->Kind) {
    case world_Deer:
    case world_Fox:
    case world_Goat:
    case world_Bighorn:
    case world_Coyote:
        n[0] = 3;
        return deer;
    case world_Rabbit:
    case world_Hare:
    case world_Jackrabbit:
        n[0] = 4;
        return rabbit;
    case world_Marmot:
        n[0] = 2;
        return marmot;
    case world_Heron:
        n[0] = 3;
        return heron;
    case world_Squirrel:
    case world_Ringtail:
        n[0] = 3;
        return squirrel;
    }
    n[0] = 1;
    return plant;
}

bool world_Thing_SpriteShared(const WorldThing *self) {
    switch (self->Kind) {
    case world_Bench:
    case world_HollowLog:
    case world_Den:
    case world_Wreck:
    case world_Gate:
    case world_Hall:
    case world_Cabin:
    case world_Arch:
    case world_Archlet:
    case world_Bighorn:
    case world_Jackrabbit:
    case world_Coyote:
    case world_Ringtail:
    case world_Boat:
    case world_Deer:
    case world_Rabbit:
    case world_Fox:
    case world_Duck:
    case world_Dog:
    case world_Goat:
    case world_Marmot:
    case world_Heron:
    case world_Squirrel:
    case world_Hare:
        return true;
    }
    return false;
}

// Creature names the creature an animal kind is drawn as, or NULL for everything else.
const char *world_Kind_Creature(WorldKind k) {
    switch (k) {
    case world_Deer:
        return "deer";
    case world_Rabbit:
        return "rabbit";
    case world_Fox:
        return "fox";
    case world_Duck:
        return "duck";
    case world_Goat:
        return "goat";
    case world_Marmot:
        return "marmot";
    case world_Heron:
        return "heron";
    case world_Squirrel:
        return "squirrel";
    case world_Hare:
        return "hare";
    case world_Bighorn:
        return "bighorn";
    case world_Jackrabbit:
        return "jackrabbit";
    case world_Coyote:
        return "coyote";
    case world_Ringtail:
        return "ringtail";
    default:
        return NULL;
    }
}

static ArtSprite *sprite(const WorldThing *t, const char *frame) {
    const char *who = world_Kind_Creature(t->Kind);
    if (who) {
        return art_Turned(who, frame, t->Flip ? art_Turns * 3 / 4 : art_Turns / 4); // live animals are drawn by turn
    }
    ArtRamp leaves = t->Autumn ? art_Autumn : art_Leaf;
    switch (t->Kind) {
    case world_Broadleaf:
        return art_Broadleaf(t->Var, leaves);
    case world_Conifer:
        return art_Conifer(t->Var, t->Snowy); // snow on its boughs, not a rim round every tier
    case world_Bush:
        return art_Bush(t->Var, leaves);
    case world_Juniper:
        return art_Juniper(t->Var);
    case world_Cottonwood:
        return art_Broadleaf(t->Var, t->Autumn ? art_Cottonwood_Gold : art_Cottonwood);
    case world_Sage:
        return art_Sage(t->Var);
    case world_Hoodoo:
        return art_Hoodoo(t->Var);
    case world_OreCart:
        return art_OreCart(t->Var);
    case world_Flowers:
        return art_Flowers(t->Var);
    case world_Tuft:
        return art_Tuft(t->Var, art_Grass, 1);
    case world_Boulder:
        return art_Boulder(t->Var, 3 + (int)((t->Var >> 30) % 4), t->Var % 2 == 0);
    case world_Reeds:
        return art_Reeds(t->Var, 1);
    case world_Lily:
        return art_LilyPad(t->Var);
    case world_GiantOak:
        return art_GiantTree(t->Var, art_Leaf);
    case world_StandingStone:
        return art_StandingStone(t->Var);
    case world_Tower:
        return art_Tower(t->Var);
    case world_Bench:
    case world_HollowLog:
    case world_Den:
    case world_Wreck:
    case world_Gate:
    case world_Hall:
    case world_Cabin:
    case world_Arch:
    case world_Archlet: {
        int turn = 0;
        const char *model = world_Thing_Model(t, &turn); // own statement: argument order is the compiler's choice
        return art_Turned(model, "rest", turn);
    }
    case world_Column:
        return art_Column(t->Var);
    case world_Steam:
        return art_Steam(t->Var);
    case world_Shroom:
        return art_Mushrooms(t->Var);
    case world_Lighthouse:
        return art_Lighthouse(t->Var);
    case world_FruitTree:
        return art_FruitTree(t->Var);
    case world_Shrine:
        return art_Shrine(t->Var);
    case world_Maple:
        return art_Broadleaf(t->Var, art_Autumn);
    case world_Signpost:
        return art_Signpost(t->Var);
    case world_Dog:
        return art_Turned("dog", "lie", art_Turns / 4);
    case world_Cairn:
        return art_Cairn(t->Var);
    case world_RouteCairn:
        return art_RouteCairn(t->Var);
    case world_Dock:
        return art_Dock(t->Var, (int)(t->Var % 4));
    case world_Boat:
        return art_Turned("rowboat", "rest", art_Turns / 4);
    case world_Torch:
        return art_Torch(frame[0] == '\0' ? -1 : frame[0] - '0');
    case world_Lantern:
        return art_LanternPost(strcmp(frame, "lit") == 0);
    case world_Campfire:
        return art_Campfire(frame[0] == '\0' ? -1 : frame[0] - '0');
    case world_Rail:
        return art_Rail((t->Var & 1) != 0, (t->Var & 2) != 0);
    }
    return NULL;
}

// Sprite builds the art for one frame; callers cache it because growing a tree is not free.
ArtSprite *world_Thing_Sprite(const WorldThing *self, const char *frame) {
    ArtSprite *s = sprite(self, frame);
    if (self->Snowy && s && !world_Thing_SpriteShared(self) && self->Kind != world_Torch &&
        self->Kind != world_Campfire && self->Kind != world_Signpost && self->Kind != world_Steam &&
        self->Kind != world_Rail && self->Kind != world_Conifer) {
        ArtSprite *capped = art_SnowCap(s);
        art_Sprite_free(s);
        return capped;
    }
    return s;
}

const char *world_Thing_Model(const WorldThing *self, int *turn) {
    switch (self->Kind) {
    case world_Bench:
        *turn = 0;
        return "bench";
    case world_HollowLog:
        *turn = (int)((self->Var >> 24) % art_Turns); // fallen trees never line up
        return "log";
    case world_Den:
        *turn = (int)((self->Var >> 24) % art_Turns);
        return "den";
    case world_Wreck:
        *turn = (int)((self->Var >> 24) % art_Turns);
        return "wreck";
    case world_Gate:
        *turn = (int)((self->Var >> 24) % art_Turns);
        return "gate";
    case world_Hall:
        *turn = (int)((self->Var >> 24) % art_Turns);
        return "hall";
    case world_Cabin:
        *turn = 0; // its door to the camera and the trail
        return "cabin";
    case world_Arch:
    case world_Archlet: {
        // end-on an arch is a lone pillar, so it stands within a few turns of square to the camera
        int lean = self->Kind == world_Arch ? 0 : (int)((self->Var >> 24) % 9) - 4;
        *turn = ((int)((self->Var >> 32) % 2) * art_Turns / 2 + lean + art_Turns) % art_Turns;
        return self->Kind == world_Arch ? "arch" : "archlet";
    }
    default:
        return NULL;
    }
}

// Seat reports things the walker can sit on.
bool world_Thing_Seat(const WorldThing *self) {
    return self->Kind == world_Bench || self->Kind == world_Boulder || self->Kind == world_StandingStone ||
           self->Kind == world_HollowLog;
}

// trunkR is half a trunk's width at the ground, measured from the art: the root flare of a broadleaf is 12 px across.
static double trunkR(WorldKind k) {
    switch (k) {
    case world_Broadleaf:
    case world_Cottonwood:
    case world_Maple:
    case world_FruitTree:
        return 6;
    case world_GiantOak:
        return 8;
    case world_Conifer:
    case world_Juniper:
        return 1.5;
    case world_Hoodoo:
        return 5;
    case world_Cabin:
        return 11; // ponytail: one circle for a box of a house; give it its walls if the walker clips a corner
    case world_OreCart:
        return 4;
    case world_Arch:
        return 4; // each leg: addTrunk sets them either side of the span
    case world_Archlet:
        return 3;
    default:
        return 0;
    }
}

static int addTrunk(WorldThing t, double x0, double y0, double x1, double y1, WorldTrunk *out, int n) {
    if (n < world_TrunkMax && trunkR(t.Kind) > 0 && t.WX >= x0 && t.WX <= x1 && t.WY >= y0 && t.WY <= y1) {
        if (t.Kind != world_Arch && t.Kind != world_Archlet) {
            out[n++] = (WorldTrunk){t.WX, t.WY, trunkR(t.Kind), t.Var};
            return n;
        }
        int turn = 0;
        world_Thing_Model(&t, &turn);
        double half = t.Kind == world_Arch ? 17 : 12; // how far each leg stands from the middle of the span
        double a = turn * 2 * M_PI / art_Turns, lx = half * cos(a), ly = -half * sin(a); // legs lie across its facing
        for (int s = -1; s <= 1 && n < world_TrunkMax; s += 2) {
            out[n++] = (WorldTrunk){t.WX + s * lx, t.WY + s * ly, trunkR(t.Kind), t.Var};
        }
    }
    return n;
}

// Trunks lists the trees standing in the box, wild ones and the ones landmarks plant (giant oak, maples, orchard).
int world_World_Trunks(World *w, double x0, double y0, double x1, double y1, WorldTrunk *out) {
    int n = 0;
    for (int cy = floor_div((int)floor(y0), world_CellH); cy <= floor_div((int)floor(y1), world_CellH); cy++) {
        for (int cx = floor_div((int)floor(x0), world_CellW); cx <= floor_div((int)floor(x1), world_CellW); cx++) {
            n = addTrunk(world_World_Cell(w, cx, cy), x0, y0, x1, y1, out, n);
        }
    }
    // a landmark's trees stand within 60 px of it, so only landmarks that near the box are expanded
    for (int ly = floor_div((int)floor(y0) - 60, world_LmH); ly <= floor_div((int)floor(y1) + 60, world_LmH); ly++) {
        for (int lx = floor_div((int)floor(x0) - 60, world_LmW); lx <= floor_div((int)floor(x1) + 60, world_LmW);
             lx++) {
            WorldLandmark l = world_World_Landmark(w, lx, ly);
            if ((l.Kind != world_LOak && l.Kind != world_LMaples && l.Kind != world_LOrchard && l.Kind != world_LArch &&
                 l.Kind != world_LCabin) ||
                l.X < x0 - 60 || l.X > x1 + 60 || l.Y < y0 - 60 || l.Y > y1 + 60) {
                continue;
            }
            WorldThings ts = world_Landmark_Things(&l);
            for (int i = 0; i < ts.len; i++) {
                n = addTrunk(ts.data[i], x0, y0, x1, y1, out, n);
            }
            vec_free(&ts);
        }
    }
    return n;
}
