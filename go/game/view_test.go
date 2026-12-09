package game

import "testing"

// TestViewSettles walks long routes and checks the zoom never flips back within a short time.
func TestViewSettles(t *testing.T) {
	for _, c := range []struct {
		name string
		in   Input
	}{{"wander", Input{}}, {"east", Input{DX: 1}}, {"south", Input{DY: 1}}} {
		g := New(7)
		last, switches, minGap := 0, 0, 1<<30
		wide := g.Wide
		for k := range 40000 {
			g.Update(c.in)
			if g.Wide != wide {
				wide = g.Wide
				if switches > 0 { // the hold only applies between switches
					minGap = min(minGap, k-last)
				}
				last = k
				switches++
			}
		}
		t.Logf("%-6s switches %d (per minute %.2f), shortest hold %.1fs", c.name, switches, float64(switches)/(40000/3600.0), float64(minGap)/60)
		if switches > 0 && minGap < 600 {
			t.Errorf("%s: view flipped after only %.1fs", c.name, float64(minGap)/60)
		}
	}
}
