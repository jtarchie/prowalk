// Unexported pieces of package world shared between its files.
#ifndef PROWALK_WORLD_INTERNAL_H
#define PROWALK_WORLD_INTERNAL_H

#include "world.h"

#include <math.h>

static inline double world_clamp01(double v) { return fmax(0, fmin(1, v)); }

int world_floorDiv(int a, int b);
double world_Landmark_clearing(const WorldLandmark *l);
bool world_World_nearLadder(World *w, double x, double y, double r);
bool world_World_nearDock(World *w, double x, double y, double r);
void world_World_freeEdges(World *w); // frees each memoised trail before the edges map is cleared or dropped

// edgeData is one trail between neighbouring landmark cells, with its bounding box so lookups can skip it whole.
typedef struct {
    WorldSeg *segs;
    int n;
    double x0, y0, x1, y1;
} WorldEdgeData;

typedef struct {
    WorldThing dock, boat;
    bool ok;
} WorldDockPair;

#endif
