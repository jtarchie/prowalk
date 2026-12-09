package art

import (
	"image"
	"math"
	"math/rand/v2"
	"sort"
)

type clump struct {
	x, y, r float64
	edge    [12]float64
}

func (c *clump) radius(px, py float64) float64 {
	a := math.Atan2(py-c.y, px-c.x)/(2*math.Pi) + 0.5
	f := a * 12
	i := int(f) % 12
	t := f - math.Floor(f)
	return c.r * (1 + c.edge[i]*(1-t) + c.edge[(i+1)%12]*t)
}

// light direction: from upper-left, toward the viewer
var lx, ly, lz = -0.55, -0.65, 0.52

// paintClumps shades overlapping leaf clumps; later clumps sit on top and shade those beneath.
func paintClumps(s *Sprite, cl []clump, r Ramp, seed uint64, top, bottom float64) {
	w, h := s.Img.Rect.Dx(), s.Img.Rect.Dy()
	owner := make([]int, w*h)
	for i := range owner {
		owner[i] = -1
	}
	for k := range cl {
		c := &cl[k]
		for y := int(c.y - c.r*1.4); y <= int(c.y+c.r*1.4); y++ {
			for x := int(c.x - c.r*1.4); x <= int(c.x+c.r*1.4); x++ {
				if x < 0 || y < 0 || x >= w || y >= h {
					continue
				}
				dx, dy := float64(x)+0.5-c.x, float64(y)+0.5-c.y
				if math.Hypot(dx, dy) <= c.radius(float64(x)+0.5, float64(y)+0.5) {
					owner[y*w+x] = k
				}
			}
		}
	}
	at := func(x, y int) int {
		if x < 0 || y < 0 || x >= w || y >= h {
			return -1
		}
		return owner[y*w+x]
	}
	for y := range h {
		for x := range w {
			k := at(x, y)
			if k < 0 {
				continue
			}
			c := &cl[k]
			nx, ny := (float64(x)+0.5-c.x)/c.r, (float64(y)+0.5-c.y)/c.r
			nz := math.Sqrt(math.Max(0, 1-nx*nx-ny*ny))
			l := -(nx*lx + ny*ly) + nz*lz
			v := 0.38 + l*0.42
			v -= (float64(y) - top) / (bottom - top) * 0.32 // canopy underside sits in its own shade
			// leaf grain: 2px clusters
			v += (Rand01(seed, x/2+y%2, y/2) - 0.5) * 0.22
			// a clump stacked above casts a gap shadow onto this one
			for d := 1; d <= 2; d++ {
				if o := at(x+d/2, y-d); o > k {
					v -= 0.34 / float64(d)
					break
				}
			}
			col := r.Pick(v, x, y, 0.9)
			// selective outline: darkest colour only on the shadowed silhouette
			if at(x, y+1) < 0 || at(x+1, y) < 0 {
				col = r[1]
			} else if at(x, y-1) < 0 && nx < 0.2 {
				col = r.At(len(r) - 2)
			}
			s.set(x, y, col)
		}
	}
	// sparse sun-catching leaves on each clump's lit shoulder
	rng := rand.New(rand.NewPCG(seed, 99))
	for k := range cl {
		c := &cl[k]
		for range int(c.r) / 2 {
			a := -2.3 + rng.Float64()*1.1
			d := c.r * (0.45 + rng.Float64()*0.4)
			x, y := int(c.x+math.Cos(a)*d), int(c.y+math.Sin(a)*d)
			if at(x, y) == k && at(x, y+1) >= 0 {
				s.set(x, y, r[len(r)-1])
			}
		}
	}
}

func trunkW(s *Sprite, cx, base, height int, k float64, rng *rand.Rand) {
	for y := base - height; y <= base; y++ {
		t := float64(base-y) / float64(height)
		hw := (2.6 - t*1.0) * k
		if base-y < 3 {
			hw += float64(3-(base-y)) * 0.9 // root flare
		}
		lean := int(math.Round(math.Sin(t*2.2) * 0.8))
		x0, x1 := cx-int(hw)+lean, cx+int(math.Ceil(hw))+lean
		for x := x0; x <= x1; x++ {
			u := float64(x-x0) / math.Max(1, float64(x1-x0))
			v := 0.85 - u*0.75
			if Rand01(7, x, y/3) < 0.18 {
				v -= 0.3 // bark furrows
			}
			c := Bark.Pick(v, x, y, 0.6)
			if x == x1 {
				c = Bark[0]
			}
			s.set(x, y, c)
		}
	}
	// two limbs reaching into the crown, visible through gaps
	for _, dir := range []float64{-1, 1} {
		x, y := float64(cx), float64(base-height+2)
		for i := 0; i < 7+rng.IntN(4); i++ {
			x += dir * 0.8
			y -= 1
			s.set(int(x), int(y), Bark[1])
			s.set(int(x)+1, int(y), Bark[2])
		}
	}
}

// Broadleaf grows a round deciduous tree whose crown is built from leaf clumps.
func Broadleaf(seed uint64, leaves Ramp) *Sprite { return broadleaf(seed, leaves, 1) }

// GiantTree is a landmark oak: same recipe at 1.7× so it reads as ancient rather than merely big.
func GiantTree(seed uint64, leaves Ramp) *Sprite { return broadleaf(seed, leaves, 1.7) }

