package game

import (
	"image"
	"image/color"
	"math"

	"prowalk/art"
)

const (
	maxPrints = 800
	printLife = 3 * 60 * 60 // a print fills back in over about three minutes
)

// footprint is a dent in the snow; prints live with the session, not the world, so going back later finds fresh snow.
type footprint struct {
	x, y float32
	t    int32
	w    uint8 // 2 for boots, 1 for paws
}

// stamp presses a print if the ground there is snow; the oldest prints drop off once the buffer is full or they have faded.
func (g *Game) stamp(x, y float64, w uint8) {
	if s, _ := g.World.AtF(x, y); s.Kind != art.KSnow {
		return
	}
	g.prunePrints(1)
	g.prints = append(g.prints, footprint{float32(x), float32(y), int32(g.Tick), w})
}

// prunePrints drops faded prints, and the oldest when room is needed.
func (g *Game) prunePrints(room int) {
	drop := 0
	for drop < len(g.prints) && (len(g.prints)-drop > maxPrints-room || g.Tick-int(g.prints[drop].t) > printLife) {
		drop++
	}
	g.prints = g.prints[drop:]
}

// walkerPrints stamps a boot each time a foot lands, alternating sides of the line of travel.
func (g *Game) walkerPrints(before float64) {
	p := &g.Player
	if !p.Moving || math.Floor(p.dist/9) == math.Floor(before/9) {
		return
	}
	side := float64(int(p.dist/9)%2*2 - 1)
	g.stamp(p.X-p.uy*side*2.5, p.Y+p.ux*side*2.5+1, 2) // wide enough apart to read as two tracks
}

var printShade = color.RGBA{0x7a, 0x6a, 0x8e, 255}

// drawPrints darkens each print toward the snow's shadow colour, weaker as it fills in; hidden behind nearer hills like any ground.
func (g *Game) drawPrints(img *image.RGBA, d *art.Depth, ox, oy int) {
	if len(g.prints) == 0 {
		return
	}
	W := img.Rect.Dx()
	life := printLife * (1 - 0.6*g.snowing())
	for _, pr := range g.prints {
		k := 1 - float64(g.Tick-int(pr.t))/life
		if k <= 0 {
			continue
		}
		x, y := float64(pr.x), float64(pr.y)
		sx := int(x) - ox
		sy := int(math.Floor(y*art.Squash-g.World.Surface(x, y))) - oy
		for i := range int(pr.w) {
			px := sx + i
			if !image.Pt(px, sy).In(img.Rect) || math.Abs(float64(d.Row[sy*W+px])-y) > 2 {
				continue
			}
			o := img.RGBAAt(px, sy)
			a := k * 0.5
			img.SetRGBA(px, sy, color.RGBA{lerp8(o.R, printShade.R, a), lerp8(o.G, printShade.G, a), lerp8(o.B, printShade.B, a), 255})
		}
	}
}

func lerp8(a, b uint8, k float64) uint8 { return uint8(float64(a) + (float64(b)-float64(a))*k) }

func lerpC(a, b color.RGBA, k float64) color.RGBA {
	return color.RGBA{lerp8(a.R, b.R, k), lerp8(a.G, b.G, k), lerp8(a.B, b.B, k), 255}
}

// snowing is how much of the current rain falls as snow: all of it inside a cold region.
func (g *Game) snowing() float64 {
	return g.Sky.Now.Rain * math.Min(1, g.cold*1.5)
}

// snowfall drifts soft flakes down the screen, a few near ones drawn larger.
func (g *Game) snowfall(img *image.RGBA, amount float64) {
	W, H := img.Rect.Dx(), img.Rect.Dy()
	n := int(amount * 700 * float64(W*H) / (480 * 270))
	t := float64(g.Tick)
	wind := math.Cos(g.Sky.WindDir) * g.Sky.Wind()
	flake := color.RGBA{0xfe, 0xf8, 0xf0, 255}
	for i := range n {
		h := art.Hash(78, i, 0)
		near := h>>50%5 == 0
		fall := 0.3 + float64(h>>20%100)/400
		if near {
			fall *= 1.8
		}
		y := int(math.Mod(float64(h>>8%uint64(H+20))+t*fall, float64(H+20))) - 10
		x := int(math.Mod(float64(h%uint64(W))+t*wind*fall+math.Sin(t*0.03+float64(h%31))*3+float64(W*8), float64(W)))
		for _, o := range [4][2]int{{0, 0}, {1, 0}, {0, 1}, {1, 1}} {
			if (o[0]|o[1]) != 0 && !near {
				break
			}
			if image.Pt(x+o[0], y+o[1]).In(img.Rect) {
				img.SetRGBA(x+o[0], y+o[1], flake)
			}
		}
	}
}
