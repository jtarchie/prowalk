package art

import (
	"math/rand/v2"
	"path/filepath"
	"testing"

	"prowalk/internal/golden"
)

func TestGoldenCore(t *testing.T) {
	dir := golden.Dir(t, "core")
	var w golden.Writer
	for _, s := range [][2]uint64{{1, 2}, {42, 77}, {0xdeadbeef, 5}} {
		r := rand.New(rand.NewPCG(s[0], s[1]))
		for range 50 {
			w.F(r.Float64())
			w.I(int64(r.IntN(7)))
			w.I(int64(r.IntN(1000003)))
			w.I(int64(r.IntN(64)))
		}
	}
	w.Save(t, filepath.Join(dir, "rand.txt"))
	w = golden.Writer{}
	for i := range 200 {
		x, y := i*37-3000, i*-53+1700
		w.U(Hash(uint64(i), x, y))
		w.F(Rand01(9, x, y))
		fx, fy := float64(x)*0.0137, float64(y)*0.0211
		w.F(Noise(uint64(i), fx, fy))
		w.F(FBM(uint64(i), fx, fy, 4))
	}
	w.Save(t, filepath.Join(dir, "noise.txt"))
}
