package art

import (
	"image"
	"image/color"
	"math"
	"strings"
)

// Eight-way and climbing frames for the walker, eight-way and swimming frames for the dog, and the props that light the night.

func init() {
	w := creatures["walker"].frames
	front3 := []string{
		".....HHHH.....",
		"....HHHHHH....",
		"...HHHHHHHH...",
		"HHHHHHHHHHHHHH",
		".....KKKK.....",
		".....KeKe.....",
		".....KKKK.....",
		"....SSSSSS....",
		"...PCCCSSCC...",
		"..PPCCCCSCCC..",
		"..PPCCCCCCCC..",
		"..PPCCCCCCCK..",
		"...PCCCCCCC...",
		"....CCCCCC....",
		".....LL.LL....",
		".....LL.LL....",
		".....bb.bb....",
	}
	back3 := []string{
		".....HHHH.....",
		"....HHHHHH....",
		"...HHHHHHHH...",
		"HHHHHHHHHHHHHH",
		".....RRRK.....",
		".....RRRK.....",
		".....KKKK.....",
		"....SSSSSS....",
		"...PPPPPCCC...",
		"..PPPPPPCCCC..",
		"..PPPPPPCCCC..",
		"..PPPPPPCCCK..",
		"...PPPPCCCC...",
		"....CCCCCC....",
		".....LL.LL....",
		".....LL.LL....",
		".....bb.bb....",
	}
	climb := []string{
		".....HHHH.....",
		"....HHHHHH....",
		"...HHHHHHHH...",
		"HHHHHHHHHHHHHH",
		"..K..RRRR..K..",
		"..C..RRRR..C..",
		"..C..KKKK..C..",
		"..CCSSSSSSCC..",
		"...CPPPPPPC...",
		"....PPPPPP....",
		"....PPPPPP....",
		"....PPPPPP....",
		"....CPPPPC....",
		"....CCCCCC....",
		".....LL.LL....",
		".....LL.LL....",
		".....bb.bb....",
	}
	climbA := append([]string{}, climb...)
	climbA[4], climbA[5], climbA[6] = "..K..RRRR.....", "..C..RRRR.....", "..C..KKKK..K.."
	climbA = with(climbA, ".....LL.LL....", ".....bb.LL....", "........bb....")
	w["front3"], w["back3"], w["climb"], w["climbA"] = front3, back3, climb, climbA
	w["front3A"] = with(front3, "....LL..LL....", "....LL...LL...", "...bb....bb...")
	w["front3B"] = with(front3, "......LLL.....", "......LL......", "......bb......")
	w["back3A"] = with(back3, "....LL..LL....", "....LL...LL...", "...bb....bb...")
	w["back3B"] = with(back3, "......LLL.....", "......LL......", "......bb......")

	// walking toward or away from the camera: the body dips a pixel on each stride and the arms swing, or it slides
	bob := func(rows []string) []string {
		out := append([]string{strings.Repeat(".", len(rows[0]))}, rows[:14]...)
		return append(out, rows[15:]...)
	}
	swing := func(rows []string, a, b, c string) []string {
		out := append([]string{}, rows...)
		out[10], out[11], out[12] = a, b, c
		return out
	}
	w["frontA"] = bob(swing(w["frontA"], "..KCCCCCCCCC..", "..CCCCCCCCCC..", "...CCCCCCCCK.."))
	w["frontB"] = bob(swing(w["frontB"], "..CCCCCCCCCK..", "..CCCCCCCCCC..", "..KCCCCCCCC..."))
	w["backA"] = bob(swing(w["backA"], "..KCPPPPPPCC..", "..CCPPPPPPCC..", "...CCPPPPCCK.."))
	w["backB"] = bob(swing(w["backB"], "..CCPPPPPPCK..", "..CCPPPPPPCC..", "..KCCPPPPCC..."))

	d := creatures["dog"].frames
	// the side view, sized like the others (it was 22 px long and leggy, and read as a deer), on the shared 22-wide canvas
	side := []string{
		"..............EE......",
		".............EDDDD....",
		".............DDDeDD...",
		"....T........DDDDDDn..",
		"...TT........DDDCC....",
		"...T..DDDDDDDDDCC.....",
		"....DDDDDDDDDDDCC.....",
		"....DDDDDDDDDDDD......",
		".....DDDDDDDDDD.......",
		".....DD.DD..DD.DD.....",
		".....DD.DD..DD.DD.....",
		".....ss.ss..ss.ss.....",
	}
	d["idle"] = side
	d["walkA"] = with(side, "....DD..DD..DD..DD....", "...DD....DDDD....DD...", "...ss.....ssss....ss..")
	d["walkB"] = with(side, "......DDDD...DDDD.....", "......DD.DD..DD.DD....", "......ss.ss..ss.ss....")
	d["wag"] = append([]string{side[0], side[1], side[2], "..TT.........DDDDDDn..", "...TT........DDDCC....", "....T.DDDDDDDDDCC....."}, side[6:]...)
	d["sniff"] = []string{
		"......................",
		"......................",
		"......................",
		"....T.................",
		"...TT.................",
		"...T..DDDDDDDDDE......",
		"....DDDDDDDDDDDEDD....",
		"....DDDDDDDDDDDDDeD...",
		".....DDDDDDDDDDCDDDn..",
		".....DD.DD..DD.DD.....",
		".....DD.DD..DD.DD.....",
		".....ss.ss..ss.ss.....",
	}
	dogFront := []string{
		"....E....E....",
		"....EDDDDE....",
		"....DDDDDD....",
		"....DeDDeD....",
		"....DDCCDD....",
		".....CnnC.....",
		"....DDCCDD....",
		"...DDDCCDDD...",
		"...DDDDDDDD...",
		"...DDDDDDDD...",
		"....DD..DD....",
		"....DD..DD....",
		"....ss..ss....",
	}
	dogBack := []string{ // going away: head beyond the shoulders, tail up, broad haunches nearest the eye
		"....E....E....",
		"....EDDDDE....",
		".....DDDD.....",
		"....DDDDDD..T.",
		"...DDDDDDDD.T.",
		"...DDDDDDDDTT.",
		"..DDDDDDDDDD..",
		"..DDDDDDDDDD..",
		"..DDDDCCDDDD..",
		"...DD....DD...",
		"...DD....DD...",
		"...ss....ss...",
	}
	dogFront3 := []string{
		"...........E..E...",
		"..........EDDDDE..",
		"..........DDeDeD..",
		"..TT......DDDCCD..",
		"...T.....DDDCnC...",
		"....DDDDDDDDCC....",
		"...DDDDDDDDDCC....",
		"...DDDDDDDDDD.....",
		"....DDDDDDDDD.....",
		"....DD.DD..DD.DD..",
		"....DD.DD..DD.DD..",
		"....ss.ss..ss.ss..",
	}
	dogBack3 := []string{
		"............EE....",
		"...........EDDD...",
		"...........DDDD...",
		"..TT......DDDDD...",
		"...TT....DDDD.....",
		"....TDDDDDDDD.....",
		"...DDDDDDDDDD.....",
		"...DDDDDDDDD......",
		"...DDDDDDDD.......",
		"...DD.DD.DD.DD....",
		"...DD.DD.DD.DD....",
		"...ss.ss.ss.ss....",
	}
	d["front"], d["back"], d["front3"], d["back3"] = dogFront, dogBack, dogFront3, dogBack3
	d["frontA"] = with(dogFront, "....DD..DD....", "....ss..DD....", "........ss....")
	d["frontB"] = with(dogFront, "....DD..DD....", "....DD..ss....", "....ss........")
	d["backA"] = with(dogBack, "...DD....DD...", "...ss....DD...", ".........ss...")
	d["backB"] = with(dogBack, "...DD....DD...", "...DD....ss...", "...ss.........")
	d["front3A"] = with(dogFront3, "...DD..DD..DD..DD.", "...ss...DD.ss..DD.", "........ss.....ss.")
	d["back3A"] = with(dogBack3, "..DD..DD..DD..DD..", "..ss...DD.ss..DD..", ".......ss.....ss..")
	d["front3B"] = with(dogFront3, "....DD..DD..DD..DD", "....DD..ss..DD..ss", "....ss......ss....")
	d["back3B"] = with(dogBack3, "...DD..DD..DD..DD.", "...DD..ss..DD..ss.", "...ss......ss.....")
	// swimming: head and a line of back above the water, tail as a rudder
	d["swim"] = []string{
		"..............EE....",
		".............EDDDD..",
		".............DDDeDD.",
		"..TT.........DDDDDDn",
		"...TTDDDDDDDDDDDCC..",
	}
	d["swimB"] = []string{
		"..............EE....",
		".............EDDDD..",
		".............DDDeDD.",
		"...TT........DDDDDDn",
		"....TDDDDDDDDDDDCC..",
	}
}

