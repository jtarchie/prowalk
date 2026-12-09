package art

import (
	"image/color"
	"math"
	"math/rand/v2"
)

// StandingStone is one tall weathered menhir; circles are built from several so each sorts in depth on its own.
func StandingStone(seed uint64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 20))
	w, h := 7+rng.IntN(3), 14+rng.IntN(7)
	s := newSprite(w+4, h+3, (w+4)/2, h+1)
	lean := (rng.Float64() - 0.5) * 0.25
	for y := range h + 1 {
		t := float64(y) / float64(h)
		hw := float64(w)/2*(0.75+0.25*t) - 0.5
		cx := float64(w+4)/2 + lean*float64(h-y)
		top := 2 + int(Rand01(seed, 0, 0)*2)
		for x := int(cx - hw); x <= int(cx+hw); x++ {
			if y < top && (x == int(cx-hw) || x == int(cx+hw)) {
				continue // rounded crown
			}
			u := (float64(x) - cx) / math.Max(hw, 1)
			v := 0.62 - u*0.32 - t*0.12 + (Rand01(seed+1, x/2, y/2)-0.5)*0.14
			if y < top+1 {
				v += 0.15
			}
			c := Stone.Pick(v, x, y, 0.3)
			if Noise(seed+2, float64(x)/2.5, float64(y)/3) > 0.66 && u < 0.3 {
				c = Grass.At(3 + int(Bayer(x, y)*1.8)) // lichen and moss on the shaded lee
			}
			if x == int(cx+hw) || y == h {
				c = Stone[1]
			}
			s.set(x, y, c)
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = w/2+2, 2, 3
	return s
}

// Tower is a ruined round watchtower with a crumbled top, a slit window and ivy.
func Tower(seed uint64) *Sprite {
	const w, h = 34, 66
	s := newSprite(w, h, w/2, h-2)
	cx, r := float64(w)/2, 12.5
	base := h - 3
	for x := int(cx - r); x <= int(cx+r); x++ {
		u := (float64(x) + 0.5 - cx) / r
		if math.Abs(u) > 1 {
			continue
		}
		top := 8 + int(Hash(seed, x/3, 0)%12) // broken parapet
		if x%5 == 0 {
			top += 2
		}
		curve := int(math.Round(math.Sqrt(1-u*u) * 3)) // the round base bulges toward the viewer
		for y := top; y <= base+curve; y++ {
			row := (y - top) / 4
			joint := (x+row*3)%7 == 0
			v := 0.54 - u*0.36 + (Rand01(seed+1, x/3, row)-0.5)*0.1
			if (y-top)%4 == 0 || joint {
				v -= 0.18 // mortar
			}
			if y < top+2 {
				v += 0.12
			}
			c := Stone.Pick(v, x, y, 0.25)
			if Noise(seed+3, float64(x)/4, float64(y)/5) > 0.62 && float64(y) > float64(base)*0.45 && u < 0.2 {
				c = Leaf.Pick(0.35+(-u)*0.3+Rand01(seed+4, x, y)*0.2, x, y, 0.4) // ivy
			}
			if math.Abs(u) > 0.96 && u > 0 {
				c = Stone[1]
			}
			s.set(x, y, c)
		}
	}
	for y := 26; y < 34; y++ { // slit window
		s.set(int(cx)-1, y, Stone[0])
		s.set(int(cx), y, Stone[0])
	}
	for y := base - 9; y <= base+2; y++ { // arched door
		for x := int(cx) - 3; x <= int(cx)+3; x++ {
			if y < base-6 && math.Abs(float64(x)+0.5-cx) > float64(y-(base-10)) {
				continue
			}
			s.set(x, y, Bark[0])
		}
	}
	rng := rand.New(rand.NewPCG(seed, 21))
	for range 7 { // rubble at the foot
		x, y := int(cx-r)+rng.IntN(int(2*r)+6)-3, base+1+rng.IntN(2)
		s.set(x, y, Stone[3])
		s.set(x+1, y, Stone[2])
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 16, 5, 6
	return s
}

// Bench is a plain wooden seat at a viewpoint.
func Bench(seed uint64) *Sprite {
	s := newSprite(20, 12, 10, 10)
	for x := 2; x <= 17; x++ {
		s.set(x, 1, Bark[3])
		s.set(x, 2, Bark[2])
		s.set(x, 5, Bark[4])
		s.set(x, 6, Bark[3])
		s.set(x, 7, Bark[1])
	}
	for _, x := range []int{3, 16} {
		for y := 3; y <= 10; y++ {
			if y == 3 || y == 4 {
				s.set(x, y, Bark[2])
				continue
			}
			if y > 7 {
				s.set(x, y, Bark[1])
			}
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 9, 2, 2
	return s
}

// Shrine is a mossy stone lantern; its little window glows warm.
func Shrine(seed uint64) *Sprite {
	s := newSprite(14, 22, 7, 20)
	box := func(x0, y0, x1, y1 int, v float64, mossy bool) {
		for y := y0; y <= y1; y++ {
			for x := x0; x <= x1; x++ {
				u := float64(x-x0) / float64(max(1, x1-x0))
				c := Stone.Pick(v-u*0.3, x, y, 0.3)
				if mossy && y == y0 && Hash(seed, x, y)%3 != 0 {
					c = Grass.At(4)
				}
				if x == x1 || y == y1 {
					c = Stone[1]
				}
				s.set(x, y, c)
			}
		}
	}
	box(3, 17, 10, 20, 0.6, false)
	box(5, 11, 8, 16, 0.65, false)
	box(2, 6, 11, 10, 0.7, false)
	box(1, 3, 12, 5, 0.8, true)
	box(5, 1, 8, 2, 0.75, true)
	for y := 7; y <= 9; y++ {
		for x := 5; x <= 8; x++ {
			s.set(x, y, hex("f6c86a"))
		}
	}
	s.set(6, 8, hex("fff0b0"))
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 6, 2, 2
	return s
}

// Signpost marks a fork: two weathered boards pointing different ways.
func Signpost(seed uint64) *Sprite {
	s := newSprite(16, 18, 8, 16)
	for y := 2; y <= 16; y++ {
		s.set(7, y, Bark[3])
		s.set(8, y, Bark[1])
	}
	for x := 2; x <= 12; x++ {
		s.set(x, 4, Bark[4])
		s.set(x, 5, Bark[2])
	}
	s.set(1, 5, Bark[2])
	for x := 4; x <= 14; x++ {
		s.set(x, 8, Bark[3])
		s.set(x, 9, Bark[1])
	}
	s.set(15, 8, Bark[2])
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 4, 1, 2
	return s
}

// Cairn is a small stack of stones marking where trails meet, so junctions are found without each being a destination.
func Cairn(seed uint64) *Sprite {
	s := newSprite(12, 14, 6, 13)
	y := 13
	for i, w := range []int{9, 7, 6, 4, 3} {
		h := 3 - i/3
		off := int(Hash(seed, i, 0)%3) - 1
		x0 := (12-w)/2 + off*min(1, i)
		for yy := y - h + 1; yy <= y; yy++ {
			for x := x0; x < x0+w; x++ {
				u := float64(x-x0) / float64(max(1, w-1))
				c := Stone.Pick(0.75-u*0.35-float64(yy-(y-h+1))*0.1, x, yy, 0.3)
				if yy == y || x == x0+w-1 {
					c = Stone[1]
				}
				s.set(x, yy, c)
			}
		}
		y -= h
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 5, 2, 1
	return s
}

// HollowLog is a fallen trunk: moss along its back, rings on the cut end, a dark hollow an animal might curl up in.
func HollowLog(seed uint64) *Sprite {
	w, h := 30+int(seed%3)*2, 13
	s := newSprite(w, h, w/2, h-1)
	for x := 2; x < w-6; x++ {
		for y := 2; y < h-1; y++ {
			v := 0.85 - float64(y-2)/float64(h-3)*0.75
			c := Bark.Pick(v, x, y, 0.3)
			if (x*5+y*3)%11 == 0 {
				c = Bark[1] // furrows in the bark
			}
			if y <= 4 && Noise(seed, float64(x)/4, float64(y)) > 0.45 {
				c = Grass.Pick(0.55+float64(4-y)*0.1, x, y, 0.3) // moss along the top
			}
			if y == h-2 {
				c = Bark[0]
			}
			s.set(x, y, c)
		}
	}
	cx, cy := w-7, h/2+1
	for y := 1; y < h; y++ {
		for x := w - 12; x < w; x++ {
			switch d := math.Hypot(float64(x-cx)/5.5, float64(y-cy)/5.5); {
			case d < 0.55:
				s.set(x, y, color.RGBA{0x2a, 0x1e, 0x2a, 255})
			case d < 0.8:
				s.set(x, y, Bark[1])
			case d < 1:
				s.set(x, y, Bark[4])
			}
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = w/2-2, 3, 2
	return s
}
