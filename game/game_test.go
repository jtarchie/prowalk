package game

import (
	"image/png"
	"os"
	"testing"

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
		if i%3 == 0 {
			g.Draw(r)
		}
	}
	if n := g.Chunks.Len(); n > 400 {
		t.Fatalf("chunk cache grew to %d", n)
	}
}

func TestWanderNeverStuck(t *testing.T) {
	g := New(7)
	x0, y0 := g.Player.X, g.Player.Y
	for range 60 * 120 {
		g.Update(Input{})
	}
	if d := (g.Player.X-x0)*(g.Player.X-x0) + (g.Player.Y-y0)*(g.Player.Y-y0); d < 1500*1500 {
		t.Fatalf("wander covered only %.0f px in two minutes", d)
	}
}

func TestShot(t *testing.T) {
	out := os.Getenv("SHOT")
	if out == "" {
		t.Skip("set SHOT=path.png to dump a frame")
	}
	g := New(7)
	r := NewRenderer(480, 270)
	for range 240 {
		g.Update(Input{})
	}
	g.Draw(r)
	f, err := os.Create(out)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if err := png.Encode(f, r.Img); err != nil {
		t.Fatal(err)
	}
}

func BenchmarkDraw(b *testing.B) {
	g := New(7)
	r := NewRenderer(480, 270)
	g.Draw(r) // warm chunk cache
	for b.Loop() {
		g.Update(Input{})
		g.Draw(r)
	}
}
