package game

import (
	"testing"
	"time"

	"prowalk/world"
)

// Hot-path benchmarks; scripts/bench.sh compares them against a git ref. A frame has 16.6 ms at 60 fps.

// warmGame walks a little so actors, the dog and the chunk ring are set up, then lets the background bakers drain.
func warmGame(b *testing.B, w, h int, day float64, weather int) (*Game, *Renderer) {
	b.Helper()
	g := New(7)
	r := NewRenderer(w, h)
	for range 300 {
		g.Update(Input{})
		g.Draw(r)
	}
	g.Sky.Day, g.Sky.Target, g.Sky.Now = day, weather, weathers[weather]
	// let the background bakers finish the prefetch ring, or they compete with the timed frames for cores
	for range 200 {
		g.Draw(r)
		if len(g.Chunks.pending) == 0 {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	return g, r
}

// BenchmarkDraw480Day is a frame at the native 480x270 in plain daylight: terrain, sprites, no grade.
func BenchmarkDraw480Day(b *testing.B) {
	g, r := warmGame(b, 480, 270, 0.45, 1)
	b.ResetTimer()
	for b.Loop() {
		g.Draw(r)
	}
}

// BenchmarkDraw480Night is the native frame at night: the grade and every light pool on top.
func BenchmarkDraw480Night(b *testing.B) {
	g, r := warmGame(b, 480, 270, 0.95, 0)
	b.ResetTimer()
	for b.Loop() {
		g.Draw(r)
	}
}

// BenchmarkDraw960NightRain is the worst case: the wide view at 1080p, at night, in rain with clouds.
func BenchmarkDraw960NightRain(b *testing.B) {
	g, r := warmGame(b, 960, 540, 0.95, 4)
	before := g.Chunks.SyncBakes
	b.ResetTimer()
	for b.Loop() {
		g.Draw(r)
	}
	b.ReportMetric(float64(g.Chunks.SyncBakes-before)/float64(b.N), "syncbakes/op")
	b.ReportMetric(float64(len(g.Chunks.pending)), "pending")
}

// BenchmarkUpdate is one simulation tick of the idle walker: wander, the dog, animals, sky.
func BenchmarkUpdate(b *testing.B) {
	g, _ := warmGame(b, 480, 270, 0.45, 1)
	b.ResetTimer()
	for b.Loop() {
		g.Update(Input{})
	}
}

// BenchmarkBake is one chunk baked from the pure world function; the background bakers do this as you walk.
func BenchmarkBake(b *testing.B) {
	w := world.New(7)
	i := 0
	for b.Loop() {
		bake(w, i%64, i/64) // a fresh chunk each time, so nothing is cached
		i++
	}
}

// BenchmarkWalk is a tick and a frame while walking, faster than real time; syncbakes/op counts chunks the
// background bakers didn't have ready, which the frame then baked itself (a hitch in the real game).
func BenchmarkWalk(b *testing.B) {
	g, r := warmGame(b, 480, 270, 0.45, 1)
	before := g.Chunks.SyncBakes
	b.ResetTimer()
	for b.Loop() {
		g.Update(Input{DX: 1, DY: 0.3})
		g.Draw(r)
	}
	b.ReportMetric(float64(g.Chunks.SyncBakes-before)/float64(b.N), "syncbakes/op")
}
