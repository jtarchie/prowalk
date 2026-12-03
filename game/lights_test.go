package game

import (
	"image/png"
	"os"
	"testing"

	"prowalk/world"
)

// TestLitLandmarks: at night, with the walker's own lantern well away, each lit landmark (and a stone circle's fire) is brighter than open ground beside it.
func TestLitLandmarks(t *testing.T) {
	g := New(7)
	g.Wandering = false
	g.Sky.Day = 0.95 // late night
	r := NewRenderer(480, 270)
	type spot struct {
		name string
		x, y float64 // the light's world position
	}
	var spots []spot
	for _, k := range []world.LKind{world.LShrine, world.LBench, world.LTower, world.LStones} {
		found := false
		for cy := -12; cy <= 12 && !found; cy++ {
			for cx := -12; cx <= 12 && !found; cx++ {
				if l := g.World.Landmark(cx, cy); l.Kind == k {
					spots = append(spots, spot{[]string{"", "", "stones", "tower", "bench", "shrine"}[k], l.X, l.Y})
					found = true
				}
			}
		}
	}
	for cy := -6; cy <= 6 && len(spots) < 5; cy++ {
		for cx := -6; cx <= 6; cx++ {
			if dk, _, ok := g.World.Dock(cx, cy); ok {
				x, y, _, _ := dockShore(dk)
				spots = append(spots, spot{"dock", x, y})
				break
			}
		}
	}
	for _, s := range spots {
		g.Player.X, g.Player.Y = s.x+170, s.y+90 // the walker's lantern reaches 80 px: keep well clear
		g.camX, g.camY, g.camZ = s.x, s.y, g.World.Surface(s.x, s.y)
		g.Draw(r)
		g.Draw(r)
		lx, ly := 240, 135-6
		if s.name == "tower" {
			lx, ly = 240-3, 135-towerWin+2 // its light is a high window, not a pool at its foot
		}
		lum := func(x, y int) int { c := r.Img.RGBAAt(x, y); return int(c.R) + int(c.G) }
		if near, far := lum(lx, ly), lum(lx-60, ly+40); near <= far+20 {
			t.Errorf("%s: no pool of light (%d at the landmark vs %d nearby)", s.name, near, far)
		}
		if dir := os.Getenv("SHOT"); dir != "" {
			f, _ := os.Create(dir + "/lit-" + s.name + ".png")
			png.Encode(f, r.Img)
			f.Close()
		}
	}
}
