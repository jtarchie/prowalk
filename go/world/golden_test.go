package world

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"

	"prowalk/art"
	"prowalk/internal/golden"
)

// The C test replays each file in order: Go writes the query inputs as well as the answers, so search logic lives only here.

var goldenSeeds = []uint64{1, 7, 42, 0xdeadbeef}

func b2i(b bool) int64 {
	if b {
		return 1
	}
	return 0
}

func emitThing(g *golden.Writer, t Thing) {
	g.I(int64(t.Kind))
	g.U(t.Var)
	g.I(int64(t.WX))
	g.I(int64(t.WY))
	g.I(b2i(t.Flip))
	g.I(b2i(t.Shadow))
	g.I(b2i(t.Autumn))
	g.I(b2i(t.Snowy))
}

func emitSample(g *golden.Writer, s art.Sample, th Theme) {
	g.F(s.H)
	g.F(s.WaterH)
	g.I(int64(s.Kind))
	g.F(s.Lush)
	g.F(s.Gold)
	g.F(s.Snow)
	g.F(s.Frost)
	g.F(th.Gold)
	g.F(th.Wood)
	g.F(th.Autumn)
	g.F(th.Cold)
}

func TestGoldenAt(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	kinds := map[art.Kind]bool{}
	for _, seed := range goldenSeeds {
		w := New(seed)
		var pts [][2]int
		for y := -3000; y <= 3000; y += 97 {
			for x := -3000; x <= 3000; x += 89 {
				pts = append(pts, [2]int{x, y})
			}
		}
		pts = append(pts, [2]int{-1000000, 3}, [2]int{512, -777}, [2]int{13, 1 << 20}, [2]int{-7, -9})
		// snow and ice live only in cold regions, so hunt for a few of every kind
		found := map[art.Kind]int{}
		for y := -40000; y <= 40000 && len(found) < 6; y += 211 {
			for x := -40000; x <= 40000; x += 197 {
				k := w.Sample(x, y).Kind
				if found[k] < 3 {
					found[k]++
					for d := 0; d < 4; d++ {
						pts = append(pts, [2]int{x + d*3, y + d})
					}
				}
			}
		}
		g.U(seed)
		g.I(int64(len(pts)))
		for _, p := range pts {
			g.I(int64(p[0]))
			g.I(int64(p[1]))
			s, th := w.At(p[0], p[1])
			kinds[s.Kind] = true
			emitSample(&g, s, th)
			// fractional samples exercise the bilinear blend and floor of negatives
			fx, fy := float64(p[0])+0.37, float64(p[1])-0.61
			s, th = w.AtF(fx, fy)
			emitSample(&g, s, th)
			d, sf := w.DepthSurface(fx, fy)
			g.F(w.Depth(fx, fy))
			g.F(w.Surface(fx, fy))
			g.F(d)
			g.F(sf)
		}
	}
	for _, k := range []art.Kind{art.KGrass, art.KMeadow, art.KSand, art.KRock, art.KSnow, art.KIce} {
		if !kinds[k] {
			t.Fatalf("no sample of kind %d", k)
		}
	}
	g.Save(t, filepath.Join(dir, "at.txt"))
}

func TestGoldenCells(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	seen := map[Kind]bool{}
	snowy, autumn := false, false
	for _, seed := range goldenSeeds {
		w := New(seed)
		var cells [][2]int
		for cy := -25; cy <= 25; cy++ {
			for cx := -25; cx <= 25; cx++ {
				cells = append(cells, [2]int{cx, cy})
			}
		}
		// rare kinds (hollow logs, snowy conifers, ducks) need a wider hunt
		got := map[Kind]int{}
		gotSnowy := 0
		for cy := -400; cy <= 400; cy += 7 {
			for cx := -400; cx <= 400; cx += 5 {
				c := w.Cell(cx, cy)
				if got[c.Kind] < 3 || (c.Snowy && gotSnowy < 3) {
					got[c.Kind]++
					if c.Snowy {
						gotSnowy++
					}
					cells = append(cells, [2]int{cx, cy})
				}
			}
		}
		g.U(seed)
		g.I(int64(len(cells)))
		for _, c := range cells {
			g.I(int64(c[0]))
			g.I(int64(c[1]))
			th := w.Cell(c[0], c[1])
			seen[th.Kind] = true
			snowy = snowy || th.Snowy
			autumn = autumn || th.Autumn
			emitThing(&g, th)
		}
	}
	for k := None; k <= HollowLog; k++ {
		if k >= GiantOak && k < HollowLog {
			continue // landmark-only kinds
		}
		if !seen[k] {
			t.Fatalf("no cell of kind %d", k)
		}
	}
	if !snowy || !autumn {
		t.Fatalf("snowy %v autumn %v", snowy, autumn)
	}
	g.Save(t, filepath.Join(dir, "cells.txt"))
}

