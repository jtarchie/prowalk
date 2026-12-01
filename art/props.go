package art

import (
	"math"
	"math/rand/v2"
)

// Boulder posterises an ellipsoid's normals into facets so it reads chiselled, not blobby.
func Boulder(seed uint64, size int, mossy bool) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 4))
	w, h := size*2+4, size+size/2+4
	s := newSprite(w, h, w/2, h-2)
	rx, ry := float64(size)*(0.8+rng.Float64()*0.2), float64(size)*0.7
	cx, cy := float64(w)/2, float64(h)-2-ry
	var bump [10]float64
	for i := range bump {
		bump[i] = (rng.Float64() - 0.5) * 0.25
	}
	in := func(x, y int) bool {
		dx, dy := (float64(x)+0.5-cx)/rx, (float64(y)+0.5-cy)/ry
		if dy > 0.75 {
			return false // flat base sits on the ground
		}
		a := (math.Atan2(dy, dx)/(2*math.Pi) + 0.5) * 10
		return dx*dx+dy*dy <= math.Pow(1+bump[int(a)%10], 2)
	}
	for y := range h {
		for x := range w {
			if !in(x, y) {
				continue
			}
			nx, ny := (float64(x)+0.5-cx)/rx, (float64(y)+0.5-cy)/ry
			nz := math.Sqrt(math.Max(0, 1-nx*nx-ny*ny))
			a := math.Round(math.Atan2(ny, nx) / (math.Pi / 3)) // six facets
			fx, fy := math.Cos(a*math.Pi/3)*0.7, math.Sin(a*math.Pi/3)*0.7
			if nz > 0.75 {
				fx, fy = 0, -0.3 // flat lit crown
			}
			v := 0.5 - (fx*lx+fy*ly)*0.5 + (Rand01(seed, x/2, y)-0.5)*0.12
			c := Stone.Pick(v, x, y, 0.3)
			if mossy && ny < -0.35 && Noise(seed, float64(x)/3, float64(y)/2) > 0.45 {
				c = Grass.Pick(0.55+(-nx)*0.2, x, y, 0.5)
			}
			if !in(x, y+1) || !in(x+1, y) {
				c = Stone[1]
			}
			s.set(x, y, c)
		}
	}
	// one hairline crack
	x, y := int(cx)+rng.IntN(3)-1, int(cy-ry*0.5)
	for range size / 2 {
		if in(x, y) && in(x, y+1) {
			s.set(x, y, Stone[1])
		}
		y++
		x += rng.IntN(3) - 1
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = int(rx)+1, max(2, size/3), 2
	return s
}

// Flowers scatters 3–5 stemmed blooms of one species, as wildflowers grow in drifts.
func Flowers(seed uint64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 5))
	s := newSprite(16, 12, 8, 10)
	p := Petals[rng.IntN(len(Petals))]
	dark, light := hex(p[0]), hex(p[1])
	for range 3 + rng.IntN(3) {
		x, y := 2+rng.IntN(12), 5+rng.IntN(5)
		stem := 2 + rng.IntN(2)
		for i := 1; i <= stem; i++ {
			s.set(x, y-i+stem, Grass[2])
		}
		s.set(x+1, y+stem-1, Grass[3]) // leaf
		s.set(x, y-1, light)
		s.set(x-1, y, light)
		s.set(x+1, y, dark)
		s.set(x, y+1, dark)
		s.set(x, y, hex("f6d27a"))
	}
	return s
}

// Tuft is a clump of long grass blades that sway at the tip.
func Tuft(seed uint64, r Ramp, sway int) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 6))
	s := newSprite(14, 12, 7, 11)
	n := 7 + rng.IntN(4)
	for i := range n {
		bx := 2 + i*10/n + rng.IntN(2)
		hgt := 5 + rng.IntN(6) - abs(i-n/2)/2
		lean := float64(rng.IntN(3)-1)*0.25 + float64(sway)*0.3
		for j := range hgt {
			t := float64(j) / float64(hgt)
			x := bx + int(math.Round(lean*float64(j)*t*1.6))
			c := r.At(1 + int(t*6)) // dark root to sunlit tip so tufts stand off the lawn
			s.set(x, 11-j, c)
		}
	}
	return s
}

// Reeds are cattails for shallow water edges.
func Reeds(seed uint64, sway int) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 7))
	s := newSprite(12, 18, 6, 16)
	for i := range 3 + rng.IntN(2) {
		x := 2 + i*3 + rng.IntN(2)
		hgt := 9 + rng.IntN(6)
		for j := range hgt {
			dx := int(math.Round(float64(sway) * float64(j*j) / float64(hgt*hgt)))
			s.set(x+dx, 16-j, Grass.At(2+j*3/hgt))
			if j > hgt-5 && j < hgt-1 && i%2 == 0 {
				s.set(x+dx, 16-j, Bark.At(2+(j%2)))
				s.set(x+dx+1, 16-j, Bark[1])
			}
		}
	}
	for x := 1; x <= 10; x++ {
		s.set(x, 17, Water[5]) // waterline ripple
	}
	return s
}

