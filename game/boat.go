package game

import (
	"math"

	"prowalk/art"

	"prowalk/sound"
	"prowalk/world"
)

const (
	boatReach  = 40          // from the shore end of a dock you can step into its boat
	boatHome   = 500         // farther than this from an empty boat and it is back at its dock
	rowPace    = 0.8         // rowing speed relative to walking on the flat
	strokeLen  = 14.0        // px of water per oar stroke
	boatAgain  = 4 * 60 * 60 // the idle walker waits this long before taking another boat
	shoreDepth = 0.4         // shallower than this and the boat grounds
)

// Boat is a dock's rowboat once the walker has used it; until then it is just a moored thing in the chunk.
type Boat struct {
	home       world.Thing
	X, Y       float64
	strokes    float64
	FacingLeft bool
}

// reachableBoat is a boat the walker could step into: one beached where we left it, or one moored at a dock.
func (g *Game) reachableBoat() (world.Thing, bool) {
	p := &g.Player
	if b := g.boat; b != nil {
		return b.home, math.Hypot(b.X-p.X, b.Y-p.Y) < boatReach
	}
	return g.mooredBoat()
}

// mooredBoat finds a dock's boat in reach straight from the world, so it works before any chunk is baked.
func (g *Game) mooredBoat() (world.Thing, bool) {
	p := &g.Player
	for cy := floorDiv(int(p.Y)-boatReach, world.DockH); cy <= floorDiv(int(p.Y)+boatReach, world.DockH); cy++ {
		for cx := floorDiv(int(p.X)-boatReach, world.DockW); cx <= floorDiv(int(p.X)+boatReach, world.DockW); cx++ {
			if _, bt, ok := g.World.Dock(cx, cy); ok && math.Hypot(float64(bt.WX)-p.X, float64(bt.WY)-p.Y) < boatReach {
				return bt, true
			}
		}
	}
	return world.Thing{}, false
}

func (g *Game) board() bool {
	t, ok := g.reachableBoat()
	if !ok {
		return false
	}
	if g.boat == nil {
		g.boat = &Boat{home: t, X: float64(t.WX), Y: float64(t.WY)}
	}
	p := &g.Player
	p.X, p.Y, p.Rowing, p.Wading, p.Moving = g.boat.X, g.boat.Y, true, false, false
	return true
}

// row moves the boat one tick; running aground on a shore steps the walker out onto it.
func (g *Game) row(dx, dy float64) {
	p, b := &g.Player, g.boat
	l := math.Hypot(dx, dy)
	if l < 0.01 {
		p.Moving = false
		p.pace += (0 - p.pace) * 0.05 // the boat glides to a stop
		if p.pace < 0.05 {
			return
		}
		dx, dy, l = math.Cos(g.rowDir), math.Sin(g.rowDir), 1
	} else {
		g.rowDir = math.Atan2(dy, dx)
		p.pace += (rowPace - p.pace) * 0.04
		p.Moving = true
	}
	ux, uy := dx/l, dy/l
	p.face(ux, uy)
	v := baseSpeed * p.pace
	nx, ny := p.X+ux*v, p.Y+uy*v
	if g.World.Depth(nx+ux*8, ny+uy*8) < shoreDepth {
		if p.Moving {
			g.disembark(ux, uy)
		}
		return
	}
	before := b.strokes
	b.strokes += v / strokeLen
	if math.Floor(b.strokes) != math.Floor(before) {
		g.Steps = append(g.Steps, sound.Oar)
	}
	p.X, p.Y, b.X, b.Y = nx, ny, nx, ny
	b.FacingLeft = ux < 0
}

// disembark leaves the boat beached at the shore and puts the walker on the first firm ground ahead.
func (g *Game) disembark(ux, uy float64) {
	p := &g.Player
	for d := 8.0; d <= 24; d += 2 {
		x, y := p.X+ux*d, p.Y+uy*d
		if g.World.Depth(x, y) < 0.5 {
			p.X, p.Y = x, y
			break
		}
	}
	p.Rowing, p.Moving, p.pace = false, false, 0.3
	p.Wading = g.World.Depth(p.X, p.Y) > 0
	g.boatCool = boatAgain
	if g.stranded() {
		g.boatCool = 0 // landed on an islet: the idle walker may push off again straight away
	}
}

// updateBoat sends an empty boat home once it is out of sight, and lets the idle walker take a boat across open water now and then.
func (g *Game) updateBoat(in Input) bool {
	p := &g.Player
	if g.boatCool > 0 {
		g.boatCool--
	}
	if b := g.boat; b != nil && !p.Rowing && math.Hypot(b.X-p.X, b.Y-p.Y) > boatHome {
		g.boat = nil
	}
	if in.Sit && !p.Rowing && !p.Sitting && !p.Climbing && g.board() {
		g.Wandering = false
		return true
	}
	if g.Wandering && !p.Rowing && g.boatCool == 0 {
		if t, ok := g.reachableBoat(); ok {
			fx, fy := p.X, p.Y
			if g.board() {
				_, _, ux, uy := dockShore(t)
				if b := g.boat; !same(t, b.home) || math.Hypot(b.X-float64(t.WX), b.Y-float64(t.WY)) > 2 {
					ux, uy = b.X-fx, b.Y-fy // a beached boat: push off away from the shore we stood on
				}
				g.rowDir = math.Atan2(uy, ux) // straight out, then ease onto the journey
				return true
			}
		}
	}
	return false
}

// dockShore is where a dock meets the land, and the way it points out over the water.
func dockShore(t world.Thing) (x, y, ux, uy float64) {
	d := [4][2]float64{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}[t.Var%4]
	x, y = float64(t.WX), float64(t.WY)
	if t.Var%4 == 1 {
		y -= art.DockLen
	}
	return x, y, d[0], d[1]
}

// wanderToDock steers the idle walker to a nearby dock that points the way it is journeying, so now and then it takes the boat.
func (g *Game) wanderToDock() (dx, dy float64, ok bool) {
	if g.boatCool > 0 || g.dockCool > 0 || g.boat != nil {
		return 0, 0, false
	}
	j, p := g.Wander.Journey, &g.Player
	var t world.Thing
	found, best := false, 200.0
	for cy := floorDiv(int(p.Y-200), world.DockH); cy <= floorDiv(int(p.Y+200), world.DockH); cy++ {
		for cx := floorDiv(int(p.X-200), world.DockW); cx <= floorDiv(int(p.X+200), world.DockW); cx++ {
			dk, _, ok := g.World.Dock(cx, cy)
			if !ok {
				continue
			}
			x, y, ux, uy := dockShore(dk)
			if d := math.Hypot(x-p.X, y-p.Y); d < best && ux*math.Cos(j)+uy*math.Sin(j) > 0.3 {
				t, found, best = dk, true, d
			}
		}
	}
	if !found {
		return 0, 0, false
	}
	x, y, _, _ := dockShore(t)
	return x - g.Player.X, y - g.Player.Y, true
}
