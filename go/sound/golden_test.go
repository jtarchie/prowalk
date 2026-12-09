package sound

import (
	"os"
	"path/filepath"
	"testing"

	"prowalk/internal/golden"
)

// goldenOp is one call the C port replays: Set, Step, Muted or Read of n bytes; the C test mirrors this table.
type goldenOp struct {
	op    byte // 's' set, 't' step, 'm' mute, 'r' read
	p     Params
	g     Ground
	mute  bool
	bytes int
}

type goldenCase struct {
	name string
	seed uint64
	ops  []goldenOp
}

func secs(s float64) goldenOp { return goldenOp{op: 'r', bytes: int(s*Rate) * 8} }

// goldenCases covers every layer: all bird songs (calm), an owl (night), each ground plus an unknown one (steps).
func goldenCases() []goldenCase {
	steps := []goldenOp{{op: 's', p: Params{Wind: 0.15}}}
	for _, g := range []Ground{Grass, Path, Sand, Splash, Oar, Crunch, 9} {
		steps = append(steps, goldenOp{op: 't', g: g}, goldenOp{op: 'r', bytes: 1001}, secs(0.4))
	}
	steps = append(steps, goldenOp{op: 't', g: Grass}, goldenOp{op: 't', g: Path}, goldenOp{op: 't', g: Crunch}, secs(0.5))
	return []goldenCase{
		{"calm", 1, []goldenOp{{op: 's', p: Params{Wind: 0.1}}, secs(20)}},
		{"rain", 2, []goldenOp{{op: 's', p: Params{Wind: 0.3, Rain: 1}}, secs(4)}},
		{"wind", 7, []goldenOp{{op: 's', p: Params{Wind: 1}}, secs(3)}},
		{"night", 3, []goldenOp{{op: 's', p: Params{Night: 1, Fire: 0.8}}, secs(45)}},
		{"water", 4, []goldenOp{{op: 's', p: Params{Wind: 0.2, Water: 1, WaterPan: -0.5, Falls: 0.7, FallsPan: 0.6, Snow: 0.5}}, secs(4)}},
		{"steps", 5, steps},
		{"muted", 6, []goldenOp{{op: 's', p: Params{Wind: 0.5, Rain: 0.5}}, {op: 'm', mute: true}, {op: 't', g: Splash}, secs(1), {op: 'm'}, secs(1)}},
		{"change", 8, []goldenOp{{op: 's', p: Params{Wind: 0.1}}, secs(2), {op: 's', p: Params{Night: 0.7, Rain: 0.6, Snow: 0.4}}, secs(3), {op: 't', g: Oar}, secs(1)}},
	}
}

func TestGoldenSound(t *testing.T) {
	dir := golden.Dir(t, "sound")
	for _, c := range goldenCases() {
		s := New(c.seed)
		var out []byte
		for _, o := range c.ops {
			switch o.op {
			case 's':
				s.Set(o.p)
			case 't':
				s.Step(o.g)
			case 'm':
				s.Muted = o.mute
			case 'r':
				buf := make([]byte, o.bytes)
				n, _ := s.Read(buf)
				out = append(out, buf[:n]...)
			}
		}
		if err := os.WriteFile(filepath.Join(dir, c.name+".f32"), out, 0o644); err != nil {
			t.Fatal(err)
		}
	}
}
