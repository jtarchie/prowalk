package main

import (
	"image"
	"log"
	"math"
	"path/filepath"
	"sort"

	"prowalk/art"
	wpkg "prowalk/world"
)

// Mockups for canvas board 12: lights, ladders, 8-way facing, the dog in water.

const vw, vh = 480, 270

// scene draws terrain, scatter, landmark things in view and extras, depth-sorted; it returns the depth for overlays.
func (w *world) scene(ox, oy int, t float64, frame int, extra []thing) (*image.RGBA, *art.Depth) {
	img := image.NewRGBA(image.Rect(0, 0, vw, vh))
	d := art.Terrain(img, w.sample, ox, oy, t, 130)
	things := w.scatter(ox, oy, vw, vh, frame/3)
	wy0, wy1 := float64(oy-40)/art.Squash, float64(oy+vh+130)/art.Squash
	for cy := int(math.Floor(wy0/wpkg.LmH)) - 1; cy <= int(wy1/wpkg.LmH)+1; cy++ {
		for cx := int(math.Floor(float64(ox)/wpkg.LmW)) - 1; cx <= (ox+vw)/wpkg.LmW+1; cx++ {
			for _, th := range w.Landmark(cx, cy).Things() {
				if th.Kind == wpkg.Waterfall {
					continue
				}
				fr := th.Frames()
				things = append(things, w.place(th.Sprite(fr[0]), th.WX, th.WY, ox, oy, th.Flip, th.Shadow))
			}
		}
	}
	things = append(things, extra...)
	sort.SliceStable(things, func(i, j int) bool { return things[i].row < things[j].row })
	for _, th := range things {
		if th.shadow {
			art.CastShadowAt(img, d, th.s, th.x, th.y, th.row)
		}
	}
	for _, th := range things {
		art.BlitAt(img, d, th.s, th.x, th.y, th.row, th.flip)
	}
	return img, d
}

// crop cuts a w×h window centred on (cx,cy), clamped to the frame.
func crop(img *image.RGBA, cx, cy, w, h int) *image.RGBA {
	x0 := min(max(0, cx-w/2), img.Rect.Dx()-w)
	y0 := min(max(0, cy-h/2), img.Rect.Dy()-h)
	out := image.NewRGBA(image.Rect(0, 0, w, h))
	for y := range h {
		copy(out.Pix[y*out.Stride:y*out.Stride+w*4], img.Pix[(y0+y)*img.Stride+x0*4:(y0+y)*img.Stride+(x0+w)*4])
	}
	return out
}

// treeNear reports a scattered tree within r world px, which would hide a mockup's subject.
func (w *world) treeNear(x, y, r float64) bool {
	for cy := int((y-r)/wpkg.CellH) - 1; cy <= int((y+r)/wpkg.CellH)+1; cy++ {
		for cx := int((x-r)/wpkg.CellW) - 1; cx <= int((x+r)/wpkg.CellW)+1; cx++ {
			t := w.Cell(cx, cy)
			if (t.Kind == wpkg.Broadleaf || t.Kind == wpkg.Conifer || t.Kind == wpkg.Maple) && math.Hypot(float64(t.WX)-x, float64(t.WY)-y) < r {
				return true
			}
		}
	}
	return false
}

func (w *world) screen(wx, wy float64, ox, oy int) (int, int) {
	s := w.sample(int(wx), int(wy))
	return int(wx) - ox, int(math.Floor(wy*art.Squash-math.Max(s.H, s.WaterH))) - oy
}

func next(dir string) {
	w := newWorld()
	sheet(dir)
	circle(dir)
	lights(dir, w)
	ladder(dir, w)
	swim(dir, w)
}

// walker8 maps a heading sector (0 = down-screen, then down-right, right… round to down-left) to a frame stem and mirror.
var walker8 = []struct {
	stem string
	flip bool
}{{"front", false}, {"front3", false}, {"side", false}, {"back3", false}, {"back", false}, {"back3", true}, {"side", true}, {"front3", true}}

var dog8 = []struct {
	stem string
	flip bool
}{{"front", false}, {"front3", false}, {"idle", false}, {"back3", false}, {"back", false}, {"back3", true}, {"idle", true}, {"front3", true}}

