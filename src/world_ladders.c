#include "world_internal.h"

#define ladSpan 14.0 // a ladder reaches this far either side of its middle, in world rows
#define ladRise 22.0 // a bank must climb at least this much over the span to earn a ladder

static WorldLadder placeLadder(World *w, int cx, int cy) {
    WorldLadder best = {0};
    double bestScore = 0.0;
    for (int i = 0; i < 48; i++) {
        uint64_t h = art_Hash(w->Seed + 70, cx * 48 + i, cy);
        double x = (double)(cx * world_LadW) + (double)(h % world_LadW);
        double y = (double)(cy * world_LadH) + (double)((h >> 16) % world_LadH);
        double lo = world_World_Surface(w, x, y + ladSpan), hi = world_World_Surface(w, x, y - ladSpan);
        double rise = hi - lo;
        // only banks facing the camera: one facing away hides behind its crest, one side-on shows the ladder edge-on
        if (rise < ladRise || fabs(world_World_Surface(w, x + 6, y) - world_World_Surface(w, x - 6, y)) > rise * 0.4) {
            continue;
        }
        if (world_World_Depth(w, x, y + ladSpan) > -1 || world_World_Depth(w, x, y - ladSpan) > -1 ||
            world_World_Depth(w, x, y + ladSpan + 12) > -1) {
            continue; // dry at both ends and a step beyond the foot
        }
        double score = rise;
        if (world_World_PathDist(w, x, y) < 60) {
            score += 15; // where a trail meets the bank, people would have put one
        }
        if (score > bestScore) {
            bestScore = score;
            best = (WorldLadder){.X = x,
                                 .Foot = y + ladSpan,
                                 .Top = y - ladSpan,
                                 .H = (int)(2 * ladSpan * art_Squash + rise) + 4,
                                 .ok = true};
        }
    }
    return best;
}

// Ladder returns the cell's ladder, if it has a bank steep enough and facing the camera.
bool world_World_Ladder(World *w, int cx, int cy, WorldLadder *out) {
    int32_t k[2] = {(int32_t)cx, (int32_t)cy};
    const WorldLadder *hit = map_get(&w->ladders, k);
    WorldLadder l;
    if (hit) {
        l = hit[0];
    } else {
        if (w->ladders.len > 1 << 14) {
            map_clear(&w->ladders);
        }
        l = placeLadder(w, cx, cy);
        WorldLadder *v = map_put(&w->ladders, k, NULL);
        v[0] = l;
    }
    if (out) {
        out[0] = l;
    }
    return l.ok;
}

// Thing is the ladder as a sprite standing at its foot; Var carries its height.
WorldThing world_Ladder_Thing(const WorldLadder *self) {
    return (WorldThing){
        .Kind = world_LadderK, .Var = (uint64_t)self->H, .WX = (int)self->X, .WY = (int)self->Foot, .Shadow = true};
}

// nearLadder keeps trees and scatter off a ladder, so nothing hides it.
bool world_World_nearLadder(World *w, double x, double y, double r) {
    for (int cy = world_floorDiv((int)(y - ladSpan - r), world_LadH);
         cy <= world_floorDiv((int)(y + ladSpan + r), world_LadH); cy++) {
        for (int cx = world_floorDiv((int)(x - r), world_LadW); cx <= world_floorDiv((int)(x + r), world_LadW); cx++) {
            WorldLadder l;
            if (world_World_Ladder(w, cx, cy, &l) && fabs(x - l.X) < r && y > l.Top - r && y < l.Foot + r) {
                return true;
            }
        }
    }
    return false;
}
