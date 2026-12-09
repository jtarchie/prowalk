package art

import (
	"image"
	"image/color"
	"math"
)

type Kind uint8

const (
	KGrass Kind = iota
	KMeadow
	KSand
	KWater
	KRock
	KSnow
	KIce // frozen pond: walkable, flat at the water line
)

// Sample is one world pixel: ground height, surface material, and water surface height (water if WaterH > H).
type Sample struct {
	H, WaterH float64
	Kind      Kind
	Lush      float64 // 0 dry … 1 lush, shifts grass along its ramp
	Gold      float64 // 0 green … 1 golden late-summer grass
	Snow      float64 // 0 bare … 1 deep snow
	Frost     float64 // 0 … 1 just below the snowline: grass silvers toward the snow
}

const Squash = 0.75 // world depth → screen rows (¾ view)

// Depth stores the world row that painted each pixel so sprites hide behind nearer hills.
type Depth struct {
	W   int
	Row []int32
}

func (d *Depth) visible(x, y, row int) bool {
	return d == nil || int(d.Row[y*d.W+x]) <= row
}

// Terrain draws a heightfield front-to-back per column with a y-buffer; t in [0,1) is the loop phase.
func Terrain(dst *image.RGBA, world func(wx, wy int) Sample, ox, oy int, t float64, maxH int) *Depth {
	w, h := dst.Rect.Dx(), dst.Rect.Dy()
	d := &Depth{W: w, Row: make([]int32, w*h)}
	nearRow := int(float64(oy+h+maxH)/Squash) + 2
	for sx := range w {
		wx := sx + ox
		top := h
		for wy := nearRow; top > 0; wy-- {
			base := float64(wy)*Squash - float64(oy)
			if base < 0 {
				break // every farther row projects above the frame
			}
			if base-float64(maxH) >= float64(top) {
				continue
			}
			s := world(wx, wy)
			y := int(math.Floor(base - math.Max(s.H, s.WaterH)))
			if y >= top {
				continue
			}
			var c color.RGBA
			if s.WaterH > s.H {
				c = WaterColor(s.WaterH-s.H, wx, wy, t)
			} else {
				c = LandColor(s, wx, wy, world(wx+2, wy).H-world(wx-2, wy).H, world(wx, wy+2).H-world(wx, wy-2).H)
			}
			span := top - y
			for py := max(y, 0); py < top && py < h; py++ {
				cc := c
				if s.WaterH <= s.H && span > 3 && py > y+1 {
					cc = BankColor(s.Kind, wx, py-y, span) // steep near-face: exposed earth
				}
				dst.SetRGBA(sx, py, cc)
				d.Row[py*w+sx] = int32(wy)
			}
			top = y
		}
	}
	return d
}

// BankColor shades the exposed earth of a steep face; f is the row within a face span rows tall.
func BankColor(k Kind, wx, f, span int) color.RGBA {
	r := Dirt
	switch k {
	case KRock:
		r = Stone
	case KSnow:
		r = Snow // drifted banks, not bare rock
	}
	if k == KSnow {
		return r.Pick(0.72-float64(f)/float64(span)*0.3, wx, f, 0.15) // drifts are smooth, no strata
	}
	// soft layered earth: wandering strata, no per-column hatching
	v := 0.62 - float64(f)/float64(span)*0.22 + (Noise(24, float64(wx)/6, float64(f)/2.5)-0.5)*0.16
	return r.Pick(v, wx, f, 0.4)
}

// LandColor shades ground; dx, dy are height differences across 4 px so the sun can light slopes.
func LandColor(s Sample, wx, wy int, dx, dy float64) color.RGBA {
	// slope light from the upper-left sun, banded so hills read as soft painted forms
	lit := math.Max(-0.26, math.Min(0.26, (dx*0.6+dy*0.3)*0.11))
	// band edges wander with low-frequency noise instead of a dither grid, so fields read painted
	wob := (Noise(27, float64(wx)/5, float64(wy)/4) - 0.5) * 0.06
	switch s.Kind {
	case KSand:
		v := 0.62 + lit*0.6 + wob
		if Rand01(13, wx, wy) < 0.04 {
			v -= 0.2
		}
		return Sand.Pick(v, wx, wy, 0)
	case KRock:
		return Stone.Pick(0.55+lit*0.7+(Noise(14, float64(wx)/6, float64(wy)/5)-0.5)*0.25, wx, wy, 0.4)
	case KSnow:
		// broad slope light plus slow drifts; plum in shade, cream where the sun lands
		return Snow.Pick(0.66+lit*1.6+(Noise(31, float64(wx)/7, float64(wy)/7)-0.5)*0.12, wx, wy, 0.18)
	case KIce:
		v := 0.6 + (Noise(32, float64(wx)/14, float64(wy)/3)-0.5)*0.3
		if Hash(33, floorDiv(wx, 9), wy)%41 == 0 {
			v += 0.25 // a pale crack line in the ice
		}
		return Ice.Pick(v, wx, wy, 0.1)
	}
	v := 0.38 + s.Lush*0.22 + lit + wob
	if s.Kind == KMeadow {
		v += 0.08
	}
	// sparse blade marks only: the hill bands carry the form
	h := Hash(21, floorDiv(wx, 6), floorDiv(wy, 5))
	if h%100 < 7 && posmod(wx, 6) == int(h>>8%6) {
		switch posmod(wy, 5) - int(h>>12%2) {
		case 0, 1:
			v += 0.13
		}
	}
	// themes meet in a ragged patchwork rather than a gradient, keeping every pixel on a ramp
	r := Grass
	if s.Gold+(Noise(29, float64(wx)/7, float64(wy)/5)-0.5)*0.7 > 0.5 {
		r = GoldGrass
	}
	c := r.Pick(v, wx, wy, 0)
	if s.Frost > 0 {
		// a smooth silvering plus rime in small clumps; per-pixel noise here read as speckle
		c = Frosted(c, 0.25*s.Frost)
		if Noise(71, float64(wx)/3, float64(wy)/2) < s.Frost*0.8 {
			c = Frosted(c, 0.25+0.35*s.Frost)
		}
	}
	return c
}