// sheet lays out today's four views beside the proposed eight, walker over dog.
func sheet(dir string) {
	img := image.NewRGBA(image.Rect(0, 0, 8*30+10, 3*34+6))
	art.Terrain(img, flat, 0, 0, 0, 0)
	for i, v := range walker8 {
		s := art.Creature("walker", v.stem)
		art.CastShadow(img, s, 15+i*30, 26)
		art.Blit(img, s, 15+i*30, 26, v.flip)
		walk := map[string]string{"front": "frontA", "front3": "front3A", "side": "walkA", "back3": "back3A", "back": "backA"}[v.stem]
		s = art.Creature("walker", walk)
		art.CastShadow(img, s, 15+i*30, 60)
		art.Blit(img, s, 15+i*30, 60, v.flip)
	}
	for i, v := range dog8 {
		s := art.Creature("dog", v.stem)
		art.CastShadow(img, s, 15+i*30, 96)
		art.Blit(img, s, 15+i*30, 96, v.flip)
	}
	save(dir, "eight.png", img, 4)
}

// sector picks one of 8 headings with hysteresis: it only changes once the heading is 10° past the boundary.
func sector(ux, uy float64, prev int) int {
	a := math.Atan2(ux, uy) // 0 = down-screen, π/2 = right, π = up
	if a < 0 {
		a += 2 * math.Pi
	}
	f := a / (math.Pi / 4)
	s := int(math.Round(f)) % 8
	if prev >= 0 && s != prev {
		diff := math.Abs(math.Remainder(f-float64(prev), 8))
		if diff < 0.5+10.0/45 {
			return prev
		}
	}
	return s
}

// circle walks the walker round a loop; the dog follows the walker's own trail a fixed distance back, turning with it.
func circle(dir string) {
	const n = 96
	var trail [][2]float64
	ws, ds := -1, -1
	var frames []*image.RGBA
	for i := range n + 40 {
		a := float64(i) / n * 2 * math.Pi
		px, py := 80+math.Cos(a)*48, 70+math.Sin(a)*36
		trail = append(trail, [2]float64{px, py})
		if i < 40 {
			continue
		}
		ux, uy := -math.Sin(a)*48, math.Cos(a)*36
		ws = sector(ux, uy, ws)
		// the dog: a point 26 px back along the trail, never a heel point beside the walker
		k, acc := len(trail)-1, 0.0
		for k > 0 && acc < 26 {
			acc += math.Hypot(trail[k][0]-trail[k-1][0], trail[k][1]-trail[k-1][1])
			k--
		}
		dx, dy := trail[k][0], trail[k][1]
		ds = sector(trail[k+1][0]-trail[max(0, k-1)][0], trail[k+1][1]-trail[max(0, k-1)][1], ds)
		img := image.NewRGBA(image.Rect(0, 0, 160, 120))
		art.Terrain(img, flat, 0, 0, 0, 0)
		step := (i / 3) % 4
		wv, dv := walker8[ws], dog8[ds]
		wf := map[string][4]string{"front": {"frontA", "front", "frontB", "front"}, "front3": {"front3A", "front3", "front3B", "front3"},
			"side": {"walkA", "side", "walkB", "side"}, "back3": {"back3A", "back3", "back3B", "back3"}, "back": {"backA", "back", "backB", "back"}}[wv.stem][step]
		df := map[string][4]string{"front": {"frontA", "front", "frontB", "front"}, "front3": {"front3A", "front3", "front3A", "front3"},
			"idle": {"walkA", "idle", "walkB", "idle"}, "back3": {"back3A", "back3", "back3A", "back3"}, "back": {"backA", "back", "backB", "back"}}[dv.stem][step]
		type d struct {
			s    *art.Sprite
			x, y int
			flip bool
		}
		list := []d{{art.Creature("walker", wf), int(px), int(py * 0.75 * 1.4), wv.flip}, {art.Creature("dog", df), int(dx), int(dy * 0.75 * 1.4), dv.flip}}
		sort.Slice(list, func(a, b int) bool { return list[a].y < list[b].y })
		for _, e := range list {
			art.CastShadow(img, e.s, e.x, e.y)
		}
		for _, e := range list {
			art.Blit(img, e.s, e.x, e.y, e.flip)
		}
		frames = append(frames, art.Upscale(img, 4))
	}
	writeGIF(filepath.Join(dir, "circle.gif"), frames, 5)
}

// findLandmark returns the first landmark of a kind spiralling out from the origin.
func findLandmark(w *world, k wpkg.LKind) wpkg.Landmark {
	for r := 0; r < 40; r++ {
		for cy := -r; cy <= r; cy++ {
			for cx := -r; cx <= r; cx++ {
				if max(abs(cx), abs(cy)) == r {
					if l := w.Landmark(cx, cy); l.Kind == k {
						return l
					}
				}
			}
		}
	}
	log.Fatal("no landmark")
	return wpkg.Landmark{}
}

