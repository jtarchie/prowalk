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

// dryRun finds a start where a straight 20 s walk along (dx,dy) stays on dry, gentle ground.
func dryRun(g *Game, dx, dy float64) (float64, float64, bool) {
	for y := -6000.0; y < 6000; y += 97 {
		for x := -6000.0; x < 6000; x += 89 {
			ok := true
			for d := -40.0; d < 20*60*baseSpeed*1.2 && ok; d += 6 {
				px, py := x+dx*d, y+dy*d
				ok = g.World.Depth(px, py) < -0.5 && math.Abs(g.World.Surface(px+dx*6, py+dy*6)-g.World.Surface(px, py)) < 3.5
			}
			if ok {
				return x, y, true
			}
		}
	}
	return 0, 0, false
}

// TestDogNoFlicker: on open ground the dog settles behind the walker and holds one view for the whole walk.
func TestDogNoFlicker(t *testing.T) {
	for s := range 8 {
		a := float64(s) * math.Pi / 4
		dx, dy := math.Sin(a), math.Cos(a)
		g := New(7)
		g.Wandering = false
		x, y, ok := dryRun(g, dx, dy)
		if !ok {
			t.Fatalf("heading %d: no dry run found", s)
		}
		g.Player.X, g.Player.Y = x, y
		g.adopt(world.Thing{Kind: world.Dog, WX: int(x - dx*20), WY: int(y - dy*20), Var: 5})
		for range 60 {
			g.Update(Input{DX: dx, DY: dy})
		}
		turns, sec, left := 0, g.dog.sector, g.dog.left
		for range 20 * 60 {
			g.Update(Input{DX: dx, DY: dy})
			if g.dog.sector != sec || g.dog.left != left {
				turns++
				sec, left = g.dog.sector, g.dog.left
			}
		}
		if turns > 0 || g.dog.sector != s {
			t.Errorf("heading %d: dog turned %d times, ended facing sector %d", s, turns, g.dog.sector) // before the fix: ~250
		}
	}
}

// TestLostDogRunsIn: a dog left far behind reappears out of view and runs in, never jumping once it is back.
func TestLostDogRunsIn(t *testing.T) {
	g := New(7)
	g.Wandering = false
	x, y, _ := dryRun(g, 1, 0)
	g.Player.X, g.Player.Y = x, y
	g.adopt(world.Thing{Kind: world.Dog, WX: int(x - 600), WY: int(y), Var: 5})
	g.Update(Input{DX: 1})
	if gap := math.Hypot(g.dog.X-g.Player.X, g.dog.Y-g.Player.Y); gap < 380 {
		t.Fatalf("lost dog reappeared %.0f px away, inside the wide view", gap)
	}
	for range 10 * 60 {
		px, py := g.dog.X, g.dog.Y
		g.Update(Input{DX: 1})
		if j := math.Hypot(g.dog.X-px, g.dog.Y-py); j > 2.6*1.25+0.1 { // top trot, downhill
			t.Fatalf("dog jumped %.0f px", j)
		}
	}
	if gap := math.Hypot(g.dog.X-g.Player.X, g.dog.Y-g.Player.Y); gap > 40 {
		t.Errorf("dog still %.0f px behind after 10 s", gap)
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

// TestDogRestsOnDryGround: sitting at the water's edge, the dog lies down ashore rather than treading water.
func TestDogRestsOnDryGround(t *testing.T) {
	g, _, _ := dockGame(t)
	g.adopt(world.Thing{Kind: world.Dog, WX: int(g.Player.X), WY: int(g.Player.Y), Var: 5})
	for _, facing := range []float64{1, -1} {
		g.Player.Facing = facing
		g.sit()
		for range 10 * 60 {
			g.Update(Input{})
		}
		if g.dog.Swimming || g.World.Depth(g.dog.X, g.dog.Y) > 0 {
			t.Errorf("facing %v: dog at depth %.1f, swimming %v", facing, g.World.Depth(g.dog.X, g.dog.Y), g.dog.Swimming)
		}
		g.stand()
	}
}

// TestDogWaitsAshoreForIdleBoat: stop rowing out on the water and the dog paddles ashore to wait.
func TestDogWaitsAshoreForIdleBoat(t *testing.T) {
	g, dk, bt := dockGame(t)
	g.Update(Input{Sit: true})
	g.adopt(world.Thing{Kind: world.Dog, WX: int(g.Player.X), WY: int(g.Player.Y), Var: 5})
	ux, uy := float64(bt.WX-dk.WX), float64(bt.WY-dk.WY)
	for range 90 {
		g.Update(Input{DX: ux, DY: uy})
	}
	for range 20 * 60 {
		g.Update(Input{})
	}
	if !g.Player.Rowing {
		t.Fatal("setup: should still be in the boat")
	}
	if g.dog.Swimming {
		t.Errorf("dog still swimming at %.0f,%.0f (depth %.1f) after 20 s idle", g.dog.X, g.dog.Y, g.World.Depth(g.dog.X, g.dog.Y))
	}
}

// TestDogSaysGoodbye: when its time is up the dog stops, looks back and wags, and a card says it is heading home.
func TestDogSaysGoodbye(t *testing.T) {
	g := dogGame(t)
	g.Update(Input{Sit: true})
	g.dog.t = dogStay
	x, y := g.dog.X, g.dog.Y
	g.Update(Input{DX: 1})
	if !g.dog.homeward || g.Note() != "the dog heads home" {
		t.Fatalf("homeward %v note %q", g.dog.homeward, g.Note())
	}
	for range dogBye - 2 {
		g.Update(Input{DX: 1})
	}
	if g.dog.X != x || g.dog.Y != y {
		t.Error("the dog should pause for its goodbye")
	}
	if f, _ := g.dog.Frame(g.Tick, &g.Player); f != "idle" && f != "wag" {
		t.Errorf("goodbye frame %q", f)
	}
}
