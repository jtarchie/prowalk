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
		if math.Hypot(wp[0]-p.X, wp[1]-p.Y) < 6 {
			g.route = g.route[1:]
			if len(g.route) == 0 {
				return dx, dy
			}
			wp = g.route[0]
		}
		return wp[0] - p.X, wp[1] - p.Y
	}
	g.route = nil
	if angDiff(ang, g.blockAng) > 0.3 {
		g.blockAng, g.blockX, g.blockY, g.blockT = ang, p.X, p.Y, 0
	}
	if g.blockT++; g.blockT < 90 {
		return dx, dy
	}
	ux, uy := math.Cos(ang), math.Sin(ang)
	if (p.X-g.blockX)*ux+(p.Y-g.blockY)*uy < 10 {
		g.route, g.routeAng = planDetour(g.World, p.X, p.Y, ux, uy), ang
	}
	g.blockX, g.blockY, g.blockT = p.X, p.Y, 0
	return dx, dy
}

// planDetour breadth-first searches a coarse grid for the nearest wadeable spot well ahead in the held direction.
func planDetour(w *world.World, x0, y0, ux, uy float64) [][2]float64 {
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
			if x, y := pos(ni); w.Depth(x, y) < world.WadeDepth-0.5 {
				queue = append(queue, ni)
			}
		}
	}
	return nil // ponytail: a lake wider than the search just keeps the shore slide; boats will cover that
}
