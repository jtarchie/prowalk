// Package world is the deterministic landscape: every query is a pure function of (seed, x, y).
package world

import (
	"math"

	"prowalk/art"
)

// Theme strengths overlap freely, so regions blend instead of having borders.
type Theme struct{ Gold, Wood, Autumn, Cold float64 }

type World struct {
	Seed    uint64
	nodes   map[[2]int32][6]float64
	lms     map[[2]int32]Landmark
	edges   map[[4]int32]edgeData
	docks   map[[2]int32]dockPair
	ladders map[[2]int32]Ladder
	// the grid cell AtF last sampled and its corners; a World is not shared across goroutines
	corners        [4][6]float64
	lastGX, lastGY int
	lastOK         bool
}

func New(seed uint64) *World {
	return &World{Seed: seed, nodes: map[[2]int32][6]float64{}, lms: map[[2]int32]Landmark{}, edges: map[[4]int32]edgeData{}, docks: map[[2]int32]dockPair{}, ladders: map[[2]int32]Ladder{}}
}

const (
	grid       = 4
	maxNodes   = 1 << 19
	WadeDepth  = 2.5 // shallower water can be waded
	SeaLevel   = 0.0
	riverFloor = -1.4 // ponytail: rivers stay wadeable until docks/bridges exist; deepen then
)

func clamp01(v float64) float64 { return math.Max(0, math.Min(1, v)) }

func (w *World) node(gx, gy int) [6]float64 {
	k := [2]int32{int32(gx), int32(gy)}
	if v, ok := w.nodes[k]; ok {
		return v
	}
	if len(w.nodes) > maxNodes {
		clear(w.nodes) // memo of a pure function, so dropping it only costs recompute
	}
	s := w.Seed
	fx, fy := float64(gx*grid), float64(gy*grid)
	h := (art.FBM(s, fx/380, fy/300, 4) - 0.36) * 150
	rv := math.Abs(art.FBM(s+2, fx/620, fy/480, 3) - 0.5)
	if rv < 0.045 {
		// a flat bed in the middle, so even a river in a tight ravine shows a ribbon of water, not a 1 px line
		t := math.Min(1, (0.045-rv)/0.03)
		t = t * t * (3 - 2*t)
		h = h*(1-t) + riverFloor*t
	}
	m := art.FBM(s+1, fx/500, fy/400, 3)
	// themes: huge, slow fields so a region lasts a minute or two of walking and fades into the next
	gold := clamp01((art.FBM(s+20, fx/1500, fy/1200, 2) - 0.45) / 0.12)
	wood := clamp01((art.FBM(s+21, fx/1300, fy/1100, 2) - 0.47) / 0.12)
	autumn := clamp01((art.FBM(s+22, fx/1700, fy/1400, 2) - 0.55) / 0.1)
	cold := clamp01((art.FBM(s+23, fx/1600, fy/1300, 2) - 0.65) / 0.08)
	v := [6]float64{h, m, gold, wood, autumn, cold}
	w.nodes[k] = v
	return v
}

// At samples terrain and theme at a world pixel, bilinear between grid nodes so hills stay smooth.
func (w *World) At(wx, wy int) (art.Sample, Theme) {
	return w.AtF(float64(wx), float64(wy))
}

func (w *World) AtF(fx, fy float64) (art.Sample, Theme) {
	gx, gy := int(math.Floor(fx/grid)), int(math.Floor(fy/grid))
	tx, ty := fx/grid-float64(gx), fy/grid-float64(gy)
	if gx != w.lastGX || gy != w.lastGY || !w.lastOK {
		// neighbouring samples mostly share a grid cell, so keep its four corners rather than hash them again
		w.corners = [4][6]float64{w.node(gx, gy), w.node(gx+1, gy), w.node(gx, gy+1), w.node(gx+1, gy+1)}
		w.lastGX, w.lastGY, w.lastOK = gx, gy, true
	}
	a, b, c, d := &w.corners[0], &w.corners[1], &w.corners[2], &w.corners[3]
	lerp := func(i int) float64 {
		top := a[i] + (b[i]-a[i])*tx
		bot := c[i] + (d[i]-c[i])*tx
		return top + (bot-top)*ty
	}
	h, m := lerp(0), lerp(1)
	th := Theme{lerp(2), lerp(3), lerp(4), lerp(5)}
	s := art.Sample{H: h, WaterH: SeaLevel, Lush: clamp01((m-0.35)*2.5 + th.Wood*0.15), Gold: th.Gold, Kind: art.KGrass}
	ix, iy := int(math.Floor(fx)), int(math.Floor(fy))
	switch {
	case h < 3.5+art.Noise(w.Seed+3, float64(ix)/9, float64(iy)/7)*2:
		s.Kind = art.KSand
	case h > 85:
		s.Kind = art.KRock
	case m > 0.56:
		s.Kind = art.KMeadow
	}
	if h < SeaLevel {
		// the heart of a cold region freezes its still water; a ragged threshold gives an uneven ice edge
		if th.Cold+(art.Noise(w.Seed+25, fx/30, fy/30)-0.5)*0.2 > 0.7 {
			s.H, s.Kind = SeaLevel, art.KIce
		}
		return s, th
	}
	// the snowline drops from the highest peaks to ordinary hilltops as the cold deepens
	line := 95 - 75*th.Cold + (art.Noise(w.Seed+24, fx/50, fy/50)-0.5)*14
	s.Snow = clamp01((h-line)/2 + 0.5) // a narrow dithered band: wider read as speckle where snow meets grass
	if s.Snow > art.Bayer(ix, iy) && s.Kind != art.KSand {
		s.Kind = art.KSnow
	} else if s.Kind != art.KSand && h < line+3 {
		s.Frost = clamp01(1 - (line-h)/16) // the snow fades in rather than starting at a line
	}
	return s, th
}

