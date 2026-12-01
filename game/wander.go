package game

import (
	"math"

	"prowalk/art"
	"prowalk/world"
)

// Wander steers like an unhurried hiker: a slowly drifting goal direction, bent locally around deep water and steep ground.
type Wander struct {
	Journey    float64 // the long-range bearing: trails are taken only when they go roughly this way
	jx, jy     float64
	jTicks     int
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
	wd.Journey += (art.Noise(98, wd.t/20000, 0) - 0.5) * 0.0006
	// each minute, check the journey is actually going somewhere; if water or trails keep turning us back, pick a new bearing
	if wd.jTicks++; wd.jTicks >= 3600 {
		if (p.X-wd.jx)*math.Cos(wd.Journey)+(p.Y-wd.jy)*math.Sin(wd.Journey) < 500 {
			wd.Journey += math.Copysign(math.Pi/2, art.Noise(97, wd.t/3600, 0)-0.5) // a quarter turn, never a reversal
		}
		wd.jx, wd.jy, wd.jTicks = p.X, p.Y, 0
	}
	wd.Desire += (art.Noise(99, wd.t/900, 0) - 0.5) * 0.004
	wd.Desire += math.Remainder(wd.Journey-wd.Desire, 2*math.Pi) * 0.002
	// stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
	if wd.checkTicks++; wd.checkTicks >= 600 {
		if (p.X-wd.checkX)*math.Cos(wd.Desire)+(p.Y-wd.checkY)*math.Sin(wd.Desire) < 150 {
			wd.Desire += math.Pi / 2
		}
		wd.checkX, wd.checkY, wd.checkTicks = p.X, p.Y, 0
	}
	// trails pull the goal: step onto a nearby one, then follow it the way we were already heading
	if qx, qy, tx, ty, ok := w.NearestOnTrail(p.X, p.Y, 90); ok && math.Abs(tx*math.Cos(wd.Journey)+ty*math.Sin(wd.Journey)) > 0.3 {
		if tx*math.Cos(wd.Journey)+ty*math.Sin(wd.Journey) < 0 {
			tx, ty = -tx, -ty
		}
		if d := math.Hypot(qx-p.X, qy-p.Y); d > 3 {
			tx, ty = tx+(qx-p.X)/d*0.8, ty+(qy-p.Y)/d*0.8
		}
		wd.Desire = math.Atan2(ty, tx)
	}
	best, bestCost := wd.Heading, math.Inf(1)
	here := w.Surface(p.X, p.Y)
	deep := math.Max(world.WadeDepth, w.Depth(p.X, p.Y))
	for i := -12; i <= 12; i++ { // nearly a full circle, so a dead end can always be turned out of
		a := wd.Heading + float64(i)*0.25
		ux, uy := math.Cos(a), math.Sin(a)
		cost := angDiff(a, wd.Desire)*1.2 + angDiff(a, wd.Heading)*0.8
		for _, d := range []float64{12, 28, 48} {
			x, y := p.X+ux*d, p.Y+uy*d
			dep := w.Depth(x, y)
			if dep >= deep {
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
