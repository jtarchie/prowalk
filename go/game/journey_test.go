package game

import (
	"math"
	"testing"
)

// TestWanderJourneys: over half an hour the idle walker should keep getting somewhere, not orbit the same trails.
func TestWanderJourneys(t *testing.T) {
	for _, seed := range []uint64{7, 1234, 42} {
		g := New(seed)
		x0, y0 := g.Player.X, g.Player.Y
		var net []float64
		for m := 1; m <= 30; m++ {
			for range 3600 {
				g.Update(Input{})
			}
			if m%10 == 0 {
				net = append(net, math.Hypot(g.Player.X-x0, g.Player.Y-y0))
			}
		}
		t.Logf("seed %d net px at 10/20/30 min: %.0f %.0f %.0f", seed, net[0], net[1], net[2])
		if net[2] < 6000 {
			t.Errorf("seed %d: only %.0f px from start after 30 min", seed, net[2])
		}
	}
}

// TestDetourAroundWater: holding a direction into a lake should eventually find a way past, not slide forever.
func TestDetourAroundWater(t *testing.T) {
	g := New(77)
	x0 := g.Player.X
	for range 3 * 3600 {
		g.Update(Input{DX: 1})
	}
	t.Logf("held east 3 min: gained %.0f px", g.Player.X-x0)
	if g.Player.X-x0 < 1500 {
		t.Errorf("held east for 3 min but only gained %.0f px", g.Player.X-x0)
	}
}

// TestHeldDirectionsKeepGoing: holding a key across lakes and ponds should keep making ground, mostly on dry feet.
func TestHeldDirectionsKeepGoing(t *testing.T) {
	for _, c := range []struct {
		seed   uint64
		dx, dy float64
	}{{42, 1, 0}, {42, 0, -1}, {7, -1, 0}, {1234, 0, 1}} {
		g := New(c.seed)
		x0, y0 := g.Player.X, g.Player.Y
		wade := 0
		for range 5 * 3600 {
			g.Update(Input{DX: c.dx, DY: c.dy})
			if g.Player.Wading {
				wade++
			}
		}
		got, wet := (g.Player.X-x0)*c.dx+(g.Player.Y-y0)*c.dy, float64(wade)/(5*3600)
		if got < 6000 || wet > 0.4 {
			t.Errorf("seed %d dir %v,%v: %.0f px in 5 min, wading %.0f%%", c.seed, c.dx, c.dy, got, wet*100)
		}
	}
}
