// Command artgen renders the art generators to PNG/GIF previews for the design canvas.
package main

import (
	"flag"
	"image"
	"image/png"
	"log"
	"os"
	"path/filepath"

	"prowalk/art"
)

func save(dir, name string, img *image.RGBA, k int) {
	f, err := os.Create(filepath.Join(dir, name))
	if err != nil {
		log.Fatal(err)
	}
	defer f.Close()
	if err := png.Encode(f, art.Upscale(img, k)); err != nil {
		log.Fatal(err)
	}
}

func flat(wx, wy int) art.Sample { return art.Sample{H: 0, WaterH: -1, Kind: art.KGrass, Lush: 0.5} }

func main() {
	out := flag.String("out", ".", "output directory")
	hx := flag.Int("hx", 0, "hero camera x")
	hy := flag.Int("hy", 0, "hero camera y")
	only := flag.String("only", "", "render a single output: mound|critters|walk|gif")
	flag.Parse()
	run := func(name string) bool { return *only == "" || *only == name }

	if run("mound") {
		mound := func(wx, wy int) art.Sample {
			dx, dy := float64(wx-160)/70, float64(wy-150)/60
			h := 40 / (1 + (dx*dx+dy*dy)*1.6)
			dx2, dy2 := float64(wx-250)/40, float64(wy-200)/36
			h += 18 / (1 + (dx2*dx2+dy2*dy2)*2)
			return art.Sample{H: h, WaterH: -1, Kind: art.KGrass, Lush: 0.5}
		}
		img := image.NewRGBA(image.Rect(0, 0, 320, 180))
		d := art.Terrain(img, mound, 0, 0, 0, 60)
		tr := art.Broadleaf(3, art.Leaf)
		for _, p := range [][2]int{{160, 150}, {120, 230}, {250, 200}} {
			s := mound(p[0], p[1])
			y := int(float64(p[1])*art.Squash - s.H)
			art.CastShadowAt(img, d, tr, p[0], y, p[1])
			art.BlitAt(img, d, tr, p[0], y, p[1], false)
		}
		save(*out, "mound.png", img, 4)
	}

	if run("critters") {
		crit := image.NewRGBA(image.Rect(0, 0, 25*32, 40))
		art.Terrain(crit, flat, 0, 0, 0, 0)
		frames := [][2]string{{"walker", "front"}, {"walker", "frontA"}, {"walker", "frontB"}, {"walker", "back"}, {"walker", "backA"}, {"walker", "backB"}, {"walker", "side"}, {"walker", "walkA"}, {"walker", "walkB"},
			{"rabbit", "idle"}, {"rabbit", "hop"}, {"fox", "idle"}, {"fox", "walkA"},
			{"deer", "idle"}, {"deer", "walkA"}, {"duck", "idle"}, {"bird", "up"}, {"bird", "down"},
			{"dog", "idle"}, {"dog", "wag"}, {"dog", "walkA"}, {"dog", "walkB"}, {"dog", "sniff"}, {"dog", "sit"}, {"dog", "lie"}}
		for i, f := range frames {
			s := art.Creature(f[0], f[1])
			art.CastShadow(crit, s, i*32+16, 34)
			art.Blit(crit, s, i*32+16, 34, false)
		}
		save(*out, "critters.png", crit, 4)
	}

	if run("landmarks") {
		lm := image.NewRGBA(image.Rect(0, 0, 360, 130))
		art.Terrain(lm, flat, 0, 0, 0, 0)
		items := []struct {
			s *art.Sprite
			x int
		}{{art.GiantTree(5, art.Leaf), 60}, {art.StandingStone(1), 140}, {art.StandingStone(2), 156}, {art.StandingStone(3), 172},
			{art.Tower(4), 220}, {art.Bench(5), 262}, {art.Shrine(6), 290}, {art.Signpost(7), 318}, {art.Creature("walker", "sit"), 262}}
		for _, it := range items {
			art.CastShadow(lm, it.s, it.x, 122)
			art.Blit(lm, it.s, it.x, 122, false)
		}
		save(*out, "landmarks.png", lm, 4)
	}
	if run("walk") {
		walk(*out)
	}
	if run("gif") {
		animate(*out, *hx, *hy)
	}
}