func broadleaf(seed uint64, leaves Ramp, k float64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 1))
	w, h := int(64*k), int(72*k)
	s := newSprite(w, h, w/2, h-3)
	base := h - 3
	th := int(float64(12+rng.IntN(6)) * k)
	trunkW(s, w/2, base, th, k, rng)
	cx, cy := float64(w/2), float64(base-th)-12*k
	rx, ry := (18+rng.Float64()*5)*k, (13+rng.Float64()*3)*k
	var cl []clump
	n := int(float64(18+rng.IntN(6)) * k * k)
	for i := range n {
		a := rng.Float64() * 2 * math.Pi
		d := math.Sqrt(rng.Float64()) * 0.8
		if i < 3 {
			d = 0.15
		}
		c := clump{x: cx + math.Cos(a)*rx*d, y: cy + math.Sin(a)*ry*d, r: (5 + rng.Float64()*3) * (1 + (k-1)*0.5)}
		for j := range c.edge {
			c.edge[j] = (rng.Float64() - 0.5) * 0.3
		}
		cl = append(cl, c)
	}
	// lower clumps draw first so the sunlit top of the crown sits in front
	sort.Slice(cl, func(i, j int) bool { return cl[i].y > cl[j].y })
	paintClumps(s, cl, leaves, seed, cy-ry-8, cy+ry+8)
	s.ShadowRX, s.ShadowRY, s.ShadowOX = int(rx)+1, int(5*k), int(5*k)
	return s
}

// Bush is a low cluster of 2–4 clumps.
func Bush(seed uint64, leaves Ramp) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 2))
	s := newSprite(24, 18, 12, 16)
	var cl []clump
	for range 2 + rng.IntN(3) {
		c := clump{x: 12 + (rng.Float64()-0.5)*9, y: 11 + (rng.Float64()-0.5)*3, r: 3.5 + rng.Float64()*2}
		for j := range c.edge {
			c.edge[j] = (rng.Float64() - 0.5) * 0.35
		}
		cl = append(cl, c)
	}
	sort.Slice(cl, func(i, j int) bool { return cl[i].y > cl[j].y })
	paintClumps(s, cl, leaves, seed, 4, 17)
	if rng.IntN(3) == 0 {
		for range 4 {
			x, y := 6+rng.IntN(12), 8+rng.IntN(6)
			if s.opaque(x, y) && s.opaque(x, y+1) {
				s.set(x, y, hex("d8485a")) // berries
			}
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 8, 3, 2
	return s
}

// Conifer stacks drooping tiers; each tier overlaps the one below and shades it.
func Conifer(seed uint64, snowy bool) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 3))
	s := newSprite(40, 72, 20, 69)
	height := 44 + rng.IntN(16)
	top := 69 - height
	for y := 69 - 6; y <= 69; y++ {
		for x := 19; x <= 21; x++ {
			s.set(x, y, Bark.At(3-(x-19)))
		}
	}
	tiers := 4 + rng.IntN(2)
	type tier struct {
		y0, y1 int
		hw     float64
	}
	var ts []tier
	for i := range tiers {
		f := float64(i+1) / float64(tiers)
		y1 := top + int(f*float64(height-7))
		y0 := y1 - int(9+f*7)
		if i == 0 {
			y0 = top
		}
		ts = append(ts, tier{y0, y1, 4 + f*13 + rng.Float64()*1.5})
	}
	// bottom tier first; upper tiers overlap it
	for i := len(ts) - 1; i >= 0; i-- {
		t := ts[i]
		for y := t.y0; y <= t.y1+2; y++ {
			p := float64(y-t.y0) / float64(t.y1-t.y0)
			hw := t.hw * math.Pow(math.Min(p, 1), 0.85)
			for x := 20 - int(hw) - 1; x <= 20+int(hw)+1; x++ {
				dx := float64(x) + 0.5 - 20
				// drooping, needle-ragged hem
				hem := float64(t.y1) + math.Abs(dx)/t.hw*2.5 + float64(Hash(seed, x, i)%3)
				if math.Abs(dx) > hw+Rand01(seed, x, y)*1.2 || float64(y) > hem {
					continue
				}
				u := dx / math.Max(hw, 1)
				v := 0.62 - u*0.38 - (p*p)*0.25 + (Rand01(seed+1, x/2, y)-0.5)*0.2
				if float64(y) > hem-1.5 {
					v -= 0.35 // underside of each tier
				}
				c := Pine.Pick(v, x, y, 0.8)
				if snowy && float64(y) > hem-4.5 && float64(y) < hem-1 && u < 0.5 && Rand01(seed+2, x, y) < 0.8 {
					c = Snow.Pick(0.7+(-u)*0.3, x, y, 0.6)
				}
				if math.Abs(dx) >= hw-0.5 && dx > 0 {
					c = Pine[1]
				}
				s.set(x, y, c)
			}
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 10, 4, 4
	return s
}

// SnowCap lays snow on every upward-facing edge of a sprite, a pixel or three deep, so any tree or stone can stand in a drift.
func SnowCap(s *Sprite) *Sprite {
	b := s.Img.Bounds()
	out := &Sprite{Img: image.NewRGBA(b), AX: s.AX, AY: s.AY, ShadowRX: s.ShadowRX, ShadowRY: s.ShadowRY, ShadowOX: s.ShadowOX}
	copy(out.Img.Pix, s.Img.Pix)
	for y := 0; y < b.Dy(); y++ {
		for x := 0; x < b.Dx(); x++ {
			if s.Img.RGBAAt(x, y).A == 0 {
				continue
			}
			for d := 1; d <= 3; d++ {
				if (y-d < 0 || s.Img.RGBAAt(x, y-d).A == 0) && (d == 1 || Bayer(x, y) > 0.4) {
					out.Img.SetRGBA(x, y, Snow.Pick(0.95-float64(d)*0.15, x, y, 0.08))
					break
				}
			}
		}
	}
	return out
}
