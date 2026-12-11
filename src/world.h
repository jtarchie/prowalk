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
} WorldTheme;

// World memoises pure functions of its seed; one World per thread, never shared, since queries mutate its caches.
typedef struct {
    uint64_t Seed;
    Map nodes, lms, edges, docks;
    double corners[4][7];
    int lastGX, lastGY;
    bool lastOK;
} World;

World *world_New(uint64_t seed);
void world_World_free(World *w); // C only: Go's GC reclaimed the caches

#define world_WadeDepth 2.5 // shallower water can be waded
#define world_SeaLevel 0.0
#define world_HighRise 160.0 // how far a highland shelf stands above the lowland

ArtSample world_World_At(World *w, int wx, int wy, WorldTheme *th); // th may be NULL
ArtSample world_World_AtF(World *w, double fx, double fy, WorldTheme *th);
ArtSample world_World_Sample(World *w, int wx, int wy);
double world_World_Depth(World *w, double fx, double fy);
double world_World_DepthSurface(World *w, double fx, double fy, double *surface); // returns depth
double world_World_Surface(World *w, double fx, double fy);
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
};

#define world_LmW 640
#define world_LmH 500

typedef struct {
    WorldLKind Kind;
    double X, Y;
    double FX, FY; // a waterfall's foot, in the pool below its bank
    uint64_t Var;
} WorldLandmark;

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
WorldThings world_Landmark_Things(const WorldLandmark *self);                         // caller vec_frees
WorldSegs world_World_Segments(World *w, double x0, double y0, double x1, double y1); // caller vec_frees
double world_SegDist(const WorldSeg *segs, int n, double x, double y);
double world_World_PathWidth(const World *w, double x, double y);
double world_World_PathDist(World *w, double x, double y);
#define world_TrailN 28 // stretches in one trail
// TrailFrom copies the trail between two neighbouring landmark cells as points running a to b; 0 if there is none.
int world_World_TrailFrom(World *w, int ax, int ay, int bx, int by, double pts[world_TrailN + 1][2]);
// NearestTrail names the trail closest to a point within r: its two landmark cells and the stretch that is nearest.
bool world_World_NearestTrail(World *w, double x, double y, double r, int cells[4], int *seg);
bool world_World_NearestOnTrail(World *w, double x, double y, double r, double *px, double *py, double *dx, double *dy);
WorldPuddles world_World_Puddles(World *w, double x0, double y0, double x1, double y1); // caller vec_frees

// ---------- docks.go ----------

#define world_DockW 480
#define world_DockH 400

bool world_World_Dock(World *w, int cx, int cy, WorldThing *dock, WorldThing *boat);

#endif