func (w *World) Sample(wx, wy int) art.Sample { s, _ := w.At(wx, wy); return s }

// Depth is how deep the water is at a point; ≤0 means dry land.
func (w *World) Depth(fx, fy float64) float64 {
	s, _ := w.AtF(fx, fy)
	return s.WaterH - s.H
}

// DepthSurface is Depth and Surface from one sample.
func (w *World) DepthSurface(fx, fy float64) (depth, surface float64) {
	s, _ := w.AtF(fx, fy)
	return s.WaterH - s.H, math.Max(s.H, s.WaterH)
}

// Surface is what the walker stands on: ground, or the water surface when wading.
func (w *World) Surface(fx, fy float64) float64 {
	s, _ := w.AtF(fx, fy)
	return math.Max(s.H, s.WaterH)
}

// Spawn starts the walk beside the landmark nearest the origin, so trails lead off from the first frame.
func (w *World) Spawn() (float64, float64) {
	for r := 0; r < 12; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				if max(abs(cx), abs(cy)) != r {
					continue
				}
				l := w.Landmark(cx, cy)
				if l.Kind == LNone || l.Kind == LCairn || len(w.Segments(l.X-40, l.Y-40, l.X+40, l.Y+40)) == 0 {
					continue
				}
				// inside the clearing, clear of the signpost, so the first frame is open ground
				for _, o := range [][2]float64{{0, 22}, {-18, 14}, {18, -14}, {-22, 0}, {22, 0}, {0, 40}, {-36, 20}, {36, 20}} {
					if x, y := l.X+o[0], l.Y+o[1]; w.Depth(x, y) < -3 && !w.underCanopy(x, y, l) {
						return x, y
					}
				}
			}
		}
	}
	for r := 0.0; r < 20000; r += 24 {
		for a := 0.0; a < 2*math.Pi; a += 0.3 {
			x, y := r*math.Cos(a), r*math.Sin(a)
			if w.Depth(x, y) < -3 && math.Abs(w.Surface(x+8, y)-w.Surface(x-8, y)) < 4 && !w.underCanopy(x, y, Landmark{}) {
				return x, y
			}
		}
	}
	return 0, 0
}

func abs(v int) int {
	if v < 0 {
		return -v
	}
	return v
}

// underCanopy reports a tree standing just in front of (x,y), whose crown would hide the walker on the first frame.
func (w *World) underCanopy(x, y float64, l Landmark) bool {
	for _, t := range l.Things() {
		if (t.Kind == GiantOak || t.Kind == Maple) && math.Abs(float64(t.WX)-x) < 30 && float64(t.WY)-y > -6 && float64(t.WY)-y < 70 {
			return true // a landmark's own crowns: the giant oak, the ring of maples
		}
	}
	for cy := floorDiv(int(y)-6, CellH); cy <= floorDiv(int(y)+55, CellH); cy++ {
		for cx := floorDiv(int(x)-20, CellW); cx <= floorDiv(int(x)+20, CellW); cx++ {
			t := w.Cell(cx, cy)
			if (t.Kind == Broadleaf || t.Kind == Conifer) && math.Abs(float64(t.WX)-x) < 16 && float64(t.WY)-y > -6 && float64(t.WY)-y < 50 {
				return true
			}
		}
	}
	return false
}
