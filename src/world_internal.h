// Unexported pieces of package world shared between its files.
#ifndef PROWALK_WORLD_INTERNAL_H
#define PROWALK_WORLD_INTERNAL_H

#include "world.h"

#include <math.h>

static inline double world_clamp01(double v) { return fmax(0, fmin(1, v)); }

double world_Landmark_clearing(const WorldLandmark *l);
bool world_World_nearDock(World *w, double x, double y, double r);
void world_World_freeEdges(World *w); // frees each memoised trail before the edges map is cleared or dropped
// the bare land and water, which the world's own layout reads: trails are laid over these before any bridge exists
double world_rawSurface(World *w, double fx, double fy);

// edgeData is one trail between neighbouring landmark cells, with its bounding box so lookups can skip it whole.
typedef struct {
    WorldSeg *segs;
    int n;
    double x0, y0, x1, y1;
    WorldBridge br[4];
    int nbr;
    uint8_t state; // 0 not yet weighed against nearby trails' bridges, 1 kept, 2 gives way to another trail
} WorldEdgeData;

enum { worldCellMemoN = 64 };
struct worldCellMemo {
    int cx, cy;
    bool ok;
    WorldThing t;
};

typedef struct {
    WorldThing dock, boat;
    bool ok;
} WorldDockPair;

#endif