// LilyPad floats flat on water with a notch and sometimes a bloom.
func LilyPad(seed uint64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 8))
	s := newSprite(10, 6, 5, 4)
	for y := range 6 {
		for x := range 10 {
			dx, dy := (float64(x)+0.5-5)/4.2, (float64(y)+0.5-3)/2.2
			if dx*dx+dy*dy > 1 || (dy < 0 && math.Abs(dx) < 0.15) {
				continue
			}
			c := Leaf.At(4)
			if dy > 0.4 || dx > 0.5 {
				c = Leaf[2]
			}
			s.set(x, y, c)
		}
	}
	if rng.IntN(2) == 0 {
		s.set(4, 1, hex("f4a2c4"))
		s.set(5, 1, hex("eeeef6"))
		s.set(4, 0, hex("eeeef6"))
		s.set(5, 2, hex("c25a8a"))
	}
	return s
}

// Mushrooms are a little red-capped cluster for forest floors.
func Mushrooms(seed uint64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 9))
	s := newSprite(12, 9, 6, 8)
	cap := ramp("5a1e2e", "a8343a", "d8584a", "f4e6d0")
	for range 2 + rng.IntN(2) {
		x, hgt := 2+rng.IntN(8), 2+rng.IntN(3)
		r := 1 + rng.IntN(2)
		for j := range hgt {
			s.set(x, 8-j, Sand[4])
		}
		top := 8 - hgt
		for dx := -r; dx <= r; dx++ {
			s.set(x+dx, top, cap[2])
			s.set(x+dx, top+1, cap[1])
		}
		s.set(x, top-1, cap[2])
		s.set(x-r, top, cap[3])
		s.set(x+r, top+1, cap[0])
	}
	return s
}

// Cactus is a ribbed column with 0–2 arms.
func Cactus(seed uint64) *Sprite {
	rng := rand.New(rand.NewPCG(seed, 10))
	s := newSprite(18, 28, 9, 26)
	cr := ramp("1c3330", "2a5242", "3f7550", "65985a", "a6c46e")
	col := func(x0, y0, y1, hw int) {
		for y := y0; y <= y1; y++ {
			for x := x0 - hw; x <= x0+hw; x++ {
				u := float64(x-x0) / float64(hw+1)
				c := cr.At(3 - int(math.Round((u+0.3)*2)))
				if (x-x0)%2 == 0 && u < 0.5 {
					c = cr.At(4) // rib highlight
				}
				if x == x0+hw || y == y0 {
					c = cr[0]
				}
				s.set(x, y, c)
			}
		}
	}
	hgt := 16 + rng.IntN(8)
	col(9, 26-hgt, 26, 2)
	for _, d := range []int{-1, 1} {
		if rng.IntN(3) == 0 {
			continue
		}
		ay := 26 - hgt/2 - rng.IntN(4)
		for x := 9 + d*3; x != 9+d*5; x += d {
			s.set(x, ay, cr[2])
			s.set(x, ay+1, cr[1])
		}
		col(9+d*5, ay-5-rng.IntN(3), ay+1, 1)
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 5, 2, 3
	return s
}

// Stump shows its growth rings on the lit top face.
func Stump(seed uint64) *Sprite {
	s := newSprite(16, 12, 8, 10)
	for y := 3; y <= 10; y++ {
		for x := 3; x <= 12; x++ {
			u := float64(x-3) / 9
			c := Bark.Pick(0.8-u*0.7, x, y, 0.5)
			if x == 12 {
				c = Bark[0]
			}
			s.set(x, y, c)
		}
	}
	s.set(2, 10, Bark[2])
	s.set(13, 10, Bark[1])
	for y := 1; y <= 4; y++ {
		for x := 3; x <= 12; x++ {
			dx, dy := (float64(x)+0.5-8)/5, (float64(y)+0.5-3)/2
			d := math.Hypot(dx, dy)
			if d > 1 {
				continue
			}
			c := Sand[3]
			if int(d*4)%2 == 1 {
				c = Sand[2]
			}
			if d > 0.85 {
				c = Bark[2]
			}
			s.set(x, y, c)
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 6, 2, 2
	return s
}

func abs(v int) int {
	if v < 0 {
		return -v
	}
	return v
}
