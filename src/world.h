// Package world is the deterministic landscape: every query is a pure function of (seed, x, y).
#ifndef PROWALK_WORLD_H
#define PROWALK_WORLD_H

#include "art.h"
#include "core.h"

// ---------- world.go ----------

// WorldTheme strengths overlap freely, so regions blend instead of having borders.
typedef struct {
    double Gold, Wood, Autumn, Cold;
    double High; // 0 lowland … 1 on a highland shelf
    double Dry;  // 0 … 1 deep in red rock: one climate field, so dry land and frozen land never meet
} WorldTheme;

// WorldBridge carries a trail straight over water too deep to wade, from bank to bank.
typedef struct {
    double AX, AY, BX, BY; // the deck's ends, a little way onto each bank
    double W, L;           // width across and length along
    double BankA, BankB;   // the ground's height at each end, which the deck meets
    int Style;
} WorldBridge;
enum { world_BStones, world_BPlank, world_BArch, world_BNatural }; // natural: a span of the red rock itself
#define world_BridgesMax 8                                         // most bridges near one spot, and in one chunk

// World memoises pure functions of its seed; one World per thread, never shared, since queries mutate its caches.
typedef struct {
    uint64_t Seed;
    Map nodes, lms, edges, docks;
    double corners[4][8];
    int lastGX, lastGY;
    bool lastOK;
    WorldBridge br[128]; // the bridges of every trail that can pass the landmark cell last asked about, and nearby
    int brN, brCX, brCY;
    bool brOK;
    struct worldCellMemo *cells; // the scatter cells last asked about: a walker's steps ask the same few every tick
} World;

World *world_New(uint64_t seed);
void world_World_free(World *w); // C only: Go's GC reclaimed the caches

#define world_WadeDepth 2.5 // shallower water can be waded
#define world_SeaLevel 0.0
#define world_HighRise 160.0 // how far a highland shelf stands above the lowland

ArtSample world_World_At(World *w, int wx, int wy, WorldTheme *th); // th may be NULL
ArtSample world_World_AtF(World *w, double fx, double fy, WorldTheme *th);
ArtSample world_World_Sample(World *w, int wx, int wy);
// Depth and Surface are what a foot meets: a bridge's deck counts as dry ground at its height, and a railed bridge's
// sides as water too deep to wade, so walkers, the dog and boats all keep to the deck without knowing of bridges.
double world_World_Depth(World *w, double fx, double fy);
double world_World_DepthSurface(World *w, double fx, double fy, double *surface); // returns depth
double world_World_Surface(World *w, double fx, double fy);
double world_World_WaterDepth(World *w, double fx, double fy); // the water alone, as if there were no bridges
void world_World_Spawn(World *w, double *x, double *y);

// ---------- things.go ----------

typedef uint8_t WorldKind;
enum {
    world_None,
    world_Broadleaf,
    world_Conifer,
    world_Bush,
    world_Flowers,
    world_Tuft,
    world_Boulder,
    world_Reeds,
    world_Lily,
    world_Deer,
    world_Rabbit,
    world_Fox,
    world_Duck,
    world_GiantOak,
    world_StandingStone,
    world_Tower,
    world_Bench,
    world_Shrine,
    world_Maple,
    world_Signpost,
    world_Dog, // sleeps at some landmarks until invited along
    world_Dock,
    world_Boat,
    world_Cairn,
    world_HollowLog,
    world_Waterfall, // drawn by the renderer, not a sprite
    world_Torch,     // lit from dusk to dawn
    world_Lantern,   // a post with a hanging lantern, lit from dusk to dawn
    world_Campfire,  // in a stone circle, lit from dusk to dawn
    world_Goat,      // highlands only
    world_Marmot,    // highlands only; ducks into its burrow
    world_Heron,     // stands in the shallows
    world_Squirrel,  // woods
    world_Hare,      // snow
    world_Column,    // one pillar of a ruin
    world_Steam,     // over a hot spring, whose pool is painted into the ground
    world_Shroom,    // one clump of a mushroom ring
    world_Lighthouse,
    world_Den,   // a fox's earth; drawn from a model, since its mouth faces one way
    world_Wreck, // a ship aground in the shallows; a model too
    world_FruitTree,
    world_Gate, // a ruin's gateway; a model, like the hall corner
    world_Hall,
    world_Rail,    // a slice of a bridge's side, Var 1 for stone and 2 for a post; placed by bake, not the world
    world_Juniper, // red rock's tree: squat and wind-bent
    world_Sage,
    world_Hoodoo,
    world_Arch,    // a model: its span has a facing; the big one stands at a rare place
    world_Archlet, // the small arches scattered on slickrock
    world_Cabin,   // a model: its door faces the trail
    world_OreCart,
    world_Cottonwood, // the one big green tree of a canyon floor, by its stream
    world_Bighorn,    // red rock's animals: canyon ledges, open sand, out at night
    world_Jackrabbit,
    world_Coyote,
    world_Ringtail,   // out at night in canyon country, dashing for cover
    world_RouteCairn, // a little cairn marking the way where a trail crosses bare slickrock
};

// WorldThing is one scattered object; it is fully described by its cell, so revisits match exactly.
typedef struct {
    WorldKind Kind;
    uint64_t Var;
    int WX, WY;
    bool Flip;
    bool Shadow;
    bool Autumn;
    bool Snowy; // stands in snow, so it wears a cap
} WorldThing;

typedef VEC(WorldThing) WorldThings;

#define world_CellW 14
#define world_CellH 12

