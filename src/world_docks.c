#include "world_internal.h"

static const double dirs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

static WorldDockPair placeDock(World *w, int cx, int cy) {
    for (int i = 0; i < 24; i++) {
        uint64_t h = art_Hash(w->Seed + 60, cx * 24 + i, cy);
        double sx = (double)(cx * world_DockW) + (double)(h % world_DockW);
        double sy = (double)(cy * world_DockH) + (double)((h >> 16) % world_DockH);
        double d = world_World_Depth(w, sx, sy);
        if (d > -0.2 || d < -1.5) {
            continue; // a dock starts right at the water's edge
        }
        for (int j = 0; j < 4; j++) {
            int dir = (j + (int)((h >> 40) % 4)) % 4;
            double ux = dirs[dir][0], uy = dirs[dir][1];
            // open water: deep at the dock's end and well beyond, so the boat has somewhere to go
            if (world_World_Depth(w, sx + ux * art_DockLen, sy + uy * art_DockLen) < world_WadeDepth ||
                world_World_Depth(w, sx + ux * 70, sy + uy * 70) < world_WadeDepth ||
                world_World_Depth(w, sx + ux * 120, sy + uy * 120) < world_WadeDepth) {
                continue;
            }
            uint64_t v = (h & ~(uint64_t)3) | (uint64_t)dir;
            WorldThing dk = {.Kind = world_Dock, .Var = v, .WX = (int)sx, .WY = (int)sy};
            if (dir == 1) {
                dk.WY += art_DockLen; // anchored at the far end so the planks sort in front of the water
            }
            double bx = sx + ux * (art_DockLen + 10), by = sy + uy * (art_DockLen + 10);
            WorldThing bt = {.Kind = world_Boat, .Var = v, .WX = (int)bx, .WY = (int)by, .Shadow = false};
            return (WorldDockPair){dk, bt, true};
        }
    }
    return (WorldDockPair){0};
}

// Dock returns the dock and its moored boat in a cell, if the cell has a shore facing open water.
bool world_World_Dock(World *w, int cx, int cy, WorldThing *dock, WorldThing *boat) {
    int32_t k[2] = {(int32_t)cx, (int32_t)cy};
    const WorldDockPair *hit = map_get(&w->docks, k);
    WorldDockPair d;
    if (hit) {
        d = hit[0];
    } else {
        if (w->docks.len > 1 << 14) {
            map_clear(&w->docks);
        }
        d = placeDock(w, cx, cy);
        WorldDockPair *v = map_put(&w->docks, k, NULL);
        v[0] = d;
    }
    if (dock) {
        dock[0] = d.dock;
    }
    if (boat) {
        boat[0] = d.boat;
    }
    return d.ok;
}

// nearDock keeps scatter off a dock, its boat and the bank beside it, so no tree canopy hides them.
bool world_World_nearDock(World *w, double x, double y, double r) {
    for (int cy = world_floorDiv((int)(y - 55) - art_DockLen, world_DockH);
         cy <= world_floorDiv((int)(y + r) + art_DockLen, world_DockH); cy++) {
        for (int cx = world_floorDiv((int)(x - r) - art_DockLen, world_DockW);
             cx <= world_floorDiv((int)(x + r) + art_DockLen, world_DockW); cx++) {
            WorldThing dk, bt;
            if (!world_World_Dock(w, cx, cy, &dk, &bt)) {
                continue;
            }
            double ax = (double)dk.WX, ay = (double)dk.WY, bx = (double)bt.WX, by = (double)bt.WY;
            double dx = bx - ax, dy = by - ay;
            double k = fmax(0, fmin(1, ((x - ax) * dx + (y - ay) * dy) / (dy * dy + dx * dx)));
            // a canopy rises up-screen from its trunk, so a tree up to 55 rows in front (south) hides the dock too
            double px = ax + dx * k, py = ay + dy * k;
            if (fabs(px - x) < r && y - py > -r && y - py < 55) {
                return true;
            }
        }
    }
    return false;
}
