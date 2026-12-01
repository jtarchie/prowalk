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
)

const seed = 7

type world struct {
	cache map[[2]int][5]float64
}

func newWorld() *world { return &world{cache: map[[2]int][5]float64{}} }

const grid = 4

func clamp01(v float64) float64 { return math.Max(0, math.Min(1, v)) }

// node caches terrain and theme weights on a coarse grid; bilinear sampling keeps everything smooth and cheap.
func (w *world) node(gx, gy int) [5]float64 {
	k := [2]int{gx, gy}
	if v, ok := w.cache[k]; ok {
		return v
	}
	fx, fy := float64(gx*grid), float64(gy*grid)
	h := (art.FBM(seed, fx/380, fy/300, 4) - 0.36) * 150
	rv := math.Abs(art.FBM(seed+2, fx/620, fy/480, 3) - 0.5)
	if rv < 0.035 {
		k := 1 - rv/0.035
		k = k * k * (3 - 2*k)
		h = h*(1-k) + (-7)*k // river valley eases down to the waterline
	}
	m := art.FBM(seed+1, fx/500, fy/400, 3)
	// themes: huge, slow fields so a region lasts a minute or two of walking and fades into the next
	gold := clamp01((art.FBM(seed+20, fx/1500, fy/1200, 2) - 0.45) / 0.12)
	wood := clamp01((art.FBM(seed+21, fx/1300, fy/1100, 2) - 0.47) / 0.12)
	autumn := clamp01((art.FBM(seed+22, fx/1700, fy/1400, 2) - 0.55) / 0.1)
	v := [5]float64{h, m, gold, wood, autumn}
	w.cache[k] = v
	return v
}

type theme struct{ gold, wood, autumn float64 }

func (w *world) at(wx, wy int) (art.Sample, theme) {
	gx, gy := int(math.Floor(float64(wx)/grid)), int(math.Floor(float64(wy)/grid))
	tx, ty := float64(wx-gx*grid)/grid, float64(wy-gy*grid)/grid
	a, b, c, d := w.node(gx, gy), w.node(gx+1, gy), w.node(gx, gy+1), w.node(gx+1, gy+1)
	lerp := func(i int) float64 {
		top := a[i] + (b[i]-a[i])*tx
		bot := c[i] + (d[i]-c[i])*tx
		return top + (bot-top)*ty
	}
	h, m := lerp(0), lerp(1)
	th := theme{lerp(2), lerp(3), lerp(4)}
	s := art.Sample{H: h, WaterH: 0, Lush: clamp01((m-0.35)*2.5 + th.wood*0.15), Gold: th.gold, Kind: art.KGrass}
	switch {
	case h < 3.5+art.Noise(3, float64(wx)/9, float64(wy)/7)*2:
		s.Kind = art.KSand
	case h > 85:
		s.Kind = art.KRock
	case m > 0.56:
		s.Kind = art.KMeadow
	}
	return s, th
}

func (w *world) sample(wx, wy int) art.Sample { s, _ := w.at(wx, wy); return s }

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

// scatter is a pure function of world cells, so revisiting a place shows exactly the same plants and resting animals.
func (w *world) scatter(ox, oy, wd, ht int, frame int) []thing {
	var out []thing
	const cw, ch = 14, 12
	y0, y1 := int(float64(oy-20)/art.Squash)/ch-1, int(float64(oy+ht+120)/art.Squash)/ch
	for cy := y0; cy <= y1; cy++ {
		for cx := (ox-30)/cw - 1; cx <= (ox+wd+30)/cw; cx++ {
			h := art.Hash(seed+6, cx, cy)
			wx, wy := cx*cw+int(h%cw), cy*ch+int(h>>8%ch)
			s, th := w.at(wx, wy)
			r := art.Rand01(seed+5, cx, cy)
			g := art.FBM(seed+9, float64(wx)/260, float64(wy)/210, 3)
			f := art.FBM(seed+11, float64(wx)/120, float64(wy)/100, 2)
			grove := 0.73 - 0.13*th.wood
			leaves := art.Leaf
			if th.autumn+(art.Rand01(seed+12, cx, cy)-0.5)*0.6 > 0.5 {
				leaves = art.Autumn
			}
			var sp *art.Sprite
			flip, shadow := false, true
			water := s.WaterH > s.H
			switch {
			case water && s.WaterH-s.H < 2.5 && r < 0.12:
				sp, shadow = art.Reeds(h, 1), false
			case water && s.WaterH-s.H > 3 && r < 0.012:
				sp, shadow = art.LilyPad(h), false
			case water && s.WaterH-s.H > 5 && r < 0.016:
				sp, shadow, flip = art.Creature("duck", "idle"), false, h%2 == 0
			case water:
			case s.Kind == art.KSand:
				if r < 0.01 {
					sp = art.Boulder(h, 3, false)
				}
			case g > grove && r < 0.42:
				if s.H > 55 || h>>20%4 == 0 {
					sp = art.Conifer(h, false)
				} else {
					sp = art.Broadleaf(h, leaves)
				}
			case g > grove-0.05 && r < 0.1:
				sp = art.Bush(h, leaves)
			case r < 0.006:
				sp = art.Broadleaf(h, leaves) // lone tree in the open
			case f > 0.62 && r < 0.06+0.26*(1-th.gold):
				sp = art.Flowers(h)
			case r < 0.02:
				sp = art.Tuft(h, art.Grass, 1)
			case r < 0.024:
				sp = art.Boulder(h, 3+int(h>>30%4), h%2 == 0)
			case r < 0.0265 && th.wood > 0.4:
				sp, flip = art.Creature("deer", []string{"idle", "walkA"}[frame%2]), h%2 == 0
			case r < 0.029 && s.Kind == art.KMeadow:
				sp, flip = art.Creature("rabbit", []string{"idle", "hop"}[(frame+int(h%2))%2]), h%2 == 0
			case r < 0.0292 && th.wood > 0.25:
				sp, flip = art.Creature("fox", []string{"idle", "walkA"}[frame%2]), h%2 == 0
			}
			if sp != nil {
				out = append(out, w.place(sp, wx, wy, ox, oy, flip, shadow))
			}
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
					for i, v := range [3]float64{th.gold, th.wood, th.autumn} {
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
