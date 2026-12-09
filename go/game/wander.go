package game

import (
	"cmp"
	"math"
	"slices"

	"prowalk/art"
	"prowalk/world"
)

// Wander steers like an unhurried hiker: a slowly drifting goal direction, bent locally around deep water and steep ground.
type Wander struct {
	Journey    float64 // the long-range bearing: trails are taken only when they go roughly this way
	jx, jy     float64
	jTicks     int
	side       float64 // -1, 0 or +1: which quarter-turn off the base bearing a stalled journey has taken
	Heading    float64
	Desire     float64
	t          float64
	checkX     float64
	checkY     float64
	checkTicks int
	sx, sy, sh float64       // where the stall watchdog last looked, and the heading then
	past       [3][2]float64 // where it was at its last three looks, 10 s apart
	pi, seen   int
	stallT     int
	escape     int  // ticks left committed to an open way out, ignoring trails
	Stalled    bool // the watchdog fired this tick: the game drops any dock or ladder it was steering for
}

func angDiff(a, b float64) float64 { return math.Abs(math.Remainder(a-b, 2*math.Pi)) }

func (wd *Wander) Dir(w *world.World, p *Player) (float64, float64) {
	wd.t++
	// the journey hangs off a base bearing that turns once an hour; stalls step a quarter turn to one side, then the other, never back
	if wd.jTicks++; wd.jTicks >= 3600 {
		switch {
		case (p.X-wd.jx)*math.Cos(wd.Journey)+(p.Y-wd.jy)*math.Sin(wd.Journey) >= 500:
			wd.side = 0
		case wd.side == 0:
			wd.side = math.Copysign(1, art.Noise(97, wd.t/3600, 0)-0.5)
		default:
			wd.side = -wd.side
		}
		wd.jx, wd.jy, wd.jTicks = p.X, p.Y, 0
	}
	target := wd.t/(60*3600)*2*math.Pi + wd.side*math.Pi/2
	wd.Journey += math.Remainder(target-wd.Journey, 2*math.Pi) * 0.01
	wd.Desire += (art.Noise(99, wd.t/900, 0) - 0.5) * 0.004
	wd.Desire += math.Remainder(wd.Journey-wd.Desire, 2*math.Pi) * 0.002
	// stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
	if wd.checkTicks++; wd.checkTicks >= 600 {
		if (p.X-wd.checkX)*math.Cos(wd.Desire)+(p.Y-wd.checkY)*math.Sin(wd.Desire) < 150 {
			wd.Desire += math.Pi / 2
		}
		wd.checkX, wd.checkY, wd.checkTicks = p.X, p.Y, 0
	}
	// watchdog: barely moved in 10 s (circling a trail fork, pinned at a wading limit) means commit to the most open way for a while
	if wd.stallT++; wd.stallT >= 600 {
		// a real 10 s walk covers ~480 px; contour circles span 70–90 px, and any loop turns the heading a full circle
		// and out-and-back: under 120 px from where it was 30 s ago
		back := wd.past[wd.pi]
		if math.Hypot(p.X-wd.sx, p.Y-wd.sy) < 80 || math.Abs(wd.Heading-wd.sh) > 2*math.Pi ||
			(wd.seen >= 3 && math.Hypot(p.X-back[0], p.Y-back[1]) < 120) {
			wd.Desire, wd.escape, wd.Stalled = openWay(w, p, wd.Journey), 300, true
		}
		wd.sx, wd.sy, wd.sh, wd.stallT = p.X, p.Y, wd.Heading, 0
		wd.past[wd.pi], wd.pi, wd.seen = [2]float64{p.X, p.Y}, (wd.pi+1)%3, wd.seen+1
	}
	if wd.escape > 0 {
		wd.escape--
	} else if qx, qy, tx, ty, ok := w.NearestOnTrail(p.X, p.Y, 90); ok && math.Abs(tx*math.Cos(wd.Journey)+ty*math.Sin(wd.Journey)) > 0.3 {
		// trails pull the goal: step onto a nearby one, then follow it the way we were already heading
		if tx*math.Cos(wd.Journey)+ty*math.Sin(wd.Journey) < 0 {
			tx, ty = -tx, -ty
		}
		if d := math.Hypot(qx-p.X, qy-p.Y); d > 3 {
			tx, ty = tx+(qx-p.X)/d*0.8, ty+(qy-p.Y)/d*0.8
		}
		wd.Desire = math.Atan2(ty, tx)
	}
	best, bestCost := wd.Heading, math.Inf(1)
	hereDepth, here := w.DepthSurface(p.X, p.Y)
	deep := math.Max(stepDeep, hereDepth) // the same limit Step walks to, or it aims where it can't go
	pull := 1.2
	if wd.escape > 0 {
		pull = 4 // escaping: the way out beats slope and habit
	}
	// nearly a full circle of bearings, so a dead end can always be turned out of; tried cheapest-turn first, since
	// probes only add cost and a bearing whose turn alone already loses needs no probing
	var cands [25]struct {
		a, base float64
		i       int
	}
	for i := range cands {
		a := wd.Heading + float64(i-12)*0.25
		cands[i].a, cands[i].i = a, i
		cands[i].base = angDiff(a, wd.Desire)*pull + angDiff(a, wd.Heading)*0.8
	}
	slices.SortFunc(cands[:], func(x, y struct {
		a, base float64
		i       int
	}) int {
		if c := cmp.Compare(x.base, y.base); c != 0 {
			return c
		}
		return cmp.Compare(x.i, y.i)
	})
	bestI := -1
	for _, c := range cands {
		if c.base > bestCost || (c.base == bestCost && c.i > bestI) {
			break // sorted: no later bearing can beat (or tie ahead of) the best
		}
		ux, uy := math.Cos(c.a), math.Sin(c.a)
		cost := c.base
		for _, d := range [4]float64{2, 12, 28, 48} { // 2: the very next step, or a sheer shelf at the shore pins us
			dep, surf := w.DepthSurface(p.X+ux*d, p.Y+uy*d)
			if dep >= deep {
				cost += 600 / d
				break
			}
			if dep > 0 {
				cost += 2 // wading is allowed but a hiker prefers dry feet, and it halves the pace
			}
			cost += math.Abs(surf-here) / d * 1.5
		}
		if cost < bestCost || (cost == bestCost && c.i < bestI) {
			best, bestCost, bestI = c.a, cost, c.i
		}
	}
	diff := math.Remainder(best-wd.Heading, 2*math.Pi)
	wd.Heading += math.Max(-0.05, math.Min(0.05, diff))
	return math.Cos(wd.Heading), math.Sin(wd.Heading)
}

// openWay is the bearing with the longest run of walkable ground, leaning toward the journey.
func openWay(w *world.World, p *Player, journey float64) float64 {
	best, bestScore := journey, math.Inf(-1)
	for i := range 16 {
		a := float64(i) * math.Pi / 8
		reach := 0.0
		for d := 8.0; d <= 160; d += 8 {
			dep := w.Depth(p.X+math.Cos(a)*d, p.Y+math.Sin(a)*d)
			if dep >= stepDeep {
				break
			}
			reach = d
			if dep > 0 {
				reach -= 4 // dry beats wading
			}
		}
		if s := reach + 40*math.Cos(a-journey); s > bestScore {
			best, bestScore = a, s
		}
	}
	return best
}
