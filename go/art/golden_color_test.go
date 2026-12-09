package art

import (
	"image/color"
	"math"
	"path/filepath"
	"testing"

	"prowalk/internal/golden"
)

func packRGBA(c color.RGBA) uint64 {
	return uint64(c.R)<<24 | uint64(c.G)<<16 | uint64(c.B)<<8 | uint64(c.A)
}

// TestGoldenColor dumps the palette and every per-pixel colour function over grids that reach each branch.
func TestGoldenColor(t *testing.T) {
	dir := golden.Dir(t, "art")
	var w golden.Writer
	c := func(v color.RGBA) { w.U(packRGBA(v)) }

	for _, r := range []Ramp{Grass, GoldGrass, Leaf, Autumn, Pine, Bark, Dirt, Stone, Sand, Water, Snow, Ice} {
		w.I(int64(len(r)))
		for i := -2; i < len(r)+2; i++ {
			c(r.At(i))
		}
		for i := range 60 {
			x, y := i*7-200, i*-5+33
			c(r.Pick(float64(i)/50-0.1, x, y, float64(i%5)*0.25))
		}
	}
	for _, p := range Petals {
		w.S(p[0])
		w.S(p[1])
	}
	c(FrostColor)
	w.I(int64(LanternGlow.X))
	w.I(int64(LanternGlow.Y))
	w.I(DockLen)
	w.F(Squash)
	for y := -5; y < 5; y++ {
		for x := -5; x < 5; x++ {
			w.F(Bayer(x, y))
		}
	}
	for i := range 400 {
		a := float64(i-200) * 0.0731
		w.F(sinT(a))
	}

	kinds := []Kind{KGrass, KMeadow, KSand, KWater, KRock, KSnow, KIce}
	for _, k := range kinds {
		for i := range 400 {
			wx, wy := i*13-2600, i*-7+1400
			s := Sample{H: 3, Kind: k, Lush: Rand01(1, i, 0), Gold: Rand01(2, i, 0), Snow: Rand01(3, i, 0)}
			if i%3 != 0 {
				s.Frost = Rand01(4, i, 0)
			}
			dx, dy := (Rand01(5, i, 0)-0.5)*6, (Rand01(6, i, 0)-0.5)*6
			c(LandColor(s, wx, wy, dx, dy))
		}
	}
	for _, k := range kinds {
		for wx := -50; wx <= 50; wx += 9 {
			for span := 1; span <= 12; span++ {
				for f := 0; f <= span; f++ {
					c(BankColor(k, wx, f, span))
				}
			}
		}
	}
	for _, depth := range []float64{0.1, 0.3, 0.5, 0.7, 0.74, 1, 2, 3.9, 5, 10, 14, 20} {
		for _, tt := range []float64{0, 0.13, 0.5, 0.77, 0.99} {
			for wy := -14; wy <= 14; wy++ {
				for i := range 15 {
					wx := i*11 - 150
					c(WaterColor(depth, wx, wy, tt))
				}
			}
		}
	}
	for wy := -20; wy <= 20; wy += 3 {
		for wx := -60; wx <= 60; wx += 5 {
			w.F(WaterNoise(wx, wy))
			c(WaterColorN(2.5, wx, wy, 0.4, Rand01(8, wx, wy)))
		}
	}
	for _, gw := range [][2]float64{{0.2, 0.3}, {0.7, 0.3}, {0.2, 0.8}, {0.7, 0.8}} {
		for i := range 300 {
			wx, wy := i*17-2000, i*-3+77
			dx, dy := (Rand01(9, i, 0)-0.5)*5, (Rand01(10, i, 0)-0.5)*5
			c(PathColor(gw[0], gw[1], wx, wy, dx, dy, Rand01(11, i, 0)))
		}
	}
	for i := range 200 {
		h := Hash(12, i, 0)
		col := color.RGBA{uint8(h), uint8(h >> 8), uint8(h >> 16), 255}
		k := float64(i%11) / 10
		c(Frosted(col, k))
		c(Darken(col, k))
	}
	// the C port carries its own Go-exact Sin, Cos, Atan2, Pow and Hypot; libm differs in the last bit
	for i := range 2000 {
		a := float64(i-1000) * 0.0123
		b := float64(i%37) - 18.5
		w.F(math.Sin(a))
		w.F(math.Cos(a))
		w.F(math.Atan2(a, b))
		w.F(math.Hypot(a, b))
		w.F(math.Pow(float64(i)/2000, 0.85))
		w.F(math.Pow(math.Abs(a)+0.01, 2))
	}
	w.Save(t, filepath.Join(dir, "color.txt"))
}
