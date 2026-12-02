package sound

import (
	"encoding/binary"
	"math"
	"testing"
)

// rms renders a few seconds and reports loudness and peak, so layers stay balanced and never clip.
func rms(s *Synth, secs float64) (float64, float64) {
	buf := make([]byte, int(secs*Rate)*8)
	s.Read(buf)
	var sum, peak float64
	for i := 0; i < len(buf); i += 4 {
		v := float64(math.Float32frombits(binary.LittleEndian.Uint32(buf[i:])))
		sum += v * v
		peak = math.Max(peak, math.Abs(v))
	}
	return math.Sqrt(sum / float64(len(buf)/4)), peak
}

func TestLevels(t *testing.T) {
	for _, c := range []struct {
		name   string
		p      Params
		lo, hi float64
	}{
		{"calm day", Params{Wind: 0.1}, 0.01, 0.12},
		{"windy", Params{Wind: 1}, 0.05, 0.35},
		{"rain", Params{Wind: 0.3, Rain: 1}, 0.03, 0.35},
		{"river", Params{Wind: 0.1, Water: 1}, 0.03, 0.3},
		{"night", Params{Night: 1}, 0.005, 0.12},
	} {
		s := New(3)
		s.Set(c.p)
		s.cur = c.p
		r, pk := rms(s, 4)
		t.Logf("%-9s rms %.3f peak %.3f", c.name, r, pk)
		if r < c.lo || r > c.hi || pk > 0.95 {
			t.Errorf("%s out of range", c.name)
		}
	}
	s := New(3)
	s.Set(Params{Wind: 0.15}) // a calm day, the quietest bed in play
	s.cur = Params{Wind: 0.15}
	_, quiet := rms(s, 0.3)
	for _, g := range []Ground{Grass, Path, Sand, Splash, Crunch} {
		s.Step(g)
		r, pk := rms(s, 0.3)
		t.Logf("step %d rms %.3f peak %.3f", g, r, pk)
		// a step should poke just above the bed, not dominate it
		if pk < quiet*1.05 || pk > quiet*3 {
			t.Errorf("footstep %d peak %.3f against bed %.3f", g, pk, quiet)
		}
	}
}

func TestOarAudible(t *testing.T) {
	s := New(3)
	quiet, _ := rms(s, 0.5)
	s.Step(Oar)
	r, pk := rms(s, 0.5)
	t.Logf("oar rms %.3f peak %.3f (quiet %.3f)", r, pk, quiet)
	if r < quiet*1.3 || pk > 0.6 {
		t.Error("oar stroke should be soft but audible")
	}
}