// Ladder leans on a camera-facing bank: two rails and a rung every 4 px.
func Ladder(h int) *Sprite {
	s := newSprite(9, h, 4, h-1)
	for y := range h {
		s.set(1, y, Bark[3])
		s.set(2, y, Bark[1])
		s.set(6, y, Bark[3])
		s.set(7, y, Bark[1])
		if y%4 == 1 {
			for x := 3; x <= 5; x++ {
				s.set(x, y, Bark[4])
				s.set(x, y+1, Bark[1])
			}
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 4, 1, 1
	return s
}

// LanternPost is a crook-topped post with a hanging lantern; LanternGlow is where its light sits.
func LanternPost(lit bool) *Sprite {
	s := newSprite(11, 24, 3, 23)
	for y := 3; y < 24; y++ {
		s.set(2, y, Bark[3])
		s.set(3, y, Bark[1])
	}
	for x := 2; x <= 8; x++ {
		s.set(x, 2, Bark[3])
		s.set(x, 3, Bark[1])
	}
	s.set(8, 4, Bark[0])
	glass, core := Stone[2], Stone[3]
	if lit {
		glass, core = hex("f6c86a"), hex("fff0b0")
	}
	for y := 6; y <= 10; y++ {
		for x := 6; x <= 10; x++ {
			c := glass
			if x == 6 || x == 10 || y == 6 || y == 10 {
				c = Bark[0]
			}
			s.set(x, y, c)
		}
	}
	s.set(8, 5, Bark[0])
	s.set(8, 8, core)
	s.set(7, 8, core)
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 3, 1, 1
	return s
}

// LanternGlow is the lantern's offset from the post's anchor.
var LanternGlow = image.Pt(5, -15)

// Torch is a staff with a wrapped head; f (0..2) picks the flame shape, and f < 0 is unlit.
func Torch(f int) *Sprite {
	s := newSprite(7, 22, 3, 21)
	for y := 8; y < 22; y++ {
		s.set(3, y, Bark[2])
	}
	for y := 7; y <= 9; y++ {
		for x := 2; x <= 4; x++ {
			s.set(x, y, Bark[0])
		}
	}
	if f < 0 {
		return s
	}
	flames := [3][]string{
		{"...o...", "..oy...", "..yyo..", ".oyWyo.", ".oyWyo.", "..oyo.."},
		{"....o..", "...yo..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
		{".......", "..o.o..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
	}
	col := map[byte]color.RGBA{'o': hex("dc6a3a"), 'y': hex("f6c86a"), 'W': hex("fff0b0")}
	for y, row := range flames[f%3] {
		for x := range len(row) {
			if c, ok := col[row[x]]; ok {
				s.set(x, y+1, c)
			}
		}
	}
	return s
}

// Light is a warm point light in screen px; R is its reach.
type Light struct {
	X, Y int
	R    float64
}

// GradeLit is Grade with any number of lights; at night they pool like the walker's lantern, at dusk they only warm.
func GradeLit(img *image.RGBA, m Mood, lights []Light) {
	b := img.Rect
	for y := range b.Dy() {
		for x := range b.Dx() {
			k := 0.0
			for _, l := range lights {
				d := math.Hypot(float64(x-l.X), float64(y-l.Y)*1.3)
				k = math.Max(k, 1-d/l.R)
			}
			k = math.Floor(k*4+Bayer(x, y)*0.9) / 4
			c := img.RGBAAt(x, y)
			r, g, bl := float64(c.R), float64(c.G), float64(c.B)
			lum := (r*0.3 + g*0.59 + bl*0.11) / 255
			switch m {
			case Night:
				nr, ng, nb := r*0.26+6, g*0.32+10, bl*0.55+26
				r = nr + (r*1.05-nr)*k
				g = ng + (g*0.86-ng)*k
				bl = nb + (bl*0.62-nb)*k
			case Golden:
				r, g, bl = r*1.2+12*(1-lum), g*0.94, bl*0.66+30*(1-lum)
				r, g = r+18*k, g+8*k
			}
			img.SetRGBA(x, y, color.RGBA{clamp8(r), clamp8(g), clamp8(bl), 255})
		}
	}
}

// Halo adds a small additive glow round a flame so it reads after grading.
func Halo(img *image.RGBA, x, y int) {
	c := hex("f6c86a")
	for dy := -3; dy <= 3; dy++ {
		for dx := -3; dx <= 3; dx++ {
			d := math.Hypot(float64(dx), float64(dy))
			if d <= 3 && Bayer(x+dx, y+dy) < 1-d/3.4 {
				add(img, x+dx, y+dy, c, 0.25)
			}
		}
	}
}
