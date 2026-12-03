package world

import "testing"

// BenchmarkAt is one terrain sample, the call under baking, depth and surface queries.
func BenchmarkAt(b *testing.B) {
	w := New(7)
	i := 0
	for b.Loop() {
		w.At(i%4096, i/4096)
		i++
	}
}

// BenchmarkCell is one scatter cell decided: what grows there, after landmark, trail, ladder and dock clearances.
func BenchmarkCell(b *testing.B) {
	w := New(7)
	i := 0
	for b.Loop() {
		w.Cell(i%512, i/512)
		i++
	}
}

// BenchmarkSegments is the trail lookup a chunk bake starts with.
func BenchmarkSegments(b *testing.B) {
	w := New(7)
	i := 0
	for b.Loop() {
		x, y := float64(i%64*64), float64(i/64*64)
		w.Segments(x-8, y-8, x+72, y+72)
		i++
	}
}
