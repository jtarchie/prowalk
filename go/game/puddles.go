package game

import (
	"image"
	"image/color"
	"math"

	"prowalk/art"
)

const (
	fillTicks = 60 * 60     // a minute of rain fills the puddles
	dryTicks  = 3 * 60 * 60 // and they dry over about three minutes after
)

// updateWet tracks how full the puddles are: they fill in rain (not snow) and dry slowly after.
func (g *Game) updateWet() {
	if rain := g.Sky.Now.Rain - g.snowing(); rain > 0.2 {
		g.wet = math.Min(1, g.wet+rain/fillTicks)
	} else {
		g.wet = math.Max(0, g.wet-1.0/dryTicks)
	}
	for i := 0; i < len(g.splashes); {
		if g.Tick-g.splashes[i].t > 24 {
			g.splashes = append(g.splashes[:i], g.splashes[i+1:]...)
			continue
		}
		i++
	}
}

type splash struct {
	x, y float64
	t    int
}

// inPuddle reports whether a point is in a puddle that currently holds water.
func (g *Game) inPuddle(x, y float64) bool {
	if g.wet < 0.15 {
		return false
	}
	for _, p := range g.World.Puddles(x-8, y-8, x+8, y+8) {
		if math.Hypot((x-p.X)/(p.RX*g.wet), (y-p.Y)/(p.RY*g.wet)) < 1 {
			return true
		}
	}
	return false
}

var (
	puddleSky  = color.RGBA{0xc8, 0xd4, 0xe2, 255}
	puddleDeep = color.RGBA{0x7a, 0x86, 0xa6, 255}
	puddleRim  = color.RGBA{0x4a, 0x34, 0x40, 255}
	ringCol    = color.RGBA{0xf4, 0xf6, 0xf8, 255}
)

// drawPuddles paints the visible puddles as little mirrors of the sky, shrinking as they dry, with drop rings while it rains.
func (g *Game) drawPuddles(img *image.RGBA, d *art.Depth, ox, oy int) {
	if g.wet < 0.1 {
		return
	}
	W, H := img.Rect.Dx(), img.Rect.Dy()
	x0, y0 := float64(ox-10), float64(oy)/art.Squash-80
	raining := g.Sky.Now.Rain-g.snowing() > 0.2
	blend := func(x, y int, c color.RGBA, k float64) {
		img.SetRGBA(x, y, lerpC(img.RGBAAt(x, y), c, k))
	}
	for pi, p := range g.World.Puddles(x0, y0, x0+float64(W)+20, y0+float64(H)/art.Squash+200) {
		rx, ry := p.RX*g.wet, p.RY*g.wet
		cx := int(p.X) - ox
		cy := int(math.Floor(p.Y*art.Squash-g.World.Surface(p.X, p.Y))) - oy
		ix, iy := int(math.Ceil(rx))+1, int(math.Ceil(ry))+1
		for y := cy - iy; y <= cy+iy; y++ {
			for x := cx - ix; x <= cx+ix; x++ {
				if !image.Pt(x, y).In(img.Rect) || math.Abs(float64(d.Row[y*W+x])-p.Y) > 4 {
					continue
				}
				dd := math.Hypot(float64(x-cx)/rx, float64(y-cy)/ry)
				switch {
				case dd < 0.75:
					// brighter toward the near edge, as a reflection of the sky would be
					img.SetRGBA(x, y, lerpC(puddleDeep, puddleSky, 0.45+0.5*float64(y-cy+iy)/float64(2*iy+1)))
				case dd < 1:
					blend(x, y, puddleSky, 0.5)
				case dd < 1.3 && y >= cy:
					blend(x, y, puddleRim, 0.4)
				}
			}
		}
		if raining && rx > 2 {
			h := art.Hash(uint64(pi)+g.World.Seed, int(p.X), g.Tick/10)
			rcx := cx + int(h%uint64(2*rx-1)) - int(rx) + 1
			rcy := cy + int(h>>8%uint64(math.Max(1, 2*ry-1))) - int(ry) + 1
			g.ring(img, rcx, rcy, float64(g.Tick%10)/10*3+1, func(x, y int) bool {
				return math.Hypot(float64(x-cx)/rx, float64(y-cy)/ry) < 0.8
			})
		}
	}
	for _, s := range g.splashes {
		sx := int(s.x) - ox
		sy := int(math.Floor(s.y*art.Squash-g.World.Surface(s.x, s.y))) - oy
		g.ring(img, sx, sy, float64(g.Tick-s.t)/24*6+1, nil)
	}
}

// ring draws a fading ripple ellipse, optionally clipped.
func (g *Game) ring(img *image.RGBA, cx, cy int, r float64, keep func(x, y int) bool) {
	k := 0.75 * (1 - r/8)
	if k <= 0 {
		return
	}
	for a := 0.0; a < 2*math.Pi; a += 0.35 / r {
		x, y := cx+int(math.Round(math.Cos(a)*r)), cy+int(math.Round(math.Sin(a)*r*0.45))
		if image.Pt(x, y).In(img.Rect) && (keep == nil || keep(x, y)) {
			img.SetRGBA(x, y, lerpC(img.RGBAAt(x, y), ringCol, k))
		}
	}
}
