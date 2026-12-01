package game

import (
	"math"
	"testing"

	"prowalk/world"
)

func dockGame(t *testing.T) (*Game, world.Thing, world.Thing) {
	g := New(42)
	g.Wandering = false
	for r := 0; r < 12; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				if dk, bt, ok := g.World.Dock(cx, cy); ok {
					// stand on the shore end of the dock
					g.Player.X, g.Player.Y = float64(dk.WX), float64(dk.WY)
					if dk.Var%4 == 1 {
						g.Player.Y -= 24
					}
					g.camX, g.camY = g.Player.X, g.Player.Y
					g.Chunks.get(floorDiv(bt.WX, CS), floorDiv(bt.WY, CS))
					return g, dk, bt
				}
			}
		}
	}
	t.Fatal("no dock near origin")
	return nil, world.Thing{}, world.Thing{}
}

// TestRowAcross: take the boat with E, row out over deep water, step off at a far shore, and the boat goes home once out of sight.
func TestRowAcross(t *testing.T) {
	g, dk, bt := dockGame(t)
	if g.Prompt() != "E  take the rowboat" {
		t.Fatalf("prompt %q at dock", g.Prompt())
	}
	shot(t, g, "dock")
	g.Update(Input{Sit: true})
	if !g.Player.Rowing {
		t.Fatal("E at the dock should board the boat")
	}
	ux, uy := float64(bt.WX-dk.WX), float64(bt.WY-dk.WY)
	if dk.Var%4 == 1 {
		uy = 1
	}
	l := math.Hypot(ux, uy)
	ux, uy = ux/l, uy/l
	deepest, oars := 0.0, 0
	for range 3 * 3600 {
		g.Update(Input{DX: ux, DY: uy})
		if g.Tick%200 == 0 && g.Player.Rowing {
			shot(t, g, "boat-row")
		}
		oars += len(g.Steps)
		deepest = math.Max(deepest, g.World.Depth(g.Player.X, g.Player.Y))
		if !g.Player.Rowing {
			break
		}
	}
	t.Logf("rowed over %.1f deep water, %d strokes, rowing %v", deepest, oars, g.Player.Rowing)
	if deepest < world.WadeDepth || oars == 0 {
		t.Errorf("never got out over deep water (%.1f) or no oar strokes (%d)", deepest, oars)
	}
	if g.Player.Rowing {
		t.Fatal("never reached a shore in 3 minutes")
	}
	if g.World.Depth(g.Player.X, g.Player.Y) >= world.WadeDepth {
		t.Error("stepped off into deep water")
	}
	shot(t, g, "boat-ashore")
	for range 60 * 60 {
		g.Update(Input{DX: ux, DY: uy})
	}
	g.Player.X += 2000 // far away: the boat should be back at its dock
	g.Update(Input{})
	if g.boat != nil {
		t.Error("boat should return home once out of sight")
	}
}

// TestWanderTakesBoats: the idle walker should take a boat now and then, and never be left rowing forever.
func TestWanderTakesBoats(t *testing.T) {
	g := New(7)
	trips, cur, longest := 0, 0, 0
	for range 30 * 3600 {
		was := g.Player.Rowing
		g.Update(Input{})
		if g.Player.Rowing {
			cur++
			longest = max(longest, cur)
			if !was {
				trips++
			}
		} else {
			cur = 0
		}
	}
	if trips == 0 || longest > 3*3600 {
		t.Errorf("%d trips, longest row %.0fs", trips, float64(longest)/60)
	}
}
