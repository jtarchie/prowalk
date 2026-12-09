package art

import (
	"image"
	"path/filepath"
	"testing"

	"prowalk/internal/golden"
)

// goldenWorld is integer math and Hash only, so Go and C build identical samples: blocky steps for banks, ponds, every kind.
func goldenWorld(wx, wy int) Sample {
	h := float64(Hash(5, floorDiv(wx, 8), floorDiv(wy, 8))%36) + float64(posmod(wx+wy, 8))*0.5
	s := Sample{H: h, Kind: Kind(Hash(7, floorDiv(wx, 12), floorDiv(wy, 12)) % 7)}
	if Hash(6, floorDiv(wx, 16), floorDiv(wy, 16))%4 == 0 {
		s.WaterH = 20
	}
	s.Lush = float64(Hash(8, floorDiv(wx, 5), floorDiv(wy, 5))%100) / 100
	s.Gold = float64(Hash(9, floorDiv(wx, 9), floorDiv(wy, 9))%100) / 100
	if Hash(10, floorDiv(wx, 20), floorDiv(wy, 20))%3 == 0 {
		s.Frost = float64(Hash(11, wx, wy)%100) / 100
	}
	return s
}

func goldenScene() (*image.RGBA, *Depth) {
	img := image.NewRGBA(image.Rect(0, 0, 96, 72))
	d := Terrain(img, goldenWorld, -20, 30, 0.37, 48)
	return img, d
}

func cloneRGBA(img *image.RGBA) *image.RGBA {
	out := image.NewRGBA(img.Rect)
	copy(out.Pix, img.Pix)
	return out
}

// TestGoldenScene covers Terrain, blitting and shadows against its Depth, Upscale, and every light pass.
func TestGoldenScene(t *testing.T) {
	dir := golden.Dir(t, "art")
	img, d := goldenScene()
	golden.RGBA(t, filepath.Join(dir, "terrain.rgba"), img)
	var w golden.Writer
	w.I(int64(d.W))
	for _, r := range d.Row {
		w.I(int64(r))
	}
	w.Save(t, filepath.Join(dir, "terrain_depth.txt"))

	img2 := image.NewRGBA(image.Rect(0, 0, 40, 30))
	Terrain(img2, goldenWorld, 333, -41, 0.91, 30)
	golden.RGBA(t, filepath.Join(dir, "terrain2.rgba"), img2)

	b := cloneRGBA(img)
	tree, fox, rock := Broadleaf(3, Leaf), Creature("fox", "walkA"), Boulder(9, 6, true)
	CastShadow(b, tree, 30, 60)
	Blit(b, tree, 30, 60, false)
	Blit(b, fox, 70, 50, true)
	Blit(b, fox, 10, 20, false)
	CastShadowAt(b, d, rock, 60, 40, 120)
	BlitAt(b, d, rock, 60, 40, 120, false)
	BlitAt(b, d, fox, 50, 66, 150, true)
	CastShadowRows(b, d, tree, 80, 30, 110, 20, 33)
	CastShadowRows(b, nil, rock, 5, 70, 0, 66, 72)
	for i := range 40 {
		Shade(b, i*3-5, i*2-3, float64(i%7)/6)
	}
	golden.RGBA(t, filepath.Join(dir, "blit.rgba"), b)
	golden.RGBA(t, filepath.Join(dir, "upscale.rgba"), Upscale(b.SubImage(image.Rect(10, 5, 30, 20)).(*image.RGBA), 3))

	for m := Day; m <= Rain; m++ {
		g := cloneRGBA(img)
		Grade(g, m, 40, 30)
		golden.RGBA(t, filepath.Join(dir, "grade"+string(rune('0'+m))+".rgba"), g)
	}
	l := cloneRGBA(img)
	CloudShadows(l, 13, -7, 2.5)
	golden.RGBA(t, filepath.Join(dir, "clouds.rgba"), l)
	l = cloneRGBA(img)
	Grade(l, Night, 70, 10)
	Fireflies(l, 77, 60, 1.3)
	golden.RGBA(t, filepath.Join(dir, "fireflies.rgba"), l)
	l = cloneRGBA(img)
	RainStreaks(l, 5, 160, 0.6)
	RainStreaks(l, 6, 80, -0.4)
	golden.RGBA(t, filepath.Join(dir, "rain.rgba"), l)
}
