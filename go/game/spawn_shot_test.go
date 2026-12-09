package game

import (
	"image/png"
	"os"
	"testing"
)

func TestSpawnShot(t *testing.T) {
	dir := os.Getenv("SHOT")
	if dir == "" {
		t.Skip("set SHOT=dir")
	}
	for i, at := range []int{60, 60 * 40} {
		g := New(42)
		r := NewRenderer(480, 270)
		for k := range at {
			g.Update(Input{})
			if k%30 == 0 {
				g.Draw(r)
			}
		}
		g.Sky.Day = 0.45
		g.Draw(r)
		f, _ := os.Create(dir + "/spawn-" + string(rune('a'+i)) + ".png")
		png.Encode(f, r.Img)
		f.Close()
	}
}
