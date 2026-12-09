package game

import (
	"math"

	"prowalk/sound"
	"prowalk/world"
)

const (
	climbPace   = 0.7 // along a ladder, against 0.35 scrambling up the bank beside it
	ladderReach = 6.0 // how close to a ladder's foot or top the walker must be to step on
	ladderAgain = 10 * 60
)

// ladderAt is a ladder whose foot or top is at (x,y).
func (g *Game) ladderAt(x, y float64) (world.Ladder, bool) {
	for cy := floorDiv(int(y)-40, world.LadH); cy <= floorDiv(int(y)+40, world.LadH); cy++ {
		for cx := floorDiv(int(x)-8, world.LadW); cx <= floorDiv(int(x)+8, world.LadW); cx++ {
			if l, ok := g.World.Ladder(cx, cy); ok && math.Abs(x-l.X) < ladderReach &&
				(math.Abs(y-l.Foot) < ladderReach || math.Abs(y-l.Top) < ladderReach) {
				return l, true
			}
		}
	}
	return world.Ladder{}, false
}

// tryLadder steps onto a ladder when the walker heads up it from the foot or down it from the top.
func (g *Game) tryLadder(dx, dy float64) bool {
	p := &g.Player
	l := math.Hypot(dx, dy)
	if l < 0.01 || math.Abs(dy)/l < 0.5 {
		return false
	}
	ld, ok := g.ladderAt(p.X, p.Y)
	if !ok {
		return false
	}
	switch {
	case dy < 0 && math.Abs(p.Y-ld.Foot) < ladderReach:
		g.climbK = 0
	case dy > 0 && math.Abs(p.Y-ld.Top) < ladderReach:
		g.climbK = 1
	default:
		return false
	}
	g.ladder, p.Climbing, p.Wading = ld, true, false
	p.View, p.HX, p.HY = Back, 0, math.Copysign(1, dy)
	g.climbDir = math.Copysign(1, -dy)
	return true
}

// climb moves the walker along the ladder; let go and they wait on the rung, and they step off at either end.
func (g *Game) climb(dy float64) {
	p, ld := &g.Player, g.ladder
	p.Moving = math.Abs(dy) > 0.3
	if !p.Moving {
		return
	}
	v := baseSpeed * climbPace
	g.climbK -= math.Copysign(v/float64(ld.H), dy)
	before := p.dist
	p.dist += v
	if math.Floor(p.dist/8) != math.Floor(before/8) {
		g.Steps = append(g.Steps, sound.Path) // a boot on a rung
	}
	switch {
	case g.climbK >= 1:
		p.Y, p.Climbing = ld.Top-ladderReach-1, false
		g.ladderCool = ladderAgain
	case g.climbK <= 0:
		p.Y, p.Climbing = ld.Foot+ladderReach+1, false
		g.ladderCool = ladderAgain
	default:
		p.Y = ld.Foot + (ld.Top-ld.Foot)*g.climbK
	}
	p.X = ld.X
}

// wanderToLadder steers the idle walker to a nearby ladder that goes the way it is journeying.
func (g *Game) wanderToLadder() (dx, dy float64, ok bool) {
	if g.ladderCool > 0 {
		return 0, 0, false
	}
	p, j := &g.Player, math.Sin(g.Wander.Journey)
	for cy := floorDiv(int(p.Y)-160, world.LadH); cy <= floorDiv(int(p.Y)+160, world.LadH); cy++ {
		for cx := floorDiv(int(p.X)-160, world.LadW); cx <= floorDiv(int(p.X)+160, world.LadW); cx++ {
			ld, has := g.World.Ladder(cx, cy)
			if !has {
				continue
			}
			x, y := ld.X, ld.Foot
			switch {
			case j < -0.3 && p.Y > ld.Foot: // heading up-screen from below
			case j > 0.3 && p.Y < ld.Top:
				y = ld.Top
			default:
				continue
			}
			if d := math.Hypot(x-p.X, y-p.Y); d < 160 {
				if d < ladderReach-1 {
					return 0, -j, true // at the end: start up (or down) the rungs
				}
				return x - p.X, y - p.Y, true
			}
		}
	}
	return 0, 0, false
}
