package game

import (
	"math"

	"prowalk/art"
	"prowalk/world"
)

const baseSpeed = 0.8 // world px per tick: about 48 px/s at 60 tps

// Pace maps grade (height gained per px walked) to a speed multiplier: climbs slow, descents help a little.
func Pace(grade float64) float64 {
	if grade < 0 {
		return 1 + 0.25*math.Min(1, -grade/0.6)
	}
	return 1 - 0.65*math.Min(1, grade/0.9)
}

func groundPace(k art.Kind) float64 {
	switch k {
	case art.KSand:
		return 0.85
	case art.KMeadow:
		return 0.92
	}
	return 1
}

type Player struct {
	X, Y    float64
	pace    float64
	dist    float64 // distance walked, drives the walk cycle
	Facing  float64 // -1 left, +1 right
	Moving  bool
	Wading  bool
	Climb   float64 // current grade, for lean/stride
	lastDir [2]float64
}

// Step moves the walker one tick; dx, dy is the wanted direction (any length).
func (p *Player) Step(w *world.World, dx, dy float64, run bool) {
	l := math.Hypot(dx, dy)
	p.Wading = w.Depth(p.X, p.Y) > 0
	if l < 0.01 {
		p.Moving = false
		p.pace += (0 - p.pace) * 0.2
		return
	}
	ux, uy := dx/l, dy/l
	here := w.Surface(p.X, p.Y)
	p.Climb = (w.Surface(p.X+ux*4, p.Y+uy*4) - here) / 4
	target := Pace(p.Climb)
	s, _ := w.AtF(p.X, p.Y)
	if p.Wading {
		target *= 0.5
	} else {
		target *= groundPace(s.Kind)
	}
	if run {
		target *= 2
	}
	// ease toward the target so pace changes feel like breathing, not gear shifts
	p.pace += (target - p.pace) * 0.08
	v := baseSpeed * p.pace
	nx, ny := p.X+ux*v, p.Y+uy*v
	switch {
	case w.Depth(nx, ny) < world.WadeDepth:
	case w.Depth(nx, p.Y) < world.WadeDepth: // slide along the shore instead of stopping dead
		ny = p.Y
	case w.Depth(p.X, ny) < world.WadeDepth:
		nx = p.X
	default:
		p.Moving = false
		return
	}
	p.dist += math.Hypot(nx-p.X, ny-p.Y)
	p.X, p.Y = nx, ny
	p.Moving = true
	if math.Abs(ux) > 0.2 {
		p.Facing = math.Copysign(1, ux)
	}
	p.lastDir = [2]float64{ux, uy}
}

// Frame picks the walker sprite frame from the walk cycle.
func (p *Player) Frame() string {
	if !p.Moving {
		if p.lastDir[1] > 0.5 || p.lastDir == [2]float64{} {
			return "front"
		}
		return "side"
	}
	stride := 9.0
	if p.Climb > 0.2 {
		stride = 7 // shorter steps uphill
	}
	return []string{"walkA", "side", "walkB", "side"}[int(p.dist/stride)%4]
}