func abs(v int) int { return int(math.Abs(float64(v))) }

// lights: a woodland shrine at night with two torches and a lantern post by its signpost; plus the same at dusk.
func lights(dir string, w *world) {
	l := findLandmark(w, wpkg.LShrine)
	log.Printf("shrine at %.0f,%.0f", l.X, l.Y)
	ox, oy := int(l.X)-vw/2, int(l.Y*art.Squash)-vh/2-10
	var frames []*image.RGBA
	for f := range 12 {
		extra := []thing{}
		var ls []art.Light
		for _, dx := range []float64{-13, 13} {
			extra = append(extra, w.place(art.Torch(f+int(dx)+30), int(l.X+dx), int(l.Y+5), ox, oy, false, false))
			sx, sy := w.screen(l.X+dx, l.Y+5, ox, oy)
			ls = append(ls, art.Light{X: sx, Y: sy - 18, R: 40 + 3*math.Sin(float64(f)*1.7+dx)})
		}
		extra = append(extra, w.place(art.LanternPost(true), int(l.X-34), int(l.Y+14), ox, oy, false, true))
		lx, ly := w.screen(l.X-34, l.Y+14, ox, oy)
		ls = append(ls, art.Light{X: lx + art.LanternGlow.X, Y: ly + art.LanternGlow.Y, R: 50})
		sx, sy := w.screen(l.X, l.Y, ox, oy)
		ls = append(ls, art.Light{X: sx, Y: sy - 12, R: 26}) // the shrine's own candle
		walker := w.place(art.Creature("walker", "back3"), int(l.X-30), int(l.Y+46), ox, oy, false, true)
		extra = append(extra, walker)
		ls = append(ls, art.Light{X: walker.x, Y: walker.y - 8, R: 52})
		img, _ := w.scene(ox, oy, float64(f)/12, 0, extra)
		if f == 0 {
			dusk := image.NewRGBA(img.Rect)
			copy(dusk.Pix, img.Pix)
			art.GradeLit(dusk, art.Golden, ls[:4])
			save(dir, "lights_dusk.png", crop(dusk, vw/2, vh/2+10, 320, 180), 4)
		}
		art.GradeLit(img, art.Night, ls)
		for _, li := range ls[:2] {
			art.Halo(img, li.X, li.Y+1)
		}
		art.Halo(img, ls[2].X, ls[2].Y)
		art.Fireflies(img, 9, 10, float64(f)/2)
		frames = append(frames, art.Upscale(crop(img, vw/2, vh/2+10, 320, 180), 3))
	}
	writeGIF(filepath.Join(dir, "lights_night.gif"), frames, 10)

	// a dock with a lantern at its end: night boats are easy to find
	for cy := -6; cy <= 6; cy++ {
		for cx := -6; cx <= 6; cx++ {
			dk, bt, ok := w.Dock(cx, cy)
			if !ok || w.treeNear(float64(bt.WX), float64(bt.WY), 70) {
				continue
			}
			ox, oy := dk.WX-vw/2, int(float64(dk.WY)*art.Squash)-vh/2
			px, py := float64(bt.WX), float64(bt.WY)
			end := [2]float64{(px + float64(dk.WX)) / 2, (py + float64(dk.WY)) / 2}
			extra := []thing{
				w.place(dk.Sprite(""), dk.WX, dk.WY, ox, oy, false, false),
				w.place(art.Rowboat(0), bt.WX, bt.WY, ox, oy, false, false),
				w.place(art.LanternPost(true), int(end[0]), int(end[1]), ox, oy, false, false),
			}
			img, _ := w.scene(ox, oy, 0.3, 0, extra)
			lx, ly := w.screen(end[0], end[1], ox, oy)
			lx, ly = lx+art.LanternGlow.X, ly+art.LanternGlow.Y
			art.GradeLit(img, art.Night, []art.Light{{X: lx, Y: ly, R: 56}})
			art.Halo(img, lx, ly)
			save(dir, "lights_dock.png", crop(img, lx, ly+10, 240, 135), 4)
			return
		}
	}
}