func TestGoldenLandmarks(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	seen := map[LKind]bool{}
	thingKinds := map[Kind]bool{}
	for _, seed := range goldenSeeds {
		w := New(seed)
		var cells [][2]int
		for cy := -10; cy <= 10; cy++ {
			for cx := -10; cx <= 10; cx++ {
				cells = append(cells, [2]int{cx, cy})
			}
		}
		got := map[LKind]int{}
		for cy := -60; cy <= 60; cy++ {
			for cx := -60; cx <= 60; cx += 3 {
				l := w.Landmark(cx, cy)
				if got[l.Kind] < 2 {
					got[l.Kind]++
					cells = append(cells, [2]int{cx, cy})
				}
			}
		}
		g.U(seed)
		g.I(int64(len(cells)))
		for _, c := range cells {
			l := w.Landmark(c[0], c[1])
			seen[l.Kind] = true
			g.I(int64(c[0]))
			g.I(int64(c[1]))
			g.I(int64(l.Kind))
			g.F(l.X)
			g.F(l.Y)
			g.F(l.FX)
			g.F(l.FY)
			g.U(l.Var)
			g.F(l.clearing())
			ts := l.Things()
			g.I(int64(len(ts)))
			for _, th := range ts {
				thingKinds[th.Kind] = true
				emitThing(&g, th)
			}
		}
	}
	for k := LNone; k <= LFalls; k++ {
		if !seen[k] {
			t.Fatalf("no landmark of kind %d", k)
		}
	}
	for _, k := range []Kind{Dog, Rabbit, Fox, Waterfall, Torch, Lantern, Campfire, Maple, StandingStone} {
		if !thingKinds[k] {
			t.Fatalf("no landmark thing of kind %d", k)
		}
	}
	g.Save(t, filepath.Join(dir, "landmarks.txt"))
}

func TestGoldenTrails(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	puddles, hit, miss := 0, 0, 0
	for _, seed := range goldenSeeds {
		w := New(seed)
		boxes := [][4]float64{{-2000, -2000, 2000, 2000}, {0, 0, 256, 256}, {-300.5, 120.25, -44, 376}, {-40000, -40000, -39000, -39000}}
		for cy := -3; cy <= 3; cy++ {
			for cx := -3; cx <= 3; cx++ {
				if l := w.Landmark(cx, cy); l.Kind != LNone {
					boxes = append(boxes, [4]float64{l.X - 40, l.Y - 40, l.X + 40, l.Y + 40}, [4]float64{l.X - 300, l.Y - 200, l.X + 300, l.Y + 200})
				}
			}
		}
		g.U(seed)
		g.I(int64(len(boxes)))
		var probe []Seg
		for _, b := range boxes {
			for _, v := range b {
				g.F(v)
			}
			segs := w.Segments(b[0], b[1], b[2], b[3])
			g.I(int64(len(segs)))
			for _, s := range segs {
				g.F(s.AX)
				g.F(s.AY)
				g.F(s.BX)
				g.F(s.BY)
			}
			if len(probe) < 300 {
				probe = append(probe, segs...)
			}
			ps := w.Puddles(b[0], b[1], b[2], b[3])
			puddles += len(ps)
			g.I(int64(len(ps)))
			for _, p := range ps {
				g.F(p.X)
				g.F(p.Y)
				g.F(p.RX)
				g.F(p.RY)
			}
		}
		var pts [][2]float64
		for i, s := range probe {
			if i%3 != 0 {
				continue
			}
			mx, my := (s.AX+s.BX)/2, (s.AY+s.BY)/2
			for _, o := range [][2]float64{{0, 0}, {2.5, -1}, {-6.5, 3}, {14, 9}, {-45, 30}} {
				pts = append(pts, [2]float64{mx + o[0], my + o[1]})
			}
		}
		pts = append(pts, [2]float64{-40000.5, -40000.5}, [2]float64{0, 0})
		g.I(int64(len(pts)))
		for _, p := range pts {
			g.F(p[0])
			g.F(p[1])
			g.F(w.PathDist(p[0], p[1]))
			g.F(w.PathWidth(p[0], p[1]))
			g.F(SegDist(probe, p[0], p[1]))
			for _, r := range []float64{4, 40} {
				px, py, dx, dy, ok := w.NearestOnTrail(p[0], p[1], r)
				if ok {
					hit++
				} else {
					miss++
				}
				g.I(b2i(ok))
				g.F(px)
				g.F(py)
				g.F(dx)
				g.F(dy)
			}
		}
		// SegDist above is over this exact list, so the C side needs it too
		g.I(int64(len(probe)))
		for _, s := range probe {
			g.F(s.AX)
			g.F(s.AY)
			g.F(s.BX)
			g.F(s.BY)
		}
	}
	if puddles == 0 || hit == 0 || miss == 0 {
		t.Fatalf("puddles %d hit %d miss %d", puddles, hit, miss)
	}
	g.Save(t, filepath.Join(dir, "trails.txt"))
}

