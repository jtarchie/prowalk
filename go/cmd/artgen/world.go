package main

import (
	"image"
	"image/color"
	"image/gif"
	"log"
	"math"
	"os"
	"path/filepath"
	"sort"

	"prowalk/art"
	wpkg "prowalk/world"
)

const seed = 7

type world struct{ *wpkg.World }

func newWorld() *world { return &world{wpkg.New(seed)} }

type theme = wpkg.Theme

func (w *world) at(wx, wy int) (art.Sample, theme) { return w.World.At(wx, wy) }

func (w *world) sample(wx, wy int) art.Sample { return w.World.Sample(wx, wy) }

type thing struct {
	s      *art.Sprite
	x, y   int
	row    int
	flip   bool
	shadow bool
}

func (w *world) place(s *art.Sprite, wx, wy, ox, oy int, flip, shadow bool) thing {
	sm := w.sample(wx, wy)
	return thing{s: s, x: wx - ox, y: int(math.Floor(float64(wy)*art.Squash-math.Max(sm.H, sm.WaterH))) - oy, row: wy, flip: flip, shadow: shadow}
}

// scatter reuses the game's cell rules so previews match what the player will see.
func (w *world) scatter(ox, oy, wd, ht int, frame int) []thing {
	var out []thing
	y0, y1 := int(float64(oy-20)/art.Squash)/wpkg.CellH-1, int(float64(oy+ht+120)/art.Squash)/wpkg.CellH
	for cy := y0; cy <= y1; cy++ {
		for cx := (ox-30)/wpkg.CellW - 1; cx <= (ox+wd+30)/wpkg.CellW; cx++ {
			t := w.Cell(cx, cy)
			if t.Kind == wpkg.None {
				continue
			}
			fr := t.Frames()
			out = append(out, w.place(t.Sprite(fr[frame%len(fr)]), t.WX, t.WY, ox, oy, t.Flip, t.Shadow))
		}
	}
	return out
}

func (w *world) frame(ox, oy, wd, ht int, t float64, frame int) *image.RGBA {
	img := image.NewRGBA(image.Rect(0, 0, wd, ht))
	d := art.Terrain(img, w.sample, ox, oy, t, 130)
	walker := w.place(art.Creature("walker", []string{"walkA", "side", "walkB", "side"}[frame%4]), ox+wd/2, int(float64(oy+ht/2+20)/art.Squash), ox, oy, false, true)
	things := append(w.scatter(ox, oy, wd, ht, frame/3), walker)
	sort.SliceStable(things, func(i, j int) bool { return things[i].row < things[j].row })
	for _, th := range things {
		if th.shadow {
			art.CastShadowAt(img, d, th.s, th.x, th.y, th.row)
		}
	}
	for _, th := range things {
		art.BlitAt(img, d, th.s, th.x, th.y, th.row, th.flip)
	}
	return img
}

// findPath picks a long walk that is mostly land and crosses the most theme change.
func findPath(length int) (int, int) {
	w := newWorld()
	best, bx, by := -1e9, 0, 0
	for cy := -8; cy <= 8; cy++ {
		for cx := -4; cx <= 4; cx++ {
			ox, oy := cx*1200, cy*400
			land, n := 0.0, 0.0
			lo, hi := [3]float64{9, 9, 9}, [3]float64{-9, -9, -9}
			for x := 0; x < length+480; x += 40 {
				for _, y := range []int{0, 180, 360} {
					s, th := w.at(ox+x, int(float64(oy)/art.Squash)+y)
					n++
					if s.H > s.WaterH {
						land++
					}
					for i, v := range [3]float64{th.Gold, th.Wood, th.Autumn} {
						lo[i], hi[i] = math.Min(lo[i], v), math.Max(hi[i], v)
					}
				}
			}
			score := (hi[0] - lo[0]) + (hi[1] - lo[1]) + 0.6*(hi[2]-lo[2]) - math.Abs(land/n-0.82)*4
			if score > best {
				best, bx, by = score, ox, oy
			}
		}
	}
	log.Printf("path %d,%d score %.2f", bx, by, best)
	return bx, by
}

// walk pans the camera across theme boundaries; the water phase t is periodic so it never hitches.
func walk(dir string) {
	const length, step = 3600, 16
	ox, oy := findPath(length)
	w := newWorld()
	var frames []*image.RGBA
	for i, x := 0, 0; x <= length; i, x = i+1, x+step {
		frames = append(frames, w.frame(ox+x, oy, 480, 270, math.Mod(float64(i)/24, 1), i/2))
	}
	writeGIF(filepath.Join(dir, "walk.gif"), frames, 6)
	save(dir, "panorama.png", w.frame(ox, oy, length+480, 270, 0, 0), 1)
}

// animate writes a seamless loop of one spot.
func animate(dir string, ox, oy int) {
	w := newWorld()
	const n = 24
	var frames []*image.RGBA
	for i := range n {
		frames = append(frames, w.frame(ox, oy, 480, 270, float64(i)/n, i/3))
	}
	writeGIF(filepath.Join(dir, "loop.gif"), frames, 12)
}

func writeGIF(path string, frames []*image.RGBA, delay int) {
	pal := buildPalette(frames)
	g := &gif.GIF{LoopCount: 0}
	idx := map[color.RGBA]uint8{}
	for _, f := range frames {
		p := image.NewPaletted(f.Rect, pal)
		for y := range f.Rect.Dy() {
			for x := range f.Rect.Dx() {
				c := f.RGBAAt(x, y)
				i, ok := idx[c]
				if !ok {
					i = uint8(pal.Index(c))
					idx[c] = i
				}
				p.SetColorIndex(x, y, i)
			}
		}
		g.Image = append(g.Image, p)
		g.Delay = append(g.Delay, delay)
	}
	fh, err := os.Create(path)
	if err != nil {
		log.Fatal(err)
	}
	defer fh.Close()
	if err := gif.EncodeAll(fh, g); err != nil {
		log.Fatal(err)
	}
}

// buildPalette keeps the 256 most common colours; ramp-based art rarely needs more.
func buildPalette(frames []*image.RGBA) color.Palette {
	count := map[color.RGBA]int{}
	for _, f := range frames {
		for i := 0; i < len(f.Pix); i += 4 {
			count[color.RGBA{f.Pix[i], f.Pix[i+1], f.Pix[i+2], 255}]++
		}
	}
	type kv struct {
		c color.RGBA
		n int
	}
	var all []kv
	for c, n := range count {
		all = append(all, kv{c, n})
	}
	sort.Slice(all, func(i, j int) bool { return all[i].n > all[j].n })
	log.Printf("gif: %d unique colours", len(all))
	pal := color.Palette{}
	for _, e := range all[:min(256, len(all))] {
		pal = append(pal, e.c)
	}
	return pal
}
