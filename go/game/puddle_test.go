package game

import (
	"testing"

	"prowalk/art"
)

// TestPuddles: rain fills puddles on trails, walking through one splashes, and they dry once it stops.
func TestPuddles(t *testing.T) {
	g := New(42)
	g.Wandering = false
	var spot struct{ X, Y float64 }
	x, y := find(t, g, func(s art.Sample, x, y float64) bool {
		ps := g.World.Puddles(x-60, y-60, x+60, y+60)
		if len(ps) == 0 {
			return false
		}
		spot.X, spot.Y = ps[0].X, ps[0].Y
		return true
	})
	_, _ = x, y
	g.Player.X, g.Player.Y = spot.X-30, spot.Y
	g.camX, g.camY = spot.X, spot.Y
	g.Sky.Target, g.Sky.Now = 4, weathers[4] // rain
	g.cold = 0
	for range fillTicks {
		g.idle = 0
		g.Update(Input{})
	}
	if g.wet < 0.75 {
		t.Fatalf("puddles only %.2f full after a minute of rain", g.wet)
	}
	if !g.inPuddle(spot.X, spot.Y) {
		t.Fatal("the puddle's centre should hold water")
	}
	shot(t, g, "puddles")
	g.Sky.Target, g.Sky.Now = 0, weathers[0]
	for range dryTicks + 60 {
		g.idle = 0
		g.Update(Input{})
	}
	if g.wet > 0 {
		t.Errorf("puddles still %.2f full long after the rain", g.wet)
	}
}
