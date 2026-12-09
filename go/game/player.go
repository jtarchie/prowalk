package game

import (
	"math"

	"prowalk/art"
	"prowalk/world"
)

const baseSpeed = 0.8 // world px per tick: about 48 px/s at 60 tps

// stepDeep is the deepest water a step goes into; wander plans to the same limit.
const stepDeep = world.WadeDepth - 0.3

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
	X, Y     float64
	pace     float64
	dist     float64 // distance walked, drives the walk cycle
	Facing   float64 // -1 left, +1 right
	Moving   bool
	Wading   bool
	Climb    float64 // current grade, for lean/stride
	View     View
	Sitting  bool
	Lift     int // pixels raised while sitting on a bench
	Rowing   bool
	Climbing bool    // on a ladder
	SlideX   float64 // drawn this far from where they are; eases to 0 after sitting or boarding moves them
	SlideY   float64
	ux, uy   float64 // last walking direction, for gliding on ice
	HX, HY   float64 // heading: the unit direction last walked or rowed
	sector   int     // which of 8 directions the sprite faces, 0 = toward the camera, clockwise on screen
}

// View is which way the walker's sprite faces; the side and three-quarter views are mirrored by Facing.
type View uint8

const (
	Front View = iota
	Back
	Side
	FrontSide // three-quarter, walking down and across
	BackSide  // three-quarter, walking up and across
)

func (v View) String() string { return [...]string{"front", "back", "side", "front3", "back3"}[v] }

// sectorViews maps the 8 sectors (0 = down-screen, then down-right, right… round to down-left) to a view and a side.
var sectorViews = [8]struct {
	v    View
	side float64
}{{Front, 0}, {FrontSide, 1}, {Side, 1}, {BackSide, 1}, {Back, 0}, {BackSide, -1}, {Side, -1}, {FrontSide, -1}}

// sectorHold is how far past a sector's edge a heading must swing before the view changes, as a fraction of 45°.
const sectorHold = 10.0 / 45

// Sector holds prev until clearly past the edge, because wander and detours steer at every angle.
func Sector(ux, uy float64, prev int) int {
	a := math.Atan2(ux, uy) // 0 = down-screen, π/2 = right
	if a < 0 {
		a += 2 * math.Pi
	}
	f := a / (math.Pi / 4)
	s := int(math.Round(f)) % 8
	if s != prev && prev >= 0 && math.Abs(math.Remainder(f-float64(prev), 8)) < 0.5+sectorHold {
		return prev
	}
	return s
}

// face turns the walker toward (ux,uy): one of 8 views, steadied so diagonals never flicker.
func (p *Player) face(ux, uy float64) {
	p.HX, p.HY = ux, uy
	p.sector = Sector(ux, uy, p.sector)
	sv := sectorViews[p.sector]
	p.View = sv.v
	if sv.side != 0 {
		p.Facing = sv.side
	} else if math.Abs(ux) > 0.05 {
		p.Facing = math.Copysign(1, ux)
	}
}

// Flip reports whether the walker's sprite is mirrored to face left.
func (p *Player) Flip() bool {
	if math.Hypot(p.SlideX, p.SlideY) > 2 {
		return p.Facing < 0
	}
	return p.View != Front && p.View != Back && p.Facing < 0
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
	deep := math.Max(stepDeep, w.Depth(p.X, p.Y)) // stop short of the wading limit, so the walker never parks on its edge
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

// settle moves the walker to (x,y) at once but draws them stepping across from where they were.
func (p *Player) settle(x, y float64) {
	p.SlideX, p.SlideY = p.SlideX+p.X-x, p.SlideY+p.Y-y
	if math.Abs(p.SlideX) > 0.5 {
		p.Facing = math.Copysign(1, -p.SlideX)
	}
	p.X, p.Y = x, y
}

// easeSlide closes the gap between where the walker is drawn and where they are, about a stride per few ticks.
func (p *Player) easeSlide() {
	if l := math.Hypot(p.SlideX, p.SlideY); l > 1.2 {
		p.SlideX, p.SlideY = p.SlideX*(l-1.2)/l, p.SlideY*(l-1.2)/l
	} else {
		p.SlideX, p.SlideY = 0, 0
	}
}

// Frame picks the walker sprite frame from the view and walk cycle.
func (p *Player) Frame() string {
	if l := math.Hypot(p.SlideX, p.SlideY); l > 2 {
		return []string{"walkA", "side", "walkB", "side"}[int(l/4)%4] // stepping over to the seat or into the boat
	}
	if p.Sitting || p.Rowing {
		return "sit"
	}
	if p.Climbing {
		return []string{"climb", "climbA"}[int(p.dist/6)%2]
	}
	still := map[View]string{Front: "front", Back: "back", Side: "side", FrontSide: "front3", BackSide: "back3"}[p.View]
	if !p.Moving {
		return still
	}
	stride := 9.0
	if p.Climb > 0.2 {
		stride = 7 // shorter steps uphill
	}
	step := int(p.dist/stride) % 4
	cycle := map[View][4]string{
		Front:     {"frontA", "front", "frontB", "front"},
		Back:      {"backA", "back", "backB", "back"},
		Side:      {"walkA", "side", "walkB", "side"},
		FrontSide: {"front3A", "front3", "front3B", "front3"},
		BackSide:  {"back3A", "back3", "back3B", "back3"},
	}[p.View]
	return cycle[step]
}