func TestGoldenDocksLadders(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	dirs := map[uint64]bool{}
	ladders := 0
	for _, seed := range goldenSeeds {
		w := New(seed)
		g.U(seed)
		const n = 14
		for cy := -n; cy <= n; cy++ {
			for cx := -n; cx <= n; cx++ {
				dk, bt, ok := w.Dock(cx, cy)
				g.I(b2i(ok))
				emitThing(&g, dk)
				emitThing(&g, bt)
				if ok {
					dirs[dk.Var%4] = true
				}
				l, lok := w.Ladder(cx, cy)
				g.I(b2i(lok))
				g.F(l.X)
				g.F(l.Foot)
				g.F(l.Top)
				g.I(int64(l.H))
				emitThing(&g, l.Thing())
				if lok {
					ladders++
				}
			}
		}
		// nearDock and nearLadder, probed around every hit, since Cell only shows them through what is missing
		var pts [][2]float64
		for cy := -n; cy <= n; cy++ {
			for cx := -n; cx <= n; cx++ {
				if dk, _, ok := w.Dock(cx, cy); ok {
					for _, o := range [][2]float64{{0, 0}, {20, 10}, {-29, 54}, {31, -31}} {
						pts = append(pts, [2]float64{float64(dk.WX) + o[0], float64(dk.WY) + o[1]})
					}
				}
				if l, ok := w.Ladder(cx, cy); ok {
					for _, o := range [][2]float64{{0, 0}, {17.5, 0}, {-18.5, -31}, {3, 32}} {
						pts = append(pts, [2]float64{l.X + o[0], l.Foot + o[1]})
					}
				}
			}
		}
		g.I(int64(len(pts)))
		for _, p := range pts {
			g.F(p[0])
			g.F(p[1])
			g.I(b2i(w.nearDock(p[0], p[1], 30)))
			g.I(b2i(w.nearLadder(p[0], p[1], 18)))
		}
	}
	if len(dirs) < 4 || ladders == 0 {
		t.Fatalf("dock dirs %v ladders %d", dirs, ladders)
	}
	g.Save(t, filepath.Join(dir, "docks.txt"))
}

func TestGoldenSpawn(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	seeds := append([]uint64{3, 99, 2024}, goldenSeeds...)
	g.I(int64(len(seeds)))
	for _, seed := range seeds {
		x, y := New(seed).Spawn()
		g.U(seed)
		g.F(x)
		g.F(y)
	}
	g.Save(t, filepath.Join(dir, "spawn.txt"))
}

// goldenFrames are the frame names the C test maps back from their index.
var goldenFrames = []string{"", "idle", "walkA", "hop", "lit", "0", "1", "2", "3"}

func frameIndex(f string) int64 {
	for i, s := range goldenFrames {
		if s == f {
			return int64(i)
		}
	}
	panic("unknown frame " + f)
}

func TestGoldenSprites(t *testing.T) {
	dir := golden.Dir(t, "world")
	var g golden.Writer
	var pix bytes.Buffer
	for k := None; k <= Campfire; k++ {
		vars := []uint64{0, 1, 42, 0xdeadbeefcafe, 0x123456789abcdef3}
		if k == LadderK {
			vars = []uint64{12, 30, 47}
		}
		for _, v := range vars {
			for _, autumn := range []bool{false, true} {
				for _, snowy := range []bool{false, true} {
					th := Thing{Kind: k, Var: v, Autumn: autumn, Snowy: snowy}
					frames := th.Frames()
					switch k {
					case Torch, Campfire:
						frames = []string{"", "0", "1", "2", "3"}
					case Lantern:
						frames = []string{"", "lit"}
					}
					g.I(int64(len(frames)))
					emitThing(&g, th)
					g.I(b2i(th.Seat()))
					for _, f := range frames {
						g.I(frameIndex(f))
						s := th.Sprite(f)
						if s == nil {
							g.I(-1)
							continue
						}
						bd := s.Img.Bounds()
						for _, n := range []int{bd.Dx(), bd.Dy(), s.AX, s.AY, s.ShadowRX, s.ShadowRY, s.ShadowOX} {
							g.I(int64(n))
						}
						for y := bd.Min.Y; y < bd.Max.Y; y++ {
							o := s.Img.PixOffset(bd.Min.X, y)
							pix.Write(s.Img.Pix[o : o+4*bd.Dx()])
						}
					}
				}
			}
		}
	}
	g.I(-2) // end marker
	g.Save(t, filepath.Join(dir, "sprites.txt"))
	if err := os.WriteFile(filepath.Join(dir, "sprites.bin"), pix.Bytes(), 0o644); err != nil {
		t.Fatal(err)
	}
}