// ladder finds the tallest camera-facing bank near the origin and climbs it.
func ladder(dir string, w *world) {
	best, bx, by := 0.0, 0.0, 0.0
	for y := -3000.0; y < 3000; y += 8 {
		for x := -3000.0; x < 3000; x += 8 {
			lo, hi := w.World.Surface(x, y+14), w.World.Surface(x, y-14)
			if w.World.Depth(x, y+14) > -1 || w.World.Depth(x, y-14) > -1 || w.World.PathDist(x, y) > 40 || w.World.Depth(x, y+40) > -1 {
				continue
			}
			if rise := hi - lo; rise > best && rise < 40 && !w.treeNear(x, y, 36) {
				best, bx, by = rise, x, y
			}
		}
	}
	log.Printf("ladder bank at %.0f,%.0f rise %.1f", bx, by, best)
	ox, oy := int(bx)-vw/2, int(by*art.Squash)-vh/2
	foot, top := by+14, by-14
	fx, fy := w.screen(bx, foot, ox, oy)
	_, ty := w.screen(bx, top, ox, oy)
	h := fy - ty + 4
	ld := thing{s: art.Ladder(h), x: fx, y: fy, row: int(foot), shadow: true}
	var frames []*image.RGBA
	const n = 30
	for f := range n + 8 {
		k := math.Min(1, float64(f)/n)
		var wk thing
		switch {
		case f < 3:
			wk = w.place(art.Creature("walker", []string{"backA", "back", "backB"}[f]), int(bx), int(foot+6-float64(f)*2), ox, oy, false, true)
		case f <= n:
			wk = thing{s: art.Creature("walker", []string{"climb", "climbA"}[f/3%2]), x: fx, y: fy - int(k*float64(h-6)), row: int(foot) + 1}
		default:
			wk = w.place(art.Creature("walker", []string{"backA", "back", "backB", "back"}[f%4]), int(bx), int(top-float64(f-n)*2), ox, oy, false, true)
		}
		img, _ := w.scene(ox, oy, float64(f%24)/24, f, []thing{ld, wk})
		frames = append(frames, art.Upscale(crop(img, fx, fy-h/2, 200, 120), 4))
	}
	writeGIF(filepath.Join(dir, "ladder.gif"), frames, 9)
}

// swim rows a boat out from a dock with the dog paddling in its wake.
func swim(dir string, w *world) {
	for cy := -6; cy <= 6; cy++ {
		for cx := -6; cx <= 6; cx++ {
			dk, bt, ok := w.Dock(cx, cy)
			if !ok {
				continue
			}
			ux, uy := float64(bt.WX-dk.WX), float64(bt.WY-dk.WY)
			l := math.Hypot(ux, uy)
			ux, uy = ux/l, uy/l
			if math.Abs(uy) > 0.5 || w.treeNear(float64(bt.WX), float64(bt.WY), 70) {
				continue // a sideways row reads best
			}
			var frames []*image.RGBA
			for f := range 36 {
				bx, by := float64(bt.WX)+ux*float64(f)*1.6, float64(bt.WY)
				ox, oy := int(bx)-vw/2, int(by*art.Squash)-vh/2
				dx := bx - ux*24
				fl := ux < 0
				oar := []int{-1, 0, 1, 0}[f/2%4]
				boat := w.place(art.Rowboat(oar), int(bx), int(by), ox, oy, fl, false)
				rower := thing{s: art.Creature("walker", "sit"), x: boat.x, y: boat.y + 1, row: boat.row - 1, flip: fl}
				dog := w.place(art.Creature("dog", []string{"swim", "swimB"}[f/3%2]), int(dx), int(by)+2, ox, oy, fl, false)
				dog.y += 2
				extra := []thing{w.place(dk.Sprite(""), dk.WX, dk.WY, ox, oy, false, false), rower, boat, dog}
				img, _ := w.scene(ox, oy, float64(f)/36, 0, extra)
				// a V of wake behind the dog's head, spreading as it goes
				foam := art.Water[6]
				for i := 1; i <= 7; i++ {
					sx := dog.x + int(ux*8) - int(ux*float64(i*2))
					for _, s := range []int{-1, 1} {
						if (i+f/2)%3 != 0 {
							img.SetRGBA(sx, dog.y+s*(i/2)-1, foam)
						}
					}
				}
				frames = append(frames, art.Upscale(crop(img, vw/2-int(ux*12), vh/2, 200, 112), 4))
			}
			writeGIF(filepath.Join(dir, "swim.gif"), frames, 8)
			return
		}
	}
	log.Print("no sideways dock found")
}
