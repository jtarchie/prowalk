package game

import (
	"image"
	"image/color"
	"math"

	"prowalk/art"
	"prowalk/world"
)

var fallsCol = [3]color.RGBA{{0x92, 0xc0, 0xd0, 255}, {0xc2, 0xe0, 0xde, 255}, {0xf2, 0xf6, 0xea, 255}}

// drawFalls paints a waterfall down the face of its bank: sliding streaks, foam and rings at its foot, a drift of mist.
func (g *Game) drawFalls(img *image.RGBA, d *art.Depth, th world.Thing, ox, oy int) {
	W := img.Rect.Dx()
	fx, fy := float64(th.WX), float64(th.WY)
	sx := th.WX - ox
	bot := int(math.Floor(fy*art.Squash-g.World.Surface(fx, fy))) - oy
	top := bot
	for dd := 2.0; dd <= 30; dd++ {
		if y := int(math.Floor((fy-dd)*art.Squash-g.World.Surface(fx, fy-dd))) - oy; y < top {
			top = y
		}
	}
	frame := g.Tick / 4
	own := func(x, y int) bool { // only over the bank face and pool, never over nearer ground
		r := int(d.Row[y*W+x])
		return r >= th.WY-32 && r <= th.WY+3
	}
	const half = 6 // a fall wide enough to read as a fall, not a pale strip
	for x := sx - half; x <= sx+half; x++ {
		for y := top; y < bot; y++ {
			if !image.Pt(x, y).In(img.Rect) || !own(x, y) {
				continue
			}
			// streaks slide down two pixels a frame, offset per column, so the fall reads as moving water
			k := (y - top - frame*2 + (x*7)%5 + 6000) % 6
			c := fallsCol[1]
			switch {
			case k == 0 || y == top:
				c = fallsCol[2]
			case k > 3:
				c = fallsCol[0]
			}
			switch x {
			case sx - half, sx + half: // rounded edges, darker where the sheet thins
				c = lerpC(c, color.RGBA{0x48, 0x62, 0x8e, 255}, 0.45)
			case sx - half + 1, sx + half - 1:
				c = lerpC(c, color.RGBA{0x48, 0x62, 0x8e, 255}, 0.2)
			}
			img.SetRGBA(x, y, c)
		}
	}
	set := func(x, y int, c color.RGBA, k float64) {
		if image.Pt(x, y).In(img.Rect) && own(x, y) {
			img.SetRGBA(x, y, lerpC(img.RGBAAt(x, y), c, k))
		}
	}
	for i := range 40 {
		a := float64(i)/40*2*math.Pi + float64(frame)*0.05
		r := 7 + 1.5*math.Sin(float64(frame)*0.4+float64(i))
		set(sx+int(math.Cos(a)*r*1.3), bot+int(math.Sin(a)*r*0.5), fallsCol[2], 0.85)
	}
	for i := range 3 {
		rr := float64((frame+i*7)%21) + 8
		for a := 0.0; a < 2*math.Pi; a += 0.08 {
			set(sx+int(math.Cos(a)*rr*1.4), bot+2+int(math.Sin(a)*rr*0.45), fallsCol[1], 0.5*(1-rr/29))
		}
	}
	for y := bot - 14; y < bot+6; y++ {
		for x := sx - 16; x <= sx+16; x++ {
			if dd := math.Hypot(float64(x-sx)/16, float64(y-bot+4)/10); dd < 1 && art.Bayer(x, y+frame/3) < (1-dd)*0.5 {
				set(x, y, fallsCol[2], 0.45)
			}
		}
	}
}

// nearFalls finds the closest waterfall within earshot, for its sound.
func (g *Game) nearFalls() (dist, dx float64, ok bool) {
	p := &g.Player
	dist = 300
	cx, cy := floorDiv(int(p.X), world.LmW), floorDiv(int(p.Y), world.LmH)
	for y := cy - 1; y <= cy+1; y++ {
		for x := cx - 1; x <= cx+1; x++ {
			if l := g.World.Landmark(x, y); l.Kind == world.LFalls {
				if d := math.Hypot(l.FX-p.X, l.FY-p.Y); d < dist {
					dist, dx, ok = d, l.FX-p.X, true
				}
			}
		}
	}
	return
}