// FrostColor is the silver of rimed grass.
var FrostColor = color.RGBA{0xee, 0xea, 0xf2, 255}

// Frosted blends a colour toward frost by k.
func Frosted(c color.RGBA, k float64) color.RGBA {
	m := func(a, b uint8) uint8 { return uint8(float64(a) + (float64(b)-float64(a))*k) }
	return color.RGBA{m(c.R, FrostColor.R), m(c.G, FrostColor.G), m(c.B, FrostColor.B), 255}
}

// WaterColor animates a water pixel; t in [0,1) is the loop phase.
func WaterColor(depth float64, wx, wy int, t float64) color.RGBA {
	return WaterColorN(depth, wx, wy, t, WaterNoise(wx, wy))
}

// WaterNoise is the still ripple texture under the water; it never changes, so chunks bake it once.
func WaterNoise(wx, wy int) float64 { return Noise(28, float64(wx)/7, float64(wy)/4) }

// WaterColorN is WaterColor with the still texture n supplied.
func WaterColorN(depth float64, wx, wy int, t, n float64) color.RGBA {
	tau := 2 * math.Pi
	v := 0.42 - math.Min(depth, 14)*0.016
	if depth < 4 {
		v += 0.12
	}
	// slow swell: periodic in t so a GIF loop has no seam
	v += sinT(tau*t+float64(wx)*0.045+float64(wy)*0.09) * 0.04
	// glints: short dashes that travel exactly one pattern period per loop
	row := floorDiv(wy, 7)
	if posmod(wy, 7) == 0 && Hash(19, 0, row)%3 == 0 {
		per := 53
		off := int(t*float64(per)) + int(Hash(17, 0, row)%uint64(per))
		if posmod(wx+off, per) < 2+int(Hash(18, floorDiv(wx+off, per), row)%3) {
			v += 0.22
		}
	}
	// lapping foam line that breathes with the loop (only the shallowest water can reach it, so skip the sine elsewhere)
	if depth < 0.75 && depth < 0.45+0.3*sinT(tau*t+float64(wx)*0.21+float64(wy)*0.13) {
		return Water[len(Water)-1]
	}
	return Water.Pick(v+(n-0.5)*0.1, wx, wy, 0)
}

func floorDiv(a, b int) int {
	q := a / b
	if a%b != 0 && (a < 0) != (b < 0) {
		q--
	}
	return q
}

func posmod(a, b int) int { return ((a % b) + b) % b }

// PathColor shades a trail by theme: soil in meadows, pale gravel in golden country, a needle carpet in woods. edge is 0 at the centre, 1 at the rim.
func PathColor(gold, wood float64, wx, wy int, dx, dy, edge float64) color.RGBA {
	lit := math.Max(-0.2, math.Min(0.2, (dx*0.6+dy*0.3)*0.1))
	speck := Rand01(34, wx, wy)
	v := 0.6 + lit - edge*edge*0.18
	switch {
	case wood > 0.55:
		if speck < 0.12 {
			return Pine.Pick(v-0.1, wx, wy, 0)
		}
		return Bark.Pick(v, wx, wy, 0)
	case gold > 0.5:
		if speck < 0.1 {
			return Stone.Pick(v+0.1, wx, wy, 0)
		}
		return Sand.Pick(v+0.08, wx, wy, 0)
	}
	if speck < 0.06 {
		return Stone.Pick(v, wx, wy, 0)
	}
	return Dirt.Pick(v+0.08, wx, wy, 0)
}

// Darken tints a colour toward the shared plum shadow.
func Darken(c color.RGBA, k float64) color.RGBA {
	return color.RGBA{uint8(float64(c.R) * (1 - k*0.5)), uint8(float64(c.G) * (1 - k*0.6)), uint8(float64(c.B) * (1 - k*0.32)), 255}
}

// sinTable holds one period of sine; water calls it per pixel per frame, and its result is quantised to a ramp anyway.
var sinTable = func() (t [4096]float64) {
	for i := range t {
		t[i] = math.Sin(float64(i) / 4096 * 2 * math.Pi)
	}
	return
}()

// sinT is a table sine, accurate to ~0.002: plenty for colours picked from a 7-step ramp.
func sinT(a float64) float64 {
	i := int(a*(4096/(2*math.Pi))) & 4095 // two's complement wraps negatives into range
	return sinTable[i]
}
