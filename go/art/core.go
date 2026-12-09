// Package art draws every visual in code so the world needs no asset files.
package art

import (
	"image"
	"image/color"
	"math"
)

// Ramp is dark→light and hue-shifted so shading reads painterly, not just darker.
type Ramp []color.RGBA

func hex(s string) color.RGBA {
	var v uint32
	for _, c := range s {
		v <<= 4
		switch {
		case c >= '0' && c <= '9':
			v |= uint32(c - '0')
		case c >= 'a' && c <= 'f':
			v |= uint32(c-'a') + 10
		}
	}
	return color.RGBA{uint8(v >> 16), uint8(v >> 8), uint8(v), 255}
}

func ramp(hs ...string) Ramp {
	r := make(Ramp, len(hs))
	for i, h := range hs {
		r[i] = hex(h)
	}
	return r
}

// At returns the ramp colour for a (possibly out-of-range) index.
func (r Ramp) At(i int) color.RGBA {
	return r[max(0, min(len(r)-1, i))]
}

// Pick maps v in [0,1] onto the ramp with ordered dithering at (x,y).
func (r Ramp) Pick(v float64, x, y int, dither float64) color.RGBA {
	f := v*float64(len(r)-1) + (Bayer(x, y)-0.5)*dither
	return r.At(int(math.Floor(f + 0.5)))
}

var bayer4 = [16]float64{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}

// Bayer is a 4×4 ordered-dither threshold in [0,1).
func Bayer(x, y int) float64 { return (bayer4[(y&3)*4+(x&3)] + 0.5) / 16 }

func mix64(z uint64) uint64 {
	z += 0x9e3779b97f4a7c15
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9
	z = (z ^ (z >> 27)) * 0x94d049bb133111eb
	return z ^ (z >> 31)
}

// Hash is a stable hash of (seed, x, y); safe for negative coordinates.
func Hash(seed uint64, x, y int) uint64 {
	return mix64(seed ^ mix64(uint64(int64(x))^mix64(uint64(int64(y))+0x632be5ab)))
}

// Rand01 is Hash mapped to [0,1).
func Rand01(seed uint64, x, y int) float64 { return float64(Hash(seed, x, y)>>11) / (1 << 53) }

// Noise is smooth 2D value noise in [0,1].
func Noise(seed uint64, x, y float64) float64 {
	fx, fy := math.Floor(x), math.Floor(y)
	ix, iy := int(fx), int(fy)
	tx, ty := x-fx, y-fy
	tx = tx * tx * (3 - 2*tx)
	ty = ty * ty * (3 - 2*ty)
	a, b := Rand01(seed, ix, iy), Rand01(seed, ix+1, iy)
	c, d := Rand01(seed, ix, iy+1), Rand01(seed, ix+1, iy+1)
	return a + (b-a)*tx + (c-a)*ty + (a-b-c+d)*tx*ty
}

// FBM sums octaves of Noise, rotating each octave to hide lattice artefacts.
func FBM(seed uint64, x, y float64, oct int) float64 {
	sum, amp, norm := 0.0, 1.0, 0.0
	for i := range oct {
		sum += amp * Noise(seed+uint64(i)*7919, x, y)
		norm += amp
		amp *= 0.5
		x, y = (0.8*x-0.6*y)*2.01+17.3, (0.6*x+0.8*y)*2.01-9.1
	}
	return sum / norm
}

// Sprite anchors at its ground contact so placement ignores canvas padding.
type Sprite struct {
	Img      *image.RGBA
	AX, AY   int
	ShadowRX int
	ShadowRY int
	ShadowOX int
}

func newSprite(w, h, ax, ay int) *Sprite {
	return &Sprite{Img: image.NewRGBA(image.Rect(0, 0, w, h)), AX: ax, AY: ay}
}

func (s *Sprite) set(x, y int, c color.RGBA) {
	if image.Pt(x, y).In(s.Img.Rect) {
		s.Img.SetRGBA(x, y, c)
	}
}

func (s *Sprite) opaque(x, y int) bool {
	if !image.Pt(x, y).In(s.Img.Rect) {
		return false
	}
	return s.Img.RGBAAt(x, y).A != 0
}

