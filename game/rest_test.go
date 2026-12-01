package game

import (
	"image/png"
	"os"
	"testing"

	"prowalk/world"
)

// benchGame puts the walker a few steps from the first bench near the origin.
func benchGame(t *testing.T) (*Game, world.Thing) {
	g := New(42)
	for r := 0; r < 30; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				for _, th := range g.World.Landmark(cx, cy).Things() {
					if th.Kind == world.Bench {
						g.Player.X, g.Player.Y = float64(th.WX)+8, float64(th.WY)+6
						g.camX, g.camY = g.Player.X, g.Player.Y
						g.Chunks.get(floorDiv(th.WX, CS), floorDiv(th.WY, CS))
						return g, th
					}
				}
			}
		}
	}
	t.Fatal("no bench")
	return nil, world.Thing{}
}

func TestSitOnBench(t *testing.T) {
	g, b := benchGame(t)
	g.Update(Input{Sit: true})
	if !g.Player.Sitting || int(g.Player.X) != b.WX || g.Player.Lift == 0 {
		t.Fatalf("not seated on bench: %+v", g.Player)
	}
	day := g.Sky.Day
	for range 600 {
		g.Update(Input{})
	}
	if rate := (g.Sky.Day - day) / 600 * dayTicks; rate < 4 {
		t.Errorf("time not hurrying while resting: %.1fx", rate)
	}
	if !g.Player.Sitting {
		t.Error("stood up on its own")
	}
	if !g.Wide {
		t.Error("resting should widen the view")
	}
	if dir := os.Getenv("SHOT"); dir != "" {
		r := NewRenderer(720, 405)
		g.Sky.Day = 0.45
		g.Draw(r)
		f, _ := os.Create(dir + "/sit.png")
		png.Encode(f, r.Img)
		f.Close()
	}
	g.Update(Input{DX: 1})
	if g.Player.Sitting {
		t.Error("moving should stand the walker up")
	}
}

func TestWanderRestsThenWalksOn(t *testing.T) {
	g, _ := benchGame(t)
	g.Wandering = true
	sat := false
	for range wanderRest + 600 {
		g.Update(Input{})
		sat = sat || g.Player.Sitting
	}
	if !sat || g.Player.Sitting {
		t.Errorf("sat %v, still sitting %v", sat, g.Player.Sitting)
	}
}
