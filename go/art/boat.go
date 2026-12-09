package art

// DockLen is how far a dock reaches out from the shore, in world px.
const DockLen = 24

// Dock (dir 0..3 = E,S,W,N into the water) anchors at its largest world row so every plank stays in front of the water it covers.
func Dock(seed uint64, dir int) *Sprite {
	var s *Sprite
	if dir%2 == 0 {
		w := DockLen + 2
		ax := 0
		if dir == 2 {
			ax = w - 1
		}
		s = newSprite(w, 8, ax, 7)
		for x := range w {
			for y := 0; y <= 2; y++ {
				c := Bark.Pick(0.75-float64(y)*0.12, x, y, 0.2)
				if x%4 == 3 {
					c = Bark[2] // seams between planks
				}
				s.set(x, y, c)
			}
			s.set(x, 3, Bark[1])
		}
		for _, x := range []int{1, w / 2, w - 2} {
			for y := 4; y <= 7; y++ {
				s.set(x, y, Bark[1-min(1, y/7)])
			}
		}
	} else {
		h := DockLen*3/4 + 5
		s = newSprite(13, h, 6, h-1)
		for y := range h - 4 {
			for x := 1; x <= 11; x++ {
				c := Bark.Pick(0.8-float64(x-1)*0.035, x, y, 0.2)
				if y%3 == 2 {
					c = Bark[2]
				}
				if x == 11 {
					c = Bark[1]
				}
				s.set(x, y, c)
			}
		}
		for y := h - 4; y < h; y++ {
			s.set(1, y, Bark[1])
			s.set(11, y, Bark[0])
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 0, 0, 0
	return s
}

// Rowboat is a small wooden boat seen from the side and a little above; oar is -1, 0 or 1 for the stroke position.
func Rowboat(oar int) *Sprite {
	s := newSprite(20, 9, 10, 7)
	hull := []string{
		"....................",
		"....................",
		"..bbbbbbbbbbbbbbbb..",
		".biiiiiiiiiiiiiiiib.",
		"bBBBBBBBBBBBBBBBBBBB",
		".hhhhhhhhhhhhhhhhhh.",
		"..hhhhhhhhhhhhhhhh..",
		"....HHHHHHHHHHHH....",
		"....................",
	}
	for y, row := range hull {
		for x := range len(row) {
			switch row[x] {
			case 'b':
				s.set(x, y, Bark[2])
			case 'i':
				s.set(x, y, Bark[0])
			case 'B':
				s.set(x, y, Bark[4])
			case 'h':
				s.set(x, y, Bark.Pick(0.6-float64(y-5)*0.15, x, y, 0.2))
			case 'H':
				s.set(x, y, Bark[1])
			}
		}
	}
	if oar != 0 {
		// the near oar sweeps from the oarlock down to a blade in the water, ahead or behind
		bx := 10 + oar*6
		for i := 0; i <= 4; i++ {
			s.set(10+(bx-10)*i/4, 4+i, Bark[1])
		}
		s.set(bx, 8, Water[4])
		s.set(bx+1, 8, Water[4])
	}
	return s
}
