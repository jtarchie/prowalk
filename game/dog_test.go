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
	if f, _ := g.dog.Frame(g.Tick, &g.Player); f != "lie" || gap() > 20 {
		t.Errorf("sitting: dog %s at %.0f px", f, gap())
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

// TestDogNoFlicker: walking in each of 8 directions, the dog turns only where the path does, never back and forth.
func TestDogNoFlicker(t *testing.T) {
	type look struct {
		f    string
		left bool
	}
	for s := range 8 {
		a := float64(s) * math.Pi / 4
		dx, dy := math.Sin(a), math.Cos(a)
		g := dogGame(t)
		g.Update(Input{Sit: true})
		for range 3 * 60 {
			g.Update(Input{DX: dx, DY: dy})
		}
		view := func() look {
			if g.dog.Swimming {
				return look{"swim", g.dog.left}
			}
			if g.dog.moving {
				return look{sectorViews[g.dog.sector].v.String(), g.dog.left}
			}
			_, l := g.dog.Frame(g.Tick, &g.Player)
			return look{"rest", l}
		}
		cur, prev, since, turns, backs := view(), look{}, 0, 0, 0
		for range 30 * 60 {
			g.Update(Input{DX: dx, DY: dy})
			since++
			if v := view(); v != cur {
				turns++
				if v == prev && since < 30 {
					backs++
				}
				prev, cur, since = cur, v, 0
			}
		}
		if backs > 1 || turns > 20 { // before the fix: ~250 turns, nearly all straight back
			t.Errorf("heading %d: dog turned %d times, %d straight back", s, turns, backs)
		}
	}
}

// TestDogSwimsAfterBoat: row away from a dock and the dog swims behind, never popping in beside the boat.
func TestDogSwimsAfterBoat(t *testing.T) {
	g := New(7)
	g.Wandering = false
	var bt world.Thing
	for cy := -6; cy <= 6 && bt.Kind == world.None; cy++ {
		for cx := -6; cx <= 6; cx++ {
			if _, b, ok := g.World.Dock(cx, cy); ok {
				bt = b
				break
			}
		}
	}
	g.Player.X, g.Player.Y = float64(bt.WX), float64(bt.WY)
	if !g.board() {
		t.Fatal("could not board")
	}
	g.adopt(world.Thing{Kind: world.Dog, WX: bt.WX, WY: bt.WY, Var: 3})
	_, _, ux, uy := dockShore(func() world.Thing {
		d, _, _ := g.World.Dock(floorDiv(bt.WX, world.DockW), floorDiv(bt.WY, world.DockH))
		return d
	}())
	g.dog.X, g.dog.Y = g.Player.X-ux*30, g.Player.Y-uy*30
	swam, rowed := false, 0
	for range 8 * 60 {
		px, py := g.dog.X, g.dog.Y
		g.Update(Input{DX: ux, DY: uy})
		if g.dog == nil || !g.Player.Rowing {
			break
		}
		if math.Hypot(g.dog.X-px, g.dog.Y-py) > 4 {
			t.Fatalf("dog jumped %.0f px", math.Hypot(g.dog.X-px, g.dog.Y-py))
		}
		if g.dog.Swimming && rowed == 150 {
			shot(t, g, "dog-swim")
		}
		swam = swam || g.dog.Swimming
		rowed++
	}
	if rowed < 3*60 {
		t.Fatalf("only rowed %d ticks", rowed)
	}
	if !swam {
		t.Error("dog never swam")
	}
	if gap := math.Hypot(g.dog.X-g.Player.X, g.dog.Y-g.Player.Y); gap > 60 {
		t.Errorf("dog fell %.0f px behind the boat", gap)
	}
}
