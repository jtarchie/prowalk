package game

import (
	"math"

	"prowalk/art"
	"prowalk/world"
)

// Wander steers like an unhurried hiker: a slowly drifting goal direction, bent locally around deep water and steep ground.
type Wander struct {
	Heading    float64
	Desire     float64
	t          float64
	checkX     float64
	checkY     float64
	checkTicks int
}

func angDiff(a, b float64) float64 { return math.Abs(math.Remainder(a-b, 2*math.Pi)) }

func (wd *Wander) Dir(w *world.World, p *Player) (float64, float64) {
	wd.t++
	wd.Desire += (art.Noise(99, wd.t/900, 0) - 0.5) * 0.004
	// stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
	if wd.checkTicks++; wd.checkTicks >= 600 {
		if (p.X-wd.checkX)*math.Cos(wd.Desire)+(p.Y-wd.checkY)*math.Sin(wd.Desire) < 150 {
			wd.Desire += math.Pi / 2
		}
		wd.checkX, wd.checkY, wd.checkTicks = p.X, p.Y, 0
	}
	// trails pull the goal: step onto a nearby one, then follow it the way we were already heading
	if qx, qy, tx, ty, ok := w.NearestOnTrail(p.X, p.Y, 90); ok {
		if tx*math.Cos(wd.Heading)+ty*math.Sin(wd.Heading) < 0 {
			tx, ty = -tx, -ty
		}
		if d := math.Hypot(qx-p.X, qy-p.Y); d > 3 {
			tx, ty = tx+(qx-p.X)/d*0.8, ty+(qy-p.Y)/d*0.8
		}
		wd.Desire = math.Atan2(ty, tx)
	}
	best, bestCost := wd.Heading, math.Inf(1)
	here := w.Surface(p.X, p.Y)
	for i := -8; i <= 8; i++ {
		a := wd.Heading + float64(i)*0.25
		ux, uy := math.Cos(a), math.Sin(a)
		cost := angDiff(a, wd.Desire)*1.2 + angDiff(a, wd.Heading)*0.8
		for _, d := range []float64{12, 28, 48} {
			x, y := p.X+ux*d, p.Y+uy*d
			dep := w.Depth(x, y)
			if dep >= world.WadeDepth {
				cost += 600 / d
				break
			}
			if dep > 0 {
				cost += 0.8 // wading is allowed but a hiker prefers dry feet
			}
			cost += math.Abs(w.Surface(x, y)-here) / d * 1.5
		}
		if cost < bestCost {
			best, bestCost = a, cost
		}
	}
	diff := math.Remainder(best-wd.Heading, 2*math.Pi)
	wd.Heading += math.Max(-0.05, math.Min(0.05, diff))
	return math.Cos(wd.Heading), math.Sin(wd.Heading)
}
