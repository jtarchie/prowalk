package game

import (
	"testing"

	"prowalk/world"
)

// TestWaterfall: waterfall landmarks exist, you hear one as you approach, and it draws.
func TestWaterfall(t *testing.T) {
	g := New(42)
	g.Wandering = false
	var l world.Landmark
	for r := 0; r < 40 && l.Kind != world.LFalls; r++ {
		for cy := -r; cy <= r && l.Kind != world.LFalls; cy++ {
			for cx := -r; cx <= r; cx++ {
				if c := g.World.Landmark(cx, cy); c.Kind == world.LFalls {
					l = c
					break
				}
			}
		}
	}
	if l.Kind != world.LFalls {
		t.Fatal("no waterfall found")
	}
	g.Player.X, g.Player.Y = l.X, l.Y
	g.camX, g.camY = l.FX, l.FY-10
	g.camZ = g.World.Surface(l.FX, l.FY)
	g.Tick = 10 // sound sources are re-surveyed every 10 ticks
	if a := g.Audio(); a.Falls < 0.3 {
		t.Errorf("standing by the falls, its sound is only %.2f", a.Falls)
	}
	shot(t, g, "waterfall")
	g.Player.X += 2000
	g.Tick = 20
	if a := g.Audio(); a.Falls > 0 {
		t.Errorf("far away the falls should be silent, got %.2f", a.Falls)
	}
}
