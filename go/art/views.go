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
	// shaking off water: fur flicks up along the back, first at one spot then the next, and the ears fly
	shake := func(ears, tufts string) []string {
		out := append([]string{}, side...)
		out[0], out[4] = ears, tufts
		return out
	}
	d["shakeA"] = shake("............E.EE......", "...TT.D.D.D..DDDCC....")
	d["shakeB"] = shake("..............EE.E....", "..TT...D.D.D.DDDCC....")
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
	flame(s, f, 0, 1)
	return s
}

var flames = [3][]string{
	{"...o...", "..oy...", "..yyo..", ".oyWyo.", ".oyWyo.", "..oyo.."},
	{"....o..", "...yo..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
	{".......", "..o.o..", "..oyy..", ".oyWyo.", ".oyWyo.", "..oyo.."},
}

// flame paints flame shape f with its top-left at (x0,y0).
func flame(s *Sprite, f, x0, y0 int) {
	col := map[byte]color.RGBA{'o': hex("dc6a3a"), 'y': hex("f6c86a"), 'W': hex("fff0b0")}
	for y, row := range flames[f%3] {
		for x := range len(row) {
			if c, ok := col[row[x]]; ok {
				s.set(x0+x, y0+y, c)
			}
		}
	}
}

// Campfire is a ring of stones round crossed logs; f (0..2) picks the flame, and f < 0 is cold ash.
func Campfire(f int) *Sprite {
	s := newSprite(13, 11, 6, 9)
	for x := 2; x <= 10; x++ { // two logs crossed
		s.set(x, 8-abs(x-6)/3, Bark[2])
		s.set(x, 7+abs(x-6)/3, Bark[1])
	}
	for i := range 8 { // the stone ring, squashed to lie on the ground
		a := float64(i) / 8 * 2 * math.Pi
		x, y := 6+int(5.5*math.Cos(a)), 8+int(2.2*math.Sin(a))
		s.set(x, y, Stone[3])
		s.set(x+1, y, Stone[1])
	}
	if f < 0 {
		s.set(6, 7, Stone[2])
		return s
	}
	flame(s, f, 3, 1)
	s.ShadowRX, s.ShadowRY, s.ShadowOX = 0, 0, 0
	return s
}
