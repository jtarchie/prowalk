// Package art draws every visual in code so the world needs no asset files.
#ifndef PROWALK_ART_H
#define PROWALK_ART_H

#include "core.h"

// art_init builds the creature frames and the sine table; idempotent and thread-safe, call it before anything else.
void art_init(void);

// ---------- core.go ----------

// ArtRamp is Go's Ramp ([]color.RGBA): dark→light and hue-shifted so shading reads painterly, not just darker.
typedef struct {
    const Color *data;
    int len;
} ArtRamp;

Color art_Ramp_At(const ArtRamp *self, int i);
Color art_Ramp_Pick(const ArtRamp *self, double v, int x, int y, double dither);

double art_Bayer(int x, int y);
uint64_t art_Hash(uint64_t seed, int x, int y);
double art_Rand01(uint64_t seed, int x, int y);
double art_Noise(uint64_t seed, double x, double y);
double art_FBM(uint64_t seed, double x, double y, int oct);

// ArtSprite anchors at its ground contact so placement ignores canvas padding; generators return one the caller frees.
typedef struct {
    Image *Img;
    int AX, AY;
    int ShadowRX;
    int ShadowRY;
    int ShadowOX;
} ArtSprite;

void art_Sprite_free(ArtSprite *s);

// ArtDepth stores the world row that painted each pixel so sprites hide behind nearer hills; free with art_Depth_free.
typedef struct {
    int W;
    int32_t *Row;
} ArtDepth;

void art_Depth_free(ArtDepth *d);

void art_BlitAt(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row, bool flip);
void art_Blit(Image *dst, const ArtSprite *s, int x, int y, bool flip);
void art_Shade(Image *dst, int x, int y, double k);
void art_CastShadow(Image *dst, const ArtSprite *s, int x, int y);
void art_CastShadowAt(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row);
void art_CastShadowRows(Image *dst, const ArtDepth *d, const ArtSprite *s, int x, int y, int row, int y0, int y1);
Image *art_Upscale(const Image *img, int k); // caller frees with image_free

// ---------- palette.go ----------

extern const ArtRamp art_Grass, art_GoldGrass, art_Leaf, art_Autumn, art_Pine, art_Bark, art_Dirt, art_Stone, art_Sand,
    art_RedSand, art_Slick, art_Water, art_Snow, art_Ice, art_Cottonwood, art_Cottonwood_Gold;
#define art_Petals_len 5
extern const char *const art_Petals[art_Petals_len][2];

// ---------- terrain.go ----------

typedef uint8_t ArtKind;
enum {
    art_KGrass,
    art_KMeadow,
    art_KSand,
    art_KWater,
    art_KRock,
    art_KSnow,
    art_KIce,     // frozen pond: walkable, flat at the water line
    art_KRedSand, // red rock country: sand between the stone
    art_KSlick,   // bare sandstone; its steep faces show strata
};

static inline bool art_KindRed(ArtKind k) { return k == art_KRedSand || k == art_KSlick; }

// ArtSample is one world pixel: ground height, surface material, and water surface height (water if WaterH > H).
typedef struct {
    double H, WaterH;
    double Base; // height of the highland floor here: rock, snow and pace rules measure from it, not from the sea
    ArtKind Kind;
    double Lush;  // 0 dry … 1 lush, shifts grass along its ramp
    double Gold;  // 0 green … 1 golden late-summer grass
    double Snow;  // 0 bare … 1 deep snow
    double Frost; // 0 … 1 just below the snowline: grass silvers toward the snow
} ArtSample;

#define art_Squash 0.75 // world depth → screen rows (¾ view)

Color art_BankColor(ArtKind k, int wx, int f, int span, int h); // h: the face pixel's own height, for strata
Color art_LandColor(ArtSample s, int wx, int wy, double dx, double dy);
extern const Color art_FrostColor;
Color art_Frosted(Color c, double k);
Color art_WaterColor(double depth, int wx, int wy, double t);
double art_WaterNoise(int wx, int wy);
Color art_WaterColorN(double depth, int wx, int wy, double t, double n);
Color art_PathColor(double gold, double wood, int wx, int wy, double dx, double dy, double edge);
Color art_Darken(Color c, double k);

