package game

import (
	"image"
	"math"
	"runtime"
	"sync"

	"prowalk/art"
)

// clouds sample their drifting field every 4 px and blend per pixel, so edges are soft at a coarse sample's cost.
func (g *Game) clouds(img *image.RGBA, d *art.Depth, ox int) {
	cover := g.Sky.Now.Cloud
	if cover < 0.05 {
		return
	}
	const blk = 8 // clouds are ~240 px across and interpolated between samples; 8 px looks the same as 4 at a quarter of the noise
	W, H := img.Rect.Dx(), img.Rect.Dy()
	gw, gh := W/blk+2, H/blk+2
	if cap(g.cloudField) < gw*gh {
		g.cloudField = make([]float64, gw*gh)
	}
	field := g.cloudField[:gw*gh] // reused: at 960x540 it is 265 KB a frame
	inRows(gh, func(gy0, gy1 int) {
		for gy := gy0; gy < gy1; gy++ {
			for gx := range gw {
				wy := float64(d.Row[min(gy*blk, H-1)*W+min(gx*blk, W-1)])
				field[gy*gw+gx] = art.FBM(g.World.Seed+40, (float64(gx*blk+ox)-g.Sky.WindX)/240, (wy-g.Sky.WindY)/180, 3)
			}
		}
	})
	th := 1 - cover*0.55
	inRows(H, func(y0, y1 int) {
		for y := y0; y < y1; y++ {
			gy, fy := y/blk, float64(y%blk)/blk
			for x := range W {
				gx, fx := x/blk, float64(x%blk)/blk
				i := gy*gw + gx
				top := field[i] + (field[i+1]-field[i])*fx
				bot := field[i+gw] + (field[i+gw+1]-field[i+gw])*fx
				n := top + (bot-top)*fy
				// dithered rim so cloud edges stay soft but on-grid
				if n < th-0.04 || (n < th+0.04 && art.Bayer(x, y) > (n-th+0.04)/0.08) {
					continue
				}
				art.Shade(img, x, y, 0.26)
			}
		}
	})
}

// inRows splits rows 0..n into bands and runs them at once; the rows must be independent. Several bands per core,
// because on chips with fast and slow cores a frame otherwise waits on the band that drew a slow one.
func inRows(n int, f func(y0, y1 int)) {
	bands := min(n, 4*runtime.NumCPU())
	var wg sync.WaitGroup
	for b := range bands {
		wg.Go(func() { f(b*n/bands, (b+1)*n/bands) })
	}
	wg.Wait()
}

// rain falls in screen space, slanted by the wind, with tiny splashes.
func (g *Game) rain(img *image.RGBA) {
	W, H := img.Rect.Dx(), img.Rect.Dy()
	n := int(g.Sky.Now.Rain * 1000 * float64(W*H) / (480 * 270))
	slant := math.Cos(g.Sky.WindDir) * g.Sky.Wind() * 0.8
	for i := range n {
		h := art.Hash(91, i, 0)
		fall := 5 + int(h>>40%3)
		y := (int(h>>8%uint64(H+40)) + g.Tick*fall) % (H + 40)
		x := int(h%uint64(W)) + int(float64(y)*slant)
		x = ((x % W) + W) % W
		land := int(h >> 20 % uint64(H))
		if y >= land && y < land+fall {
			addPx(img, x-1, land, 0.25)
			addPx(img, x+1, land, 0.25)
			continue
		}
		for j := range 6 {
			addPx(img, x+int(float64(j)*slant), y+j, 0.1+float64(j)*0.035)
		}
	}
}

func addPx(img *image.RGBA, x, y int, k float64) {
	if !image.Pt(x, y).In(img.Rect) {
		return
	}
	i := img.PixOffset(x, y)
	p := img.Pix
	p[i] = clampByte(float64(p[i]) + 190*k)
	p[i+1] = clampByte(float64(p[i+1]) + 205*k)
	p[i+2] = clampByte(float64(p[i+2]) + 225*k)
}

const lanternR = 80 // wide enough to light the path a few steps ahead

func clampByte(v float64) uint8 {
	if v <= 0 {
		return 0
	}
	if v >= 255 {
		return 255
	}
	return uint8(v)
}

// grade applies time of day, rain gloom, fog and the lights (the walker's lantern first) to the finished frame.
func (g *Game) grade(img *image.RGBA, lights []light) {
	r, gg, b, night := g.Sky.Light()
	rain, fog := g.Sky.Now.Rain-g.snowing()*0.6, g.Sky.Now.Fog // snow dims the day less than rain
	// night is already dark; stacking rain gloom and thick fog on it turns the land to mud, so both ease off as night falls
	rain *= 1 - 0.7*night
	fog *= 1 - 0.6*night
	dark := 1 - 0.32*rain - 0.08*g.Sky.Now.Cloud*(1-night)
	r, gg, b = r*dark, gg*dark, b*dark
	fr, fg, fb := 240*r, 236*gg, 226*b // warm white, brighter than any ground so fog reads as fog
	W, H := img.Rect.Dx(), img.Rect.Dy()
	if night < 0.05 && rain < 0.01 && fog < 0.01 && math.Abs(r-1) < 0.01 && math.Abs(gg-1) < 0.01 && math.Abs(b-1) < 0.01 {
		return // plain daylight: nothing to grade
	}
	p := img.Pix
	// rows are independent, so split them across cores
	bands := 4 * runtime.NumCPU() // rows are independent; several bands per core so fast cores take the slack of slow ones
	var wg sync.WaitGroup
	for band := range bands {
		wg.Go(func() {
			for y := band * H / bands; y < (band+1)*H/bands; y++ {
				var near []light // only lights that reach this row
				for _, l := range lights {
					if math.Abs(float64(y-l.y))*1.3 < l.r {
						near = append(near, l)
					}
				}
				g.gradeRow(p, y, W, H, near, lights[0].y, r, gg, b, night, rain, fog, fr, fg, fb)
			}
		})
	}
	wg.Wait()
}

