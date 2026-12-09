package game

import (
	"math"
	"testing"

	"prowalk/art"
	"prowalk/world"
)

// find spirals out from the origin for a spot whose sample satisfies ok.
func find(t *testing.T, g *Game, ok func(s art.Sample, x, y float64) bool) (float64, float64) {
	for r := 0.0; r < 40000; r += 40 {
		for a := 0.0; a < 2*math.Pi; a += 0.1 {
			x, y := r*math.Cos(a), r*math.Sin(a)
			if s, _ := g.World.AtF(x, y); ok(s, x, y) {
				return x, y
			}
		}
	}
	t.Fatal("no such place")
	return 0, 0
}

func TestSnowWalk(t *testing.T) {
	g := New(42)
	g.Wandering = false
	snowAt := func(x, y float64) bool { s, _ := g.World.AtF(x, y); return s.Kind == art.KSnow }
	x, y := find(t, g, func(s art.Sample, x, y float64) bool {
		for d := 0.0; d <= 120; d += 10 {
			if !snowAt(x+d, y) || math.Abs(g.World.Surface(x+d, y)-g.World.Surface(x, y)) > 8 {
				return false
			}
		}
		// open snow, so the shot shows the trail rather than a wood
		for cy := floorDiv(int(y)-40, world.CellH); cy <= floorDiv(int(y)+30, world.CellH); cy++ {
			for cx := floorDiv(int(x)-20, world.CellW); cx <= floorDiv(int(x)+140, world.CellW); cx++ {
				if g.World.Cell(cx, cy).Kind == world.Conifer {
					return false
				}
			}
		}
		return true
	})
	g.Player.X, g.Player.Y = x, y
	g.camX, g.camY = x+60, y
	g.Sky.Target, g.Sky.Now = 4, weathers[4] // rain, which falls as snow here
	g.cold = 1
	for range 150 {
		g.Update(Input{DX: 1})
	}
	g.camX, g.camY = g.Player.X-40, g.Player.Y
	if len(g.prints) < 5 {
		t.Fatalf("only %d prints after walking in snow", len(g.prints))
	}
	if g.Player.pace > 0.85 {
		t.Errorf("pace %.2f in snow, want slower", g.Player.pace)
	}
	if g.Region() != "snowy uplands" {
		t.Logf("region %q", g.Region())
	}
	shot(t, g, "snow-walk")
	for range printLife + 60 {
		g.idle = 0 // stay put, or the idle walker sets off and makes fresh prints
		g.Update(Input{})
	}
	if len(g.prints) > 0 {
		t.Errorf("%d old prints never cleared", len(g.prints))
	}
}

func TestIceGlide(t *testing.T) {
	g := New(42)
	g.Wandering = false
	iceAt := func(x, y float64) bool { s, _ := g.World.AtF(x, y); return s.Kind == art.KIce }
	x, y := find(t, g, func(s art.Sample, x, y float64) bool {
		for d := 0.0; d <= 100; d += 10 {
			if !iceAt(x+d, y) {
				return false
			}
		}
		return true
	})
	g.Player.X, g.Player.Y = x, y
	for range 90 {
		g.Update(Input{DX: 1})
	}
	if g.Player.Wading || g.Player.X-x < 20 {
		t.Fatalf("ice should be walkable: moved %.0f px, wading %v", g.Player.X-x, g.Player.Wading)
	}
	stop := g.Player.X
	for range 60 {
		g.Update(Input{})
	}
	if slid := g.Player.X - stop; slid < 3 {
		t.Errorf("let go on ice and slid only %.1f px", slid)
	}
	shot(t, g, "ice")
}

// TestFrost: grass just below the snowline is rimed, and cool ground frosts over at dawn then melts by mid-morning.
func TestFrost(t *testing.T) {
	g := New(42)
	x, y := find(t, g, func(s art.Sample, x, y float64) bool { return s.Frost > 0.6 && s.Kind == art.KGrass })
	if s, _ := g.World.AtF(x, y-200); s.Frost > 0 && s.Kind != art.KSnow {
		t.Logf("frost spreads far: %.2f", s.Frost)
	}
	g.Player.X, g.Player.Y = x, y
	g.camX, g.camY = x, y
	g.camZ = g.World.Surface(x, y)
	shot(t, g, "frost-edge")
	for _, c := range []struct{ day, want float64 }{{0.15, 1}, {0.26, 0.5}, {0.45, 0}, {0.95, 0.5}} {
		g.Sky.Day = c.day
		if got := g.dawnFrost(); math.Abs(got-c.want) > 0.01 {
			t.Errorf("dawn frost at %.2f = %.2f, want %.2f", c.day, got, c.want)
		}
	}
	ch := g.Chunks.get(floorDiv(int(x), CS), floorDiv(int(y), CS))
	rimed := 0
	for _, v := range ch.rime {
		if v > 0 {
			rimed++
		}
	}
	if rimed == 0 {
		t.Error("cold ground should hold dawn frost")
	}
}
