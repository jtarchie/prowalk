package game

import (
	"image/png"
	"os"
	"testing"

	"prowalk/world"
)

// TestLitLandmarks: at night a shrine's torches, bench lanterns and dock lanterns add pools of light.
func TestLitLandmarks(t *testing.T) {
	g := New(7)
	g.Wandering = false
	g.Sky.Day = 0.95 // late night
	r := NewRenderer(480, 270)
	for _, k := range []world.LKind{world.LShrine, world.LBench} {
		var l world.Landmark
		for cy := -12; cy <= 12 && l.Kind != k; cy++ {
			for cx := -12; cx <= 12; cx++ {
				if l = g.World.Landmark(cx, cy); l.Kind == k {
					break
				}
			}
		}
		if l.Kind != k {
			t.Fatalf("no landmark %d near the origin", k)
		}
		g.Player.X, g.Player.Y = l.X-30, l.Y+40
		g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
		g.Update(Input{})
		g.Draw(r)
		// the landmark itself sits outside the walker's lantern, so light there comes from its own lamps
		x, y := 240+int(l.X-g.camX), 135+int(l.Y-g.camY)*3/4
		c := r.Img.RGBAAt(x-14, y-8)
		if c.R < 60 {
			t.Errorf("landmark %d is dark beside its lights: %v", k, c)
		}
		if dir := os.Getenv("SHOT"); dir != "" {
			f, _ := os.Create(dir + "/lit-" + []string{"", "", "", "", "bench", "shrine"}[k] + ".png")
			png.Encode(f, r.Img)
			f.Close()
		}
	}
}
