package game

import (
	"image/png"
	"math"
	"os"
	"testing"

	"prowalk/world"
)

func dogGame(t *testing.T) *Game {
	g := New(42)
	g.Wandering = false
	for r := 0; r < 30; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				for _, th := range g.World.Landmark(cx, cy).Things() {
					if th.Kind == world.Dog {
						g.Player.X, g.Player.Y = float64(th.WX)+10, float64(th.WY)+4
						g.camX, g.camY = g.Player.X, g.Player.Y
						g.Chunks.get(floorDiv(th.WX, CS), floorDiv(th.WY, CS))
						return g
					}
				}
			}
		}
	}
	t.Fatal("no dog near origin")
	return nil
}

func shot(t *testing.T, g *Game, name string) {
	dir := os.Getenv("SHOT")
	if dir == "" {
		return
	}
	r := NewRenderer(480, 270)
	g.Sky.Day = 0.45
	g.Draw(r)
	g.Draw(r)
	f, _ := os.Create(dir + "/" + name + ".png")
	png.Encode(f, r.Img)
	f.Close()
}

// TestDogVisit: invite with E, it follows, potters about when you stop, lies by you when you sit, then goes home.
func TestDogVisit(t *testing.T) {
	g := dogGame(t)
	if g.Prompt() != "E  invite the dog along" {
		t.Fatalf("prompt %q", g.Prompt())
	}
	g.Update(Input{Sit: true})
	if g.dog == nil || g.Player.Sitting {
		t.Fatal("E beside the dog should invite it, not sit")
	}
	gap := func() float64 { return math.Hypot(g.dog.X-g.Player.X, g.dog.Y-g.Player.Y) }
	for range 30 * 60 {
		g.Update(Input{DX: -1, DY: 0.3})
	}
	if gap() > 60 {
		t.Errorf("dog fell %.0f px behind on a walk", gap())
	}
	shot(t, g, "dog-walk")
	sniffed := false
	for range 15 * 60 {
		g.Update(Input{})
		sniffed = sniffed || g.dog.sniffing
	}
	if !sniffed || gap() > 70 {
		t.Errorf("standing still: sniffed %v, gap %.0f", sniffed, gap())
	}
	g.Update(Input{Sit: true})
	for range 5 * 60 {
		g.Update(Input{})
	}
	if g.dog.Frame(g.Tick, &g.Player) != "lie" || gap() > 20 {
		t.Errorf("sitting: dog %s at %.0f px", g.dog.Frame(g.Tick, &g.Player), gap())
	}
	shot(t, g, "dog-rest")
	g.Update(Input{DX: 1})
	for range dogStay - g.dog.t - 10 {
		g.Update(Input{DX: 1, DY: 0.3})
		if g.dog == nil {
			t.Fatal("dog left too early")
		}
	}
	for range 60 * 60 {
		g.Update(Input{DX: 1, DY: 0.3})
	}
	if g.dog != nil {
		s, _ := g.World.AtF(g.Player.X, g.Player.Y)
		t.Errorf("dog never went home: walker %.0f,%.0f kind %d moving %v wading %v rowing %v sitting %v, dog %.0f,%.0f homeward %v t %d", g.Player.X, g.Player.Y, s.Kind, g.Player.Moving, g.Player.Wading, g.Player.Rowing, g.Player.Sitting, g.dog.X, g.dog.Y, g.dog.homeward, g.dog.t)
	}
}
