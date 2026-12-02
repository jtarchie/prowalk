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
		if net[2] < 5000 { // moving on, not circling; exact distance shifts whenever the terrain changes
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
