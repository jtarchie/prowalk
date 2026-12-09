package game

import (
	"fmt"
	"image/png"
	"os"
	"testing"

	"prowalk/world"
)

func TestLandmarkShots(t *testing.T) {
	dir := os.Getenv("SHOT")
	if dir == "" {
		t.Skip("set SHOT=dir")
	}
	g := New(7)
	r := NewRenderer(480, 270)
	n := 0
	for cy := -3; cy <= 3 && n < 6; cy++ {
		for cx := -3; cx <= 3 && n < 6; cx++ {
			l := g.World.Landmark(cx, cy)
			if l.Kind == world.LNone {
				continue
			}
			g.Player.X, g.Player.Y = l.X+10, l.Y+40
			g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
			g.Wandering = false
			for range 3 {
				g.Update(Input{})
				g.Draw(r)
			}
			f, _ := os.Create(fmt.Sprintf("%s/lm-%d.png", dir, n))
			png.Encode(f, r.Img)
			f.Close()
			n++
		}
	}
}