func (g *Game) gradeRow(p []uint8, y, W, H int, lights []light, wy int, r, gg, b, night, rain, fog, fr, fg, fb float64) {
	{
		// fog depends only on the row: thicker up the screen from the walker
		fogK := math.Min(0.9, fog*(0.2+1.2*math.Max(0, math.Min(1, float64(wy-y)/(float64(H)*0.55)))))
		for x := range W {
			i := (y*W + x) * 4
			cr, cg, cb := float64(p[i]), float64(p[i+1]), float64(p[i+2])
			if gray := rain*0.35 + night*night*0.35; gray > 0.01 { // squared: dusk keeps its colour, full night drains it
				// rain and night both drain colour; at night that keeps water from glowing electric blue
				l := cr*0.3 + cg*0.59 + cb*0.11
				k := gray
				cr, cg, cb = cr+(l-cr)*k, cg+(l-cg)*k, cb+(l-cb)*k
			}
			lr, lg, lb := r, gg, b
			if night > 0.05 && len(lights) > 0 {
				k := 0.0
				for _, l := range lights {
					dx, dy := float64(x-l.x), float64(y-l.y)*1.3
					if d2 := dx*dx + dy*dy; d2 < l.r*l.r {
						k = math.Max(k, (1-math.Sqrt(d2)/l.r)*l.k)
					}
				}
				if k > 0 {
					// falloff in quantised bands so the glow stays pixel-crisp
					k = math.Floor(k*4+art.Bayer(x, y)*0.9) / 4 * night
					lr, lg, lb = lr+(1.05-lr)*k, lg+(0.82-lg)*k, lb+(0.56-lb)*k
				}
			}
			cr, cg, cb = cr*lr, cg*lg, cb*lb
			if fog > 0.01 {
				// fog thickens up the screen from the walker, so the near world stays clear and the far one fades;
				// by screen distance, not ground row, or a ridge's crest cut the fog off in a hard line
				k := fogK
				cr, cg, cb = cr+(fr-cr)*k, cg+(fg-cg)*k, cb+(fb-cb)*k
			}
			p[i], p[i+1], p[i+2] = clampByte(cr), clampByte(cg), clampByte(cb)
		}
	}
}

// fireflies are world-anchored per cell so they hover over real places, and glow additively after grading.
func (g *Game) fireflies(img *image.RGBA, ox, oy int) {
	_, _, _, night := g.Sky.Light()
	if night < 0.3 || g.Sky.Now.Rain > 0.3 || g.cold > 0.5 {
		return // no fireflies in the snow
	}
	const cell = 36
	t := float64(g.Tick) / 60
	px, py := int(g.Player.X), int(g.Player.Y)
	rx, ry := img.Rect.Dx()/2+20, int(float64(img.Rect.Dy())/art.Squash/2)+20
	for cy := floorDiv(py-ry, cell); cy <= floorDiv(py+ry, cell); cy++ {
		for cx := floorDiv(px-rx, cell); cx <= floorDiv(px+rx, cell); cx++ {
			h := art.Hash(g.World.Seed+93, cx, cy)
			if h%100 > uint64(night*30) {
				continue
			}
			wx := float64(cx*cell) + float64(h>>8%cell) + math.Sin(t*0.7+float64(h%97))*6
			wy := float64(cy*cell) + float64(h>>16%cell) + math.Cos(t*0.5+float64(h%89))*5
			if g.World.Depth(wx, wy) > 0 {
				continue
			}
			blink := math.Sin(t*1.3 + float64(h%61))
			if blink < -0.2 {
				continue
			}
			k := 0.6 + 0.4*blink
			x := int(wx) - ox
			y := int(math.Floor(wy*art.Squash-g.World.Surface(wx, wy)-8-math.Sin(t+float64(h%13))*3)) - oy
			glow(img, x, y, k)
		}
	}
}

func glow(img *image.RGBA, x, y int, k float64) {
	add := func(x, y int, a float64) {
		if !image.Pt(x, y).In(img.Rect) {
			return
		}
		i := img.PixOffset(x, y)
		p := img.Pix
		p[i] = clampByte(float64(p[i]) + 215*a)
		p[i+1] = clampByte(float64(p[i+1]) + 240*a)
		p[i+2] = clampByte(float64(p[i+2]) + 120*a)
	}
	add(x, y, k)
	for _, o := range [4][2]int{{1, 0}, {-1, 0}, {0, 1}, {0, -1}} {
		add(x+o[0], y+o[1], k*0.3)
	}
}
