package world

import (
	"math"
	"testing"
)

func TestDeterministicAcrossVisitOrder(t *testing.T) {
	a, b := New(7), New(7)
	pts := [][2]int{{0, 0}, {-1000000, 3}, {512, -777}, {13, 1 << 20}}
	for _, p := range pts {
		a.At(p[0], p[1])
	}
	for i := len(pts) - 1; i >= 0; i-- {
		p := pts[i]
		sa, ta := a.At(p[0], p[1])
		sb, tb := b.At(p[0], p[1])
		if sa != sb || ta != tb {
			t.Fatalf("point %v differs: %+v vs %+v", p, sa, sb)
		}
		if a.Cell(p[0]/CellW, p[1]/CellH) != b.Cell(p[0]/CellW, p[1]/CellH) {
			t.Fatalf("cell at %v differs", p)
		}
	}
}

// The world must never trap the walker: flood-fill walkable ground and reach far in every direction.
func TestReachableInAllDirections(t *testing.T) {
	for _, seed := range []uint64{1, 7, 42} {
		w := New(seed)
		sx, sy := w.Spawn()
		const step, radius = 8, 2400
		n := radius / step
		seen := map[[2]int]bool{{0, 0}: true}
		queue := [][2]int{{0, 0}}
		var reached [8]bool
		for len(queue) > 0 {
			c := queue[0]
			queue = queue[1:]
			if c[0]*c[0]+c[1]*c[1] > (n-2)*(n-2) {
				reached[int(math.Floor((math.Atan2(float64(c[1]), float64(c[0]))+math.Pi)/(math.Pi/4)))%8] = true
				continue
			}
			for _, d := range [4][2]int{{1, 0}, {-1, 0}, {0, 1}, {0, -1}} {
				nc := [2]int{c[0] + d[0], c[1] + d[1]}
				if seen[nc] || w.Depth(sx+float64(nc[0]*step), sy+float64(nc[1]*step)) >= WadeDepth {
					continue
				}
				seen[nc] = true
				queue = append(queue, nc)
			}
		}
		for i, ok := range reached {
			if !ok {
				t.Errorf("seed %d: octant %d unreachable from spawn (%.0f,%.0f)", seed, i, sx, sy)
			}
		}
	}
}

// TestDocksStayClear: no tree or bush grows over a dock, where its canopy would hide the planks and the boat.
func TestDocksStayClear(t *testing.T) {
	for _, seed := range []uint64{7, 42} {
		w := New(seed)
		for cy := -6; cy <= 6; cy++ {
			for cx := -6; cx <= 6; cx++ {
				dk, bt, ok := w.Dock(cx, cy)
				if !ok {
					continue
				}
				mx, my := (dk.WX+bt.WX)/2, (dk.WY+bt.WY)/2
				for y := floorDiv(my-40, CellH); y <= floorDiv(my+60, CellH); y++ {
					for x := floorDiv(mx-40, CellW); x <= floorDiv(mx+40, CellW); x++ {
						c := w.Cell(x, y)
						// trees reach up-screen: a trunk up to ~50 rows in front of the dock puts its canopy over it
						if (c.Kind == Broadleaf || c.Kind == Conifer || c.Kind == Bush) && math.Abs(float64(c.WX-mx)) < 24 && c.WY-my > -12 && c.WY-my < 50 {
							t.Errorf("seed %d: kind %d at %d,%d over the dock at %d,%d", seed, c.Kind, c.WX, c.WY, mx, my)
						}
					}
				}
			}
		}
	}
}
