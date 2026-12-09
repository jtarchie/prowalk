package art

import (
	"image"
	"image/color"
	"math"
)

type Mood int

const (
	Day Mood = iota
	Golden
	Night
	Rain
)

func clamp8(v float64) uint8 { return uint8(math.Max(0, math.Min(255, v))) }

// CloudShadows drifts big soft patches over the land; (ox,oy) keeps them pinned to the world.
func CloudShadows(img *image.RGBA, ox, oy int, t float64) {
	b := img.Rect
	for y := range b.Dy() {
		for x := range b.Dx() {
			n := FBM(41, (float64(x+ox)+t*6)/90, float64(y+oy)/60, 3)
			if n < 0.56 || (n < 0.6 && Bayer(x, y) < (0.6-n)/0.04) {
				continue
			}
			Shade(img, x, y, 0.32)
		}
	}
}

// Grade recolours the frame for the time of day; (lx,ly) is the walker's lantern.
func Grade(img *image.RGBA, m Mood, lx, ly int) {
	b := img.Rect
	for y := range b.Dy() {
		for x := range b.Dx() {
			c := img.RGBAAt(x, y)
			r, g, bl := float64(c.R), float64(c.G), float64(c.B)
			lum := (r*0.3 + g*0.59 + bl*0.11) / 255
			switch m {
			case Golden:
				// warm key light, violet-lifted shadows
				r, g, bl = r*1.2+12*(1-lum), g*0.94, bl*0.66+30*(1-lum)
			case Night:
				d := math.Hypot(float64(x-lx), float64(y-ly)*1.3)
				// lantern falloff quantised into bands so the glow stays pixel-crisp
				k := math.Max(0, 1-d/52)
				k = math.Floor(k*4+Bayer(x, y)*0.9) / 4
				nr, ng, nb := r*0.26+6, g*0.32+10, bl*0.55+26
				r = nr + (r*1.05-nr)*k
				g = ng + (g*0.86-ng)*k
				bl = nb + (bl*0.62-nb)*k
			case Rain:
				gray := lum * 255
				r, g, bl = (r*0.65+gray*0.35)*0.74, (g*0.65+gray*0.35)*0.78, (bl*0.65+gray*0.35)*0.9+8
			}
			img.SetRGBA(x, y, color.RGBA{clamp8(r), clamp8(g), clamp8(bl), 255})
		}
	}
}

func add(img *image.RGBA, x, y int, c color.RGBA, k float64) {
	if !image.Pt(x, y).In(img.Rect) {
		return
	}
	o := img.RGBAAt(x, y)
	img.SetRGBA(x, y, color.RGBA{clamp8(float64(o.R) + float64(c.R)*k), clamp8(float64(o.G) + float64(c.G)*k), clamp8(float64(o.B) + float64(c.B)*k), 255})
}

// Fireflies glow additively after grading so night never swallows them.
func Fireflies(img *image.RGBA, seed uint64, n int, t float64) {
	b := img.Rect
	glow := hex("d8f07a")
	for i := range n {
		x := int(Rand01(seed, i, 0)*float64(b.Dx()) + math.Sin(t+float64(i))*4)
		y := int(Rand01(seed, i, 1)*float64(b.Dy()) + math.Cos(t*0.7+float64(i))*3)
		if Rand01(seed, i, 2) < 0.3 {
			continue // blinked off
		}
		add(img, x, y, glow, 1)
		for _, o := range [4][2]int{{1, 0}, {-1, 0}, {0, 1}, {0, -1}} {
			add(img, x+o[0], y+o[1], glow, 0.35)
		}
	}
}

// RainStreaks slants with the wind; splashes land as tiny crowns.
func RainStreaks(img *image.RGBA, seed uint64, n int, wind float64) {
	b := img.Rect
	drop := hex("b8cce0")
	for i := range n {
		x := int(Rand01(seed, i, 0) * float64(b.Dx()))
		y := int(Rand01(seed, i, 1) * float64(b.Dy()))
		if i%4 == 0 {
			add(img, x-1, y, drop, 0.3)
			add(img, x+1, y, drop, 0.3)
			add(img, x, y-1, drop, 0.2)
			continue
		}
		for j := range 5 {
			add(img, x+int(float64(j)*wind), y+j, drop, 0.22+float64(j)*0.04)
		}
	}
}
