package game

import (
	"fmt"
	"image/png"
	"math"
	"os"
	"testing"

	"prowalk/art"
	"prowalk/world"
)

func TestPace(t *testing.T) {
	for _, c := range []struct{ grade, lo, hi float64 }{
		{0, 1, 1},
		{-0.3, 1.1, 1.15},
		{-5, 1.25, 1.25}, // descents are capped: no runaway
		{0.45, 0.6, 0.7},
		{5, 0.35, 0.35}, // steepest climbs slow but never stop
	} {
		if p := Pace(c.grade); p < c.lo-1e-9 || p > c.hi+1e-9 {
			t.Errorf("Pace(%v) = %v, want [%v, %v]", c.grade, p, c.lo, c.hi)
		}
	}
}

func TestBakeIndependentOfOrder(t *testing.T) {
	w1, w2 := world.New(7), world.New(7)
	bake(w1, 5, 5)
	bake(w1, -3, 9)
	a := bake(w1, 2, -4)
	b := bake(w2, 2, -4)
	if a.surf != b.surf || a.col != b.col || len(a.things) != len(b.things) {
		t.Fatal("chunk differs depending on what was baked before it")
	}
}

func TestLongWalkMemoryBounded(t *testing.T) {
	g := New(7)
	r := NewRenderer(480, 270)
	g.Wandering = false
	for i := range 6000 {
		g.Player.X += 3 // teleport-walk east fast so many chunks stream through
		g.Update(Input{})
		if i%20 == 0 {
			g.Draw(r)
		}
	}
	if n := g.Chunks.Len(); n > 700 { // eviction starts at 640: the prefetch ring covers the 2x wide view
		t.Fatalf("chunk cache grew to %d", n)
	}
}

func TestWanderNeverStuck(t *testing.T) {
	g := New(7)
	x0, y0 := g.Player.X, g.Player.Y
	for range 60 * 120 {
		g.Update(Input{})
	}
	if d := (g.Player.X-x0)*(g.Player.X-x0) + (g.Player.Y-y0)*(g.Player.Y-y0); d < 1000*1000 { // trails meander, so net distance is lower than path length
		t.Fatalf("wander covered only %.0f px in two minutes", d)
	}
}

func TestShot(t *testing.T) {
	dir := os.Getenv("SHOT")
	if dir == "" {
		t.Skip("set SHOT=dir to dump frames in several moods")
	}
	for _, m := range []struct {
		name    string
		day     float64
		weather int
	}{{"day", 0.45, 1}, {"golden", 0.735, 0}, {"night", 0.95, 0}, {"rain", 0.5, 4}, {"fog", 0.35, 5}} {
		g := New(7)
		r := NewRenderer(480, 270)
		for i := range 900 {
			g.Update(Input{})
			if i%30 == 0 {
				g.Draw(r)
			}
		}
		g.Sky.Day, g.Sky.Target = m.day, m.weather
		g.Sky.Now = weathers[m.weather]
		g.Draw(r)
		f, err := os.Create(dir + "/shot-" + m.name + ".png")
		if err != nil {
			t.Fatal(err)
		}
		if err := png.Encode(f, r.Img); err != nil {
			t.Fatal(err)
		}
		f.Close()
	}
}

func BenchmarkDraw(b *testing.B) {
	for _, sz := range [][2]int{{480, 270}, {720, 405}} {
		b.Run(fmt.Sprint(sz[0]), func(b *testing.B) {
			g := New(7)
			r := NewRenderer(sz[0], sz[1])
			g.Draw(r) // warm chunk cache
			for b.Loop() {
				g.Update(Input{})
				g.Draw(r)
			}
		})
	}
}

func TestWalkerFacesTravelDirection(t *testing.T) {
	w := world.New(7)
	for _, c := range []struct {
		dx, dy float64
		view   View
		flip   bool
	}{
		{0, 1, Front, false},
		{0, -1, Back, false},
		{1, 0, Side, false},
		{-1, 0, Side, true},
		{-1, 0.2, Side, true},
		{0.2, -1, Back, false},
		{1, 1, FrontSide, false},
		{-1, 1, FrontSide, true},
		{1, -1, BackSide, false},
		{-1, -1, BackSide, true},
	} {
		p := Player{}
		p.X, p.Y = w.Spawn()
		p.Facing = 1
		for range 30 {
			p.Step(w, c.dx, c.dy, false)
		}
		if p.View != c.view || p.Flip() != c.flip {
			t.Errorf("dir (%v,%v): view %v facing %v, want view %v flip %v", c.dx, c.dy, p.View, p.Facing, c.view, c.flip)
		}
		if f := p.Frame(); art.Creature("walker", f) == nil {
			t.Errorf("missing frame %q", f)
		}
	}
}

func TestAnimalsShyButWarmToStillness(t *testing.T) {
	w := world.New(7)
	x, y := w.Spawn()
	deer := world.Thing{Kind: world.Deer, Var: 3, WX: int(x) + 60, WY: int(y)}
	a := newActor(deer)
	for range 120 {
		a.Update(w, x, y, 0) // walker approaching: keeps its distance
	}
	if d := math.Hypot(a.X-x, a.Y-y); d < 80 {
		t.Fatalf("deer stayed %.0f px from a moving walker", d)
	}
	for range 1200 {
		a.Update(w, x, y, 900) // walker has been still for a long while
	}
	if d := math.Hypot(a.X-x, a.Y-y); d > 60 {
		t.Fatalf("deer stayed %.0f px away from a still walker", d)
	}
}

// TestSectorHolds: a heading wobbling around a sector edge keeps one view; a clear turn changes it.
func TestSectorHolds(t *testing.T) {
	s := Sector(1, 0, -1) // right
	for i := range 200 {
		a := math.Pi/8 + 0.12*math.Sin(float64(i)/3) // swinging ±7° across the right/down-right edge
		if s = Sector(math.Sin(a+math.Pi/2), math.Cos(a+math.Pi/2), s); s != 2 {
			t.Fatalf("wobble %d flipped to sector %d", i, s)
		}
	}
	if s = Sector(1, 1, s); s != 1 {
		t.Errorf("a clear diagonal should turn to sector 1, got %d", s)
	}
}

// TestWanderNoLongStalls: over a long idle walk the walker never spends more than ~30 s getting nowhere (seats aside).
func TestWanderNoLongStalls(t *testing.T) {
	if testing.Short() {
		t.Skip("long walk")
	}
	for _, seed := range []uint64{7, 42, 99, 1234} {
		g := New(seed)
		var hist [][2]float64
		run, worst := 0, 0
		for i := range 20 * 60 * 60 {
			g.Update(Input{})
			if i%60 != 0 {
				continue
			}
			hist = append(hist, [2]float64{g.Player.X, g.Player.Y})
			n := len(hist)
			if n > 20 && !g.Player.Sitting && math.Hypot(g.Player.X-hist[n-21][0], g.Player.Y-hist[n-21][1]) < 40 {
				run++
				worst = max(worst, run)
				continue
			}
			run = 0
		}
		if worst+20 > 40 { // before the fix: 76–139 s pinned at a wading limit, circling a hilltop, or aiming at an unreachable dock
			t.Errorf("seed %d: stalled for %d s", seed, worst+20)
		}
	}
}
