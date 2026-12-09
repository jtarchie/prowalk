// Package golden writes reference data from the Go tree for the C port to reproduce; tests skip unless GOLDEN names a directory.
package golden

import (
	"fmt"
	"image"
	"math"
	"os"
	"path/filepath"
	"testing"
)

// Dir is where goldens go, or "" when the run is an ordinary test run.
func Dir(t *testing.T, sub string) string {
	d := os.Getenv("GOLDEN")
	if d == "" {
		t.Skip("set GOLDEN=dir to write goldens")
	}
	d = filepath.Join(d, sub)
	if err := os.MkdirAll(d, 0o755); err != nil {
		t.Fatal(err)
	}
	return d
}

// Writer collects lines; floats go out as exact bit patterns so C can compare with whatever tolerance it needs.
type Writer struct{ lines []string }

func (w *Writer) F(v float64) { w.lines = append(w.lines, fmt.Sprintf("f %016x", math.Float64bits(v))) }
func (w *Writer) I(v int64)   { w.lines = append(w.lines, fmt.Sprintf("i %d", v)) }
func (w *Writer) U(v uint64)  { w.lines = append(w.lines, fmt.Sprintf("u %d", v)) }
func (w *Writer) S(s string)  { w.lines = append(w.lines, "s "+s) }

func (w *Writer) Save(t *testing.T, path string) {
	f, err := os.Create(path)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	for _, l := range w.lines {
		fmt.Fprintln(f, l)
	}
}

// RGBA writes "W H\n" and then raw RGBA rows: trivial for C to read, no PNG decoder needed.
func RGBA(t *testing.T, path string, img *image.RGBA) {
	f, err := os.Create(path)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	b := img.Bounds()
	fmt.Fprintf(f, "%d %d\n", b.Dx(), b.Dy())
	for y := b.Min.Y; y < b.Max.Y; y++ {
		o := img.PixOffset(b.Min.X, y)
		f.Write(img.Pix[o : o+4*b.Dx()])
	}
}