// ---------- light.go ----------

typedef int ArtMood;
enum {
    art_Day,
    art_Golden,
    art_Night,
    art_Rain,
};

void art_CloudShadows(Image *img, int ox, int oy, double t);
void art_Grade(Image *img, ArtMood m, int lx, int ly);
void art_Fireflies(Image *img, uint64_t seed, int n, double t);
void art_RainStreaks(Image *img, uint64_t seed, int n, double wind);

// ---------- sprite generators: each returns a new sprite the caller frees with art_Sprite_free ----------

ArtSprite *art_Broadleaf(uint64_t seed, ArtRamp leaves);
ArtSprite *art_GiantTree(uint64_t seed, ArtRamp leaves);
ArtSprite *art_Bush(uint64_t seed, ArtRamp leaves);
ArtSprite *art_Juniper(uint64_t seed);
ArtSprite *art_Sage(uint64_t seed);
ArtSprite *art_Hoodoo(uint64_t seed);
ArtSprite *art_OreCart(uint64_t seed);
ArtSprite *art_Conifer(uint64_t seed, bool snowy);
ArtSprite *art_SnowCap(const ArtSprite *s);

ArtSprite *art_Boulder(uint64_t seed, int size, bool mossy);
ArtSprite *art_Flowers(uint64_t seed);
ArtSprite *art_Tuft(uint64_t seed, ArtRamp r, int sway);
ArtSprite *art_Reeds(uint64_t seed, int sway);
ArtSprite *art_LilyPad(uint64_t seed);
ArtSprite *art_Mushrooms(uint64_t seed);
ArtSprite *art_Cactus(uint64_t seed);
ArtSprite *art_Stump(uint64_t seed);

ArtSprite *art_StandingStone(uint64_t seed);
ArtSprite *art_Tower(uint64_t seed);
ArtSprite *art_Shrine(uint64_t seed);
ArtSprite *art_Signpost(uint64_t seed);
ArtSprite *art_Column(uint64_t seed);
ArtSprite *art_Steam(uint64_t seed);
ArtSprite *art_Lighthouse(uint64_t seed);
extern const Point art_LighthouseLamp; // its lamp room, from the sprite's anchor
ArtSprite *art_FruitTree(uint64_t seed);
ArtSprite *art_Cairn(uint64_t seed);
ArtSprite *art_RouteCairn(uint64_t seed); // three stones, smaller than a junction's cairn
// Rail is a two-pixel slice of a bridge's side: a dot of handrail or a post up to it, or a stone parapet.
ArtSprite *art_Rail(bool stone, bool post);

#define art_DockLen 24 // how far a dock reaches out from the shore, in world px
ArtSprite *art_Dock(uint64_t seed, int dir);

ArtSprite *art_LanternPost(bool lit);
extern const Point art_LanternGlow; // the lantern's offset from the post's anchor
ArtSprite *art_Torch(int f);
ArtSprite *art_Campfire(int f);

// Creature returns one frame of a named creature, facing right; the sprite is shared and cached, so never free it.
ArtSprite *art_Creature(const char *name, const char *frame);

// Creatures with a 3D model (tools/models, drawn by tools/sprites3d.py) have one sprite per pose and turn, never
// mirrored.
#define art_Turns 32 // turn 0 faces the camera, then clockwise on screen: 8 right, 16 away, 24 left
// Turned is a modelled creature's pose at a turn, or its hand-drawn frame of that name where no model has the pose.
ArtSprite *art_Turned(const char *name, const char *pose, int turn); // shared and cached, so never free it
bool art_HasPose(const char *name, const char *pose); // whether the model was posed so: a missing pose falls back
#define art_WalkerCols 16
#define art_WalkerRows 18
enum { art_WalkerStand, art_WalkerStepA, art_WalkerStepB, art_WalkerSit, art_WalkerPoses };
ArtSprite *art_Walker(int pose, int turn); // shared and cached, so never free it

#endif
