package game

import (
	"image"
	"math"

	"prowalk/art"
	"prowalk/world"
)

// light is a warm pool in screen px, graded like the walker's lantern; k scales its strength.
type light struct {
	x, y int
	r, k float64
	deco deco
}

// deco is what windows adds over the graded frame for a light.
type deco uint8

const (
	plain deco = iota
	flame
	window
)

const (
	torchR   = 40
	postR    = 50
	candleR  = 26
	windowR  = 22
	towerWin = 42 // a tower's lit window, px above its foot
)

// light swaps in a landmark's lit sprite and adds its pool; things that give no light pass through unchanged.
func (g *Game) light(th world.Thing, e drawable, ls *[]light) *art.Sprite {
	switch th.Kind {
	case world.Torch:
		ph := float64(th.Var % 97)
		*ls = append(*ls, light{e.x, e.y - 18, torchR + 3*math.Sin(float64(g.Tick)*0.21+ph), 1, flame})
		return g.sprites.get(th, string(rune('0'+(g.Tick/7+int(ph))%3)))
	case world.Campfire:
		ph := float64(th.Var % 89)
		*ls = append(*ls, light{e.x, e.y - 5, 54 + 4*math.Sin(float64(g.Tick)*0.17+ph), 1, flame})
		return g.sprites.get(th, string(rune('0'+(g.Tick/6+int(ph))%3)))
	case world.Lantern:
		*ls = append(*ls, light{e.x + art.LanternGlow.X, e.y + art.LanternGlow.Y, postR, 1, plain})
		return g.sprites.get(th, "lit")
	case world.Shrine:
		*ls = append(*ls, light{e.x, e.y - 12, candleR, 1, plain})
	case world.Tower:
		*ls = append(*ls, light{e.x - 3, e.y - towerWin, windowR, 0.8, window})
	}
	return e.s
}

// windows draws what the grade can't: a tower's lit window and a soft halo round each flame, added after the dark.
func (g *Game) windows(img *image.RGBA, ls []light) {
	for _, l := range ls {
		switch l.deco {
		case window:
			for y := l.y - 2; y <= l.y+1; y++ {
				for x := l.x; x <= l.x+1; x++ {
					warm(img, x, y, 1)
				}
			}
		case flame:
			for dy := -3; dy <= 3; dy++ {
				for dx := -3; dx <= 3; dx++ {
					if d := math.Hypot(float64(dx), float64(dy)); d <= 3 && art.Bayer(l.x+dx, l.y+dy) < 1-d/3.4 {
						warm(img, l.x+dx, l.y+dy, 0.25)
					}
				}
			}
		}
	}
}

func warm(img *image.RGBA, x, y int, k float64) {
	if !image.Pt(x, y).In(img.Rect) {
		return
	}
	i := img.PixOffset(x, y)
	p := img.Pix
	p[i] = clampByte(float64(p[i]) + 246*k)
	p[i+1] = clampByte(float64(p[i+1]) + 200*k)
	p[i+2] = clampByte(float64(p[i+2]) + 106*k)
}

// nearFire is how close the walker is to a shrine's torches or a stone circle's fire, for the crackle.
func (g *Game) nearFire() float64 {
	p := &g.Player
	best := 0.0
	cx, cy := floorDiv(int(p.X), world.LmW), floorDiv(int(p.Y), world.LmH)
	for y := cy - 1; y <= cy+1; y++ {
		for x := cx - 1; x <= cx+1; x++ {
			if l := g.World.Landmark(x, y); l.Kind == world.LShrine || l.Kind == world.LStones {
				best = math.Max(best, math.Pow(math.Max(0, 1-math.Hypot(l.X-p.X, l.Y-p.Y)/160), 2))
			}
		}
	}
	return best
}
