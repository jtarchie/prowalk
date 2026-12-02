package game

import (
	"math"
	"testing"

	"prowalk/world"
)

func ladderGame(t *testing.T) (*Game, world.Ladder) {
	g := New(7)
	g.Wandering = false
	for r := 0; r < 20; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				if l, ok := g.World.Ladder(cx, cy); ok {
					return g, l
				}
			}
		}
	}
	t.Fatal("no ladder near the origin")
	return nil, world.Ladder{}
}

// TestLadderClimb: hold up at the foot and the walker climbs to the top faster than scrambling; hold down and back.
func TestLadderClimb(t *testing.T) {
	g, l := ladderGame(t)
	g.Player.X, g.Player.Y = l.X, l.Foot+3
	g.camX, g.camY = g.Player.X, g.Player.Y
	ticks := 0
	for ; ticks < 10*60 && g.Player.Y > l.Top-3; ticks++ {
		g.Update(Input{DY: -1})
		if ticks == 40 {
			if !g.Player.Climbing || g.Player.Frame()[:5] != "climb" {
				t.Fatalf("not climbing at the foot: climbing %v frame %s", g.Player.Climbing, g.Player.Frame())
			}
			shot(t, g, "ladder")
		}
	}
	if g.Player.Climbing || g.Player.Y > l.Top-3 {
		t.Fatalf("never reached the top: y %.0f top %.0f climbing %v", g.Player.Y, l.Top, g.Player.Climbing)
	}
	// scrambling the same bank at its slowest pace would take well over this
	if limit := float64(l.H) / (baseSpeed * 0.5); float64(ticks) > limit {
		t.Errorf("climb took %d ticks, want under %.0f", ticks, limit)
	}
	for range 30 {
		g.Update(Input{})
	}
	for i := 0; i < 10*60 && g.Player.Y < l.Foot+3; i++ {
		g.Update(Input{DY: 1})
	}
	if g.Player.Climbing || g.Player.Y < l.Foot+3 || math.Abs(g.Player.X-l.X) > 1 {
		t.Errorf("never got back down: %.0f,%.0f", g.Player.X, g.Player.Y)
	}
}

// TestWanderTakesLadder: the idle walker heading up-screen uses a ladder in its way.
func TestWanderTakesLadder(t *testing.T) {
	g, l := ladderGame(t)
	g.Player.X, g.Player.Y = l.X+20, l.Foot+50
	g.camX, g.camY = g.Player.X, g.Player.Y
	g.Wandering = true
	g.Wander.Journey, g.Wander.Desire, g.Wander.Heading = -math.Pi/2, -math.Pi/2, -math.Pi/2
	climbed := false
	for range 20 * 60 {
		g.Update(Input{})
		climbed = climbed || g.Player.Climbing
	}
	if !climbed {
		t.Errorf("wander never took the ladder; walker at %.0f,%.0f, ladder foot %.0f,%.0f", g.Player.X, g.Player.Y, l.X, l.Foot)
	}
}
