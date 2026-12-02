package game

import (
	"math"

	"prowalk/world"
)

const (
	detourCell  = 8  // px per search cell
	detourR     = 64 // search radius in cells (~500 px)
	detourAhead = 160
)

// detour turns a held direction that water is blocking into a walk around it, so holding a key never just grinds a shore.
func (g *Game) detour(dx, dy float64) (float64, float64) {
	p := &g.Player
	ang := math.Atan2(dy, dx)
	if len(g.route) > 0 && angDiff(ang, g.routeAng) < 0.8 {
		wp := g.route[0]
		d := math.Hypot(wp[0]-p.X, wp[1]-p.Y)
		if d < 6 {
			g.route, g.routeBest, g.routeStall = g.route[1:], math.Inf(1), 0
			if len(g.route) == 0 {
				return dx, dy
			}
			wp = g.route[0]
		}
		// a waypoint we can't get closer to (deep water between cells) abandons the route for the shore walk
		if d < g.routeBest-0.5 {
			g.routeBest, g.routeStall = d, 0
		} else if g.routeStall++; g.routeStall > 60 {
			g.route = nil
			g.startHug(ang)
			return dx, dy
		}
		return wp[0] - p.X, wp[1] - p.Y
	}
	g.route = nil
	if angDiff(ang, g.blockAng) > 0.3 {
		g.blockAng, g.blockX, g.blockY, g.blockT, g.hug = ang, p.X, p.Y, 0, 0
	}
	if g.hug != 0 {
		// wall-following: keep the water on one side, sweeping from just toward it; leave once the held way is
		// open again and we are further along it than where the shore walk began, so it never ping-pongs
		ux, uy := math.Cos(ang), math.Sin(ang)
		if p.X*ux+p.Y*uy > g.hugFrom+20 && g.dry(p.X, p.Y, ang) {
			g.hug = 0
			return dx, dy
		}
		here := g.World.Depth(p.X, p.Y)
		for _, lim := range []float64{0, world.WadeDepth - 0.3} {
			start := g.hugDir - g.hug*math.Pi/2
			for a := 0.0; a < 2*math.Pi; a += 0.15 {
				h := start + g.hug*a
				// the very next step must be one Step will take, or a pool's edge can hold us forever
				first := g.World.Depth(p.X+math.Cos(h), p.Y+math.Sin(h)) < math.Max(world.WadeDepth-0.3, here)
				if first && g.clear(p.X, p.Y, h, lim) {
					g.hugDir = h
					return math.Cos(h), math.Sin(h)
				}
			}
		}
	}
	// long wades are slow and the board says go around; after a few seconds in the water look for dry ground ahead
	if p.Wading {
		if g.wadeT++; g.wadeT == 180 {
			if r := planDetour(g.World, p.X, p.Y, math.Cos(ang), math.Sin(ang), 0); r != nil && len(r) < 60 {
				g.route, g.routeAng, g.routeBest, g.routeStall = r, ang, math.Inf(1), 0
			}
		}
	} else {
		g.wadeT = 0
	}
	if g.blockT++; g.blockT < 90 {
		return dx, dy
	}
	ux, uy := math.Cos(ang), math.Sin(ang)
	if (p.X-g.blockX)*ux+(p.Y-g.blockY)*uy < 10 {
		g.route, g.routeAng, g.routeBest, g.routeStall = planDetour(g.World, p.X, p.Y, ux, uy, world.WadeDepth-0.5), ang, math.Inf(1), 0
		if g.route == nil && g.hug == 0 {
			g.startHug(ang) // too wide to see round: walk the shore
		}
	}
	g.blockX, g.blockY, g.blockT = p.X, p.Y, 0
	return dx, dy
}

// startHug begins a shore walk on whichever side opens up sooner.
func (g *Game) startHug(ang float64) {
	p := &g.Player
	g.hug = 1
	for a := 0.0; a <= math.Pi; a += 0.15 {
		if g.dry(p.X, p.Y, ang-a) && !g.dry(p.X, p.Y, ang+a) {
			g.hug = -1
			break
		}
		if g.dry(p.X, p.Y, ang+a) {
			break
		}
	}
	g.hugDir, g.hugFrom = ang, p.X*math.Cos(ang)+p.Y*math.Sin(ang)
}

func (g *Game) dry(x, y, a float64) bool { return g.clear(x, y, a, 0) }

// clear reports whether a few steps along heading a stay in water no deeper than lim.
func (g *Game) clear(x, y, a, lim float64) bool {
	for _, d := range []float64{6, 14, 24} {
		if g.World.Depth(x+math.Cos(a)*d, y+math.Sin(a)*d) > lim {
			return false
		}
	}
	return true
}

// planDetour breadth-first searches a coarse grid, through water no deeper than maxDepth, for the nearest spot well ahead in the held direction.
func planDetour(w *world.World, x0, y0, ux, uy, maxDepth float64) [][2]float64 {
	const n = 2*detourR + 1
	from := make([]int32, n*n)
	for i := range from {
		from[i] = -1
	}
	pos := func(i int) (float64, float64) {
		return x0 + float64(i%n-detourR)*detourCell, y0 + float64(i/n-detourR)*detourCell
	}
	start := detourR*n + detourR
	from[start] = int32(start)
	queue := []int{start}
	for len(queue) > 0 {
		c := queue[0]
		queue = queue[1:]
		cx, cy := pos(c)
		if (cx-x0)*ux+(cy-y0)*uy >= detourAhead {
			var path [][2]float64
			for ; c != start; c = int(from[c]) {
				x, y := pos(c)
				path = append([][2]float64{{x, y}}, path...)
			}
			return path
		}
		gx, gy := c%n, c/n
		for _, o := range [8][2]int{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}} {
			nx, ny := gx+o[0], gy+o[1]
			if nx < 0 || ny < 0 || nx >= n || ny >= n {
				continue
			}
			ni := ny*n + nx
			if from[ni] >= 0 {
				continue
			}
			from[ni] = int32(c)
			if x, y := pos(ni); w.Depth(x, y) <= maxDepth {
				queue = append(queue, ni)
			}
		}
	}
	return nil // too wide: the caller follows the shore instead
}