// BlitAt draws a sprite standing on world row `row`, hidden where nearer ground covers it.
func BlitAt(dst *image.RGBA, d *Depth, s *Sprite, x, y, row int, flip bool) {
	blit(dst, d, s, x, y, row, flip)
}

// Blit draws src onto dst with its anchor at (x,y); transparent pixels skipped.
func Blit(dst *image.RGBA, s *Sprite, x, y int, flip bool) { blit(dst, nil, s, x, y, 0, flip) }

func blit(dst *image.RGBA, d *Depth, s *Sprite, x, y, row int, flip bool) {
	b := s.Img.Bounds()
	for sy := 0; sy < b.Dy(); sy++ {
		for sx := 0; sx < b.Dx(); sx++ {
			c := s.Img.RGBAAt(sx, sy)
			if c.A == 0 {
				continue
			}
			dx := sx - s.AX
			if flip {
				dx = s.AX - sx
			}
			p := image.Pt(x+dx, y+sy-s.AY)
			if p.In(dst.Rect) && d.visible(p.X, p.Y, row) {
				dst.SetRGBA(p.X, p.Y, c)
			}
		}
	}
}

// Shade tints an existing pixel toward a cool shadow colour.
func Shade(dst *image.RGBA, x, y int, k float64) {
	if !image.Pt(x, y).In(dst.Rect) {
		return
	}
	c := dst.RGBAAt(x, y)
	// cool, slightly violet shadow rather than plain darkening
	c.R = uint8(float64(c.R) * (1 - k*0.5))
	c.G = uint8(float64(c.G) * (1 - k*0.6))
	c.B = uint8(float64(c.B) * (1 - k*0.32))
	dst.SetRGBA(x, y, c)
}

// CastShadow darkens a dithered ellipse under a sprite anchored at (x,y).
func CastShadow(dst *image.RGBA, s *Sprite, x, y int) { castShadow(dst, nil, s, x, y, 0) }

// CastShadowAt only darkens ground near the caster's own row, never a nearer hill.
func CastShadowAt(dst *image.RGBA, d *Depth, s *Sprite, x, y, row int) {
	castShadow(dst, d, s, x, y, row)
}

func castShadow(dst *image.RGBA, d *Depth, s *Sprite, x, y, row int) {
	CastShadowRows(dst, d, s, x, y, row, dst.Rect.Min.Y, dst.Rect.Max.Y)
}

// CastShadowRows casts only into rows y0..y1, so bands of a frame can take their shadows on separate cores.
func CastShadowRows(dst *image.RGBA, d *Depth, s *Sprite, x, y, row, y0, y1 int) {
	if s.ShadowRX == 0 {
		return
	}
	cx, cy := x+s.ShadowOX, y
	rx, ry := float64(s.ShadowRX), float64(s.ShadowRY)
	for py := max(cy-s.ShadowRY, y0); py <= min(cy+s.ShadowRY, y1-1); py++ {
		for px := cx - s.ShadowRX; px <= cx+s.ShadowRX; px++ {
			dx, dy := float64(px-cx)/rx, float64(py-cy)/ry
			r2 := dx*dx + dy*dy
			if r2 > 1 {
				continue
			}
			// solid core, dithered rim
			if r2 > 0.65 && Bayer(px, py) < (r2-0.65)/0.35 {
				continue
			}
			if d != nil && image.Pt(px, py).In(dst.Rect) && abs(int(d.Row[py*d.W+px])-row) > 16 {
				continue
			}
			Shade(dst, px, py, 0.42)
		}
	}
}

// Upscale returns img scaled by an integer factor with nearest-neighbour.
func Upscale(img *image.RGBA, k int) *image.RGBA {
	b := img.Bounds()
	out := image.NewRGBA(image.Rect(0, 0, b.Dx()*k, b.Dy()*k))
	for y := 0; y < out.Rect.Dy(); y++ {
		for x := 0; x < out.Rect.Dx(); x++ {
			out.SetRGBA(x, y, img.RGBAAt(b.Min.X+x/k, b.Min.Y+y/k))
		}
	}
	return out
}
