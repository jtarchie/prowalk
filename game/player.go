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

func groundPace(s art.Sample) float64 {
	switch s.Kind {
	case art.KSnow:
		if s.H > 60 {
			return 0.7 // deep snow up high
		}
		return 0.8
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
	View    View
	Sitting bool
	Lift    int // pixels raised while sitting on a bench
	Rowing  bool
	ux, uy  float64 // last walking direction, for gliding on ice
}

// View is which way the walker's sprite faces; Side is mirrored by Facing.
type View uint8

const (
	Front View = iota
	Back
	Side
)

// face picks the view from the dominant axis; the 1.4 margin stops diagonals flickering between views.
func (p *Player) face(ux, uy float64) {
	ax, ay := math.Abs(ux), math.Abs(uy)
	switch {
	case ay > ax*1.4:
		p.View = Front
		if uy < 0 {
			p.View = Back
		}
	case ax > ay*1.4:
		p.View = Side
	case p.View != Side && (uy < 0) != (p.View == Back):
		p.View = Side // reversed vertically on a diagonal
	}
	if ax > 0.05 {
		p.Facing = math.Copysign(1, ux)
	}
}

// Step moves the walker one tick; dx, dy is the wanted direction (any length).
func (p *Player) Step(w *world.World, dx, dy float64, run bool) {
	l := math.Hypot(dx, dy)
	p.Wading = w.Depth(p.X, p.Y) > 0
	s, _ := w.AtF(p.X, p.Y)
	ice := s.Kind == art.KIce
	ease := 0.08
	if ice {
		ease = 0.015 // ice: slow to get going, slower to stop
	}
	gliding := false
	if l < 0.01 {
		p.Moving = false
		if !ice || p.pace < 0.08 || (p.ux == 0 && p.uy == 0) {
			p.pace += (0 - p.pace) * 0.2
			return
		}
		dx, dy, l, gliding = p.ux, p.uy, 1, true // glide on in the last direction
		p.pace += (0 - p.pace) * ease
	}
	ux, uy := dx/l, dy/l
	p.face(ux, uy) // face the intended way even when the shore blocks the step
	here := w.Surface(p.X, p.Y)
	p.Climb = (w.Surface(p.X+ux*4, p.Y+uy*4) - here) / 4
	target := Pace(p.Climb)
	switch {
	case p.Wading:
		target *= 0.5
	case w.PathDist(p.X, p.Y) < w.PathWidth(p.X, p.Y)+1:
		target *= 1.1 // trails are a little quicker underfoot
	default:
		target *= groundPace(s)
	}
	if run {
		target *= 2
	}
	// ease toward the target so pace changes feel like breathing, not gear shifts
	if !gliding {
		p.pace += (target - p.pace) * ease
	}
	p.ux, p.uy = ux, uy
	v := baseSpeed * p.pace
	nx, ny := p.X+ux*v, p.Y+uy*v
	// a step that leaves the water shallower is always allowed, so a shelf right at the wading limit can't trap the walker
	deep := math.Max(world.WadeDepth-0.3, w.Depth(p.X, p.Y)) // stop short of the wading limit, so the walker never parks on its edge
	switch {
	case w.Depth(nx, ny) < deep:
	case w.Depth(nx, p.Y) < deep: // slide along the shore instead of stopping dead
		ny = p.Y
	case w.Depth(p.X, ny) < deep:
		nx = p.X
	case p.Wading:
		// blocked in water: feet find the shallows, so no shelf can hold the walker
		best := w.Depth(p.X, p.Y)
		nx, ny = p.X, p.Y
		for a := 0.0; a < 2*math.Pi; a += math.Pi / 8 {
			x, y := p.X+math.Cos(a)*v, p.Y+math.Sin(a)*v
			if d := w.Depth(x, y); d < best {
				best, nx, ny = d, x, y
			}
		}
	default:
		p.Moving = false
		return
	}
	if !gliding { // gliding: feet still, no steps
		p.dist += math.Hypot(nx-p.X, ny-p.Y)
	}
	p.X, p.Y = nx, ny
	p.Moving = !gliding
}

// Frame picks the walker sprite frame from the view and walk cycle.
func (p *Player) Frame() string {
	if p.Sitting || p.Rowing {
		return "sit"
	}
	still := map[View]string{Front: "front", Back: "back", Side: "side"}[p.View]
	if !p.Moving {
		return still
	}
	stride := 9.0
	if p.Climb > 0.2 {
		stride = 7 // shorter steps uphill
	}
	step := int(p.dist/stride) % 4
	cycle := map[View][4]string{
		Front: {"frontA", "front", "frontB", "front"},
		Back:  {"backA", "back", "backB", "back"},
		Side:  {"walkA", "side", "walkB", "side"},
	}[p.View]
	return cycle[step]
}