WorldThing world_World_Cell(World *w, int cx, int cy);
bool world_Thing_Eq(const WorldThing *a, const WorldThing *b); // Go's == on Thing
// Frames lists a thing's animation frames (static strings); plants have one, "".
const char *const *world_Thing_Frames(const WorldThing *self, int *n);
// Sprite is caller-owned (art_Sprite_free) except the animals and the dog, which are art_Creature's shared frames.
ArtSprite *world_Thing_Sprite(const WorldThing *self, const char *frame);
const char *world_Kind_Creature(WorldKind k);
bool world_Thing_SpriteShared(const WorldThing *self); // true when Sprite's result must not be freed
bool world_Thing_Seat(const WorldThing *self);
// Model names the 3D model a prop is drawn from and sets its turn at the camera's first view; NULL when it is flat.
const char *world_Thing_Model(const WorldThing *self, int *turn);

// ---------- landmarks.go ----------

typedef uint8_t WorldLKind;
enum {
    world_LNone,
    world_LOak,
    world_LStones,
    world_LTower,
    world_LBench,
    world_LShrine,
    world_LMaples,
    world_LCairn, // a plain trail junction; real landmarks are rarer, so finding one means something
    world_LLog,
    world_LFalls,
    world_LRuin, // from here on: rare places, which take the spot of a cairn where the land suits them
    world_LSpring,
    world_LRing,
    world_LLighthouse, // stands at FX, FY on the shore
    world_LDen,
    world_LWreck, // lies at FX, FY in the shallows
    world_LOrchard,
    world_LLookout,
    world_LArch,   // deep in red rock: the big arch the signs point to
    world_LTracks, // dinosaur prints in the slickrock: no name, so no sign points to them
    world_LCabin,
};

#define world_LmW 640
#define world_LmH 500

typedef struct {
    WorldLKind Kind;
    double X, Y;
    double FX, FY; // a waterfall's foot, in the pool below its bank; or where a lighthouse or wreck lies
    uint64_t Var;
} WorldLandmark;

// WorldTrunk is a tree's foot, which the walker keeps clear of: R is half the trunk's width where it meets the ground.
typedef struct {
    double X, Y, R;
    uint64_t Var;
} WorldTrunk;

#define world_TrunkMax 32
int world_World_Trunks(World *w, double x0, double y0, double x1, double y1, WorldTrunk *out); // at most TrunkMax

typedef struct {
    double AX, AY, BX, BY;
} WorldSeg;

typedef VEC(WorldSeg) WorldSegs;

// Puddle is a low spot on a trail where rain collects; its place is fixed by the seed, only its fill changes.
typedef struct {
    double X, Y, RX, RY;
} WorldPuddle;

typedef VEC(WorldPuddle) WorldPuddles;

WorldLandmark world_World_Landmark(World *w, int cx, int cy);
const char *world_LKind_Name(WorldLKind k); // what a signpost calls it
// SignTo fills a post's boards: the nearest named place, then the nearest one further out from the origin.
int world_World_SignTo(World *w, const WorldLandmark *from, WorldLandmark to[2]);
int world_TurnTo(double dx, double dy);                            // the sprite turn that faces along a world direction
uint64_t world_World_SignVar(World *w, const WorldLandmark *from); // a signpost thing's Var: its boards' turns
int world_Sign_Arms(uint64_t var, int turns[2]);                   // unpacks SignVar, returning how many boards
#define world_SignDX 16                                            // where a landmark's signpost stands from its middle
#define world_SignDY 16
#define world_RuinDY (-14) // a ruin's floor lies back from its landmark, leaving the signpost clear in front
#define world_SpringR 10   // a hot spring's pool, px across its middle to the edge
WorldThings world_Landmark_Things(const WorldLandmark *self);                         // caller vec_frees
WorldSegs world_World_Segments(World *w, double x0, double y0, double x1, double y1); // caller vec_frees
double world_SegDist(const WorldSeg *segs, int n, double x, double y);
WorldThing world_World_CellOn(World *w, int cx, int cy, const WorldSeg *segs, int nsegs);
double world_World_PathWidth(const World *w, double x, double y);
double world_World_PathDist(World *w, double x, double y);
#define world_TrailN 28 // stretches in one trail
// TrailFrom copies the trail between two neighbouring landmark cells as points running a to b; 0 if there is none.
int world_World_TrailFrom(World *w, int ax, int ay, int bx, int by, double pts[world_TrailN + 1][2]);
// NearestTrail names the trail closest to a point within r: its two landmark cells and the stretch that is nearest.
bool world_World_NearestTrail(World *w, double x, double y, double r, int cells[4], int *seg);
bool world_World_NearestOnTrail(World *w, double x, double y, double r, double *px, double *py, double *dx, double *dy);
WorldPuddles world_World_Puddles(World *w, double x0, double y0, double x1, double y1); // caller vec_frees

// Bridges copies up to max bridges that reach into the box; Bridge_Hit says whether (x,y) is on one's deck, and if so
// the deck's height there and how far along and across it the spot lies.
int world_World_Bridges(World *w, double x0, double y0, double x1, double y1, WorldBridge *out, int max);
bool world_Bridge_Hit(const WorldBridge *b, double x, double y, double *deck, double *along, double *across);
// BridgeAt names the bridge whose deck holds (x,y), for the sound of a step; -1 for none.
int world_World_BridgeAt(World *w, double x, double y);

// ---------- docks.go ----------

#define world_DockW 480
#define world_DockH 400

bool world_World_Dock(World *w, int cx, int cy, WorldThing *dock, WorldThing *boat);

#endif
