package art

import "sync"

// Creatures are hand-drawn region maps; each region is lit automatically along its own ramp from the shared sun.
type creature struct {
	ramps  map[byte]Ramp
	flat   map[byte]string // unshaded details: eyes, noses
	frames map[string][]string
	shadow int
}

func region(s []string, x, y int) byte {
	if y < 0 || y >= len(s) || x < 0 || x >= len(s[y]) {
		return '.'
	}
	return s[y][x]
}

func shadeRegions(rows []string, c creature) *Sprite {
	w := 0
	for _, r := range rows {
		w = max(w, len(r))
	}
	h := len(rows)
	s := newSprite(w, h, w/2, h-1)
	for y := range h {
		for x := range len(rows[y]) {
			k := rows[y][x]
			if hx, ok := c.flat[k]; ok {
				s.set(x, y, hex(hx))
				continue
			}
			r, ok := c.ramps[k]
			if !ok {
				continue
			}
			// light from the upper-left: lit where the region continues down-right, shaded where it ends there
			v := 0.55
			for d := 1; d <= 2; d++ {
				if region(rows, x-d, y-d) != k {
					v += 0.16 / float64(d)
				}
				if region(rows, x+d, y+d) != k {
					v -= 0.2 / float64(d)
				}
			}
			v -= float64(y) / float64(h) * 0.12
			col := r.Pick(v, x, y, 0.25)
			// soft outline: only where the silhouette meets empty space below or right
			if region(rows, x, y+1) == '.' || region(rows, x+1, y) == '.' {
				col = r[0]
			}
			s.set(x, y, col)
		}
	}
	s.ShadowRX, s.ShadowRY, s.ShadowOX = c.shadow, max(2, c.shadow/3), 1
	return s
}

func with(body []string, legs ...string) []string {
	out := append([]string{}, body[:len(body)-len(legs)]...)
	return append(out, legs...)
}

var fur = map[string]Ramp{
	"fox":    ramp("6a2e36", "a8483a", "d46e3c", "ee9a4e", "f8c27a"),
	"cream":  ramp("a08c8c", "d4c4b4", "f0e6d6", "fcf6ec"),
	"sock":   ramp("2e2232", "48343e", "64484a"),
	"deer":   ramp("5a3438", "8a5442", "b07a52", "cc9c68", "e4bc88"),
	"antler": ramp("7a6458", "b4a08a", "dccab0"),
	"rabbit": ramp("5c4a54", "8a7a78", "ae9e94", "ccbeb0", "e6dccc"),
	"pink":   ramp("a8687a", "d4949c", "f0bcbc"),
	"duckG":  ramp("1e4040", "2a6450", "3e8a5e", "6ab070"),
	"duckB":  ramp("5e4848", "8a6656", "ac8a6c"),
	"duckW":  ramp("7a7c8c", "a8acb4", "ccd0d0", "eceee8"),
	"bill":   ramp("a46a2a", "dca040", "f4cc6a"),
	"hat":    ramp("8a5e36", "c08e48", "e2b85e", "f6dc8e"),
	"skin":   ramp("b47a6a", "e0a488", "f4c8a8"),
	"cloak":  ramp("2e4650", "3e6a6c", "529088", "7cb4a0"),
	"scarf":  ramp("7a2e3a", "b4443e", "dc6a4e"),
	"pack":   ramp("5a3e3a", "84604a", "a88462"),
	"hair":   ramp("3e2a2a", "5e4036", "7e5a46"),
	"bird":   ramp("2e2a40", "4a4660", "6e6a84"),
	"breast": ramp("b86a4a", "e09868"),
	"dog":    ramp("5e3632", "8e5a3e", "ba8450", "daaa6c", "f0cc94"),
	"ear":    ramp("3e2a2e", "60402e", "805640"),
}

var foxBody = []string{
	"...................s....s.",
	"..................sFs..sFs",
	"..................sFFFFFFs",
	".................FFFFFFFFF",
	".................FFFeFFFFCC",
	"...TT...........FFFFFFCCCCn",
	"..TTTT..........FFFFFCCCC..",
	".TTTTTT..FFFFFFFFFFFCCCC...",
	".TTTTTTTFFFFFFFFFFFFCCC....",
	"CTTTTTFFFFFFFFFFFFFFCC.....",
	"CCTTTFFFFFFFFFFFFFFFC......",
	".CC..FFFFFFFFFFFFFFF.......",
	"......ss..ss...ss.ss.......",
	"......ss..ss...ss.ss.......",
	"......ss...ss..ss..ss......",
}

var dogBody = []string{
	"...............EE.....",
	"..............EDDDD...",
	"..............DDDeDD..",
	"..............DDDDDDn.",
	"..TT..........DDDCC...",
	".TT...........DDCC....",
	".T..DDDDDDDDDDDDCC....",
	"..DDDDDDDDDDDDDDC.....",
	"..DDDDDDDDDDDDDD......",
	"...DDDDDDDDDDDD.......",
	"...DD.DD....DD.DD.....",
	"...DD.DD....DD.DD.....",
	"...DD.DD....DD.DD.....",
	"...ss.ss....ss.ss.....",
}

var dogSniff = []string{
	"......................",
	"......................",
	"......................",
	"......................",
	"..TT..................",
	".TT...................",
	".T..DDDDDDDDDDDE......",
	"..DDDDDDDDDDDDDEDD....",
	"..DDDDDDDDDDDDDDDeD...",
	"...DDDDDDDDDDDDCDDDn..",
	"...DD.DD....DD.DD.....",
	"...DD.DD....DD.DD.....",
	"...DD.DD....DD.DD.....",
	"...ss.ss....ss.ss.....",
}

// dog frames share one 22-wide canvas so the anchor never jumps between poses.
var dogSit = []string{
	"......................",
	"............EE........",
	"...........EDDDD......",
	"..........DDDDeDD.....",
	"..........DDDDDDDn....",
	"..........DDDDCC......",
	".........DDDDDCC......",
	"........DDDDDDCC......",
	"..T....DDDDDDDCC......",
	"..TT...DDDDDDDCC......",
	"...TTDDDDDDDDD.CC.....",
	".....DDDDDDDDs.ss.....",
	".....ssss.....ss......",
}

var dogLie = []string{ // curled up asleep, nose on paws, tail wrapped round
	"......................",
	"......................",
	"........DDDDDDD.......",
	"......DDDDDDDDDDD.....",
	".....DDDDDDDDDDDDDEE..",
	"....DDDDDDDDDDDDDDEDD.",
	"...TDDDDDDDDDDDDDDDDDn",
	"...TTDDDDDDDDDDDDDCCs.",
	"....TTTTCCCCCCCCCCss..",
}

var deerBody = []string{
	"................A...A....",
	"................AA.AA....",
	".................AAA.....",
	"...............EDDDE.....",
	"................DDDD.....",
	"................DDeDD....",
	"................DDDDDCn..",
	"...............DDDDCC....",
	"...............DDDD......",
	"...DDDDDDDDDDDDDDDD......",
	"..WDDDDDDDDDDDDDDDD......",
	"..WDDDDDDDDDDDDDDD.......",
	"...DDDDDDDDDDDDDDD.......",
	"....DDCCCCCCCCDDD........",
	"....DD.DD....DD.DD.......",
	"....DD.DD....DD.DD.......",
	"....DD.DD....DD.DD.......",
	"....ss.ss....ss.ss.......",
}

var rabbitBody = []string{
	"..........RR.",
	".........RPR.",
	".........RPRR",
	".........RRPR",
	"........RRRRR",
	".......RRRRRRR",
	"..RRRRRRRRReRRn",
	".RRRRRRRRRRRRR.",
	"CRRRRRRRRRRRR..",
	"CRRRRRRRRRRR...",
	".RRRRRRRCCR....",
	"..RR.....RR....",
}

var duckBody = []string{
	".........GGG...",
	"........GGGGG..",
	"........GGeGGYY",
	"........GGGGG..",
	".........WWW...",
	"BB......BBBB...",
	"BBWWWWWWBBBBB..",
	".WWWWWWWWWWBB..",
	"..WWWWWWWWWW...",
}

var walkerSide = []string{
	".....HHHH.....",
	"....HHHHHH....",
	"...HHHHHHHH...",
	"HHHHHHHHHHHHHH",
	".....KKKK.....",
	".....KKKeK....",
	".....KKKK.....",
	"....SSSSSS....",
	"...PCCCCSS....",
	"..PPCCCCCC....",
	"..PPCCCCCCC...",
	"..PPCCCCCCC...",
	"...PCCCCCCK...",
	"....CCCCCC....",
	".....LL.LL....",
	".....LL.LL....",
	".....bb.bb....",
}

var walkerFront = []string{
	".....HHHH.....",
	"....HHHHHH....",
	"...HHHHHHHH...",
	"HHHHHHHHHHHHHH",
	".....KKKK.....",
	".....eKKe.....",
	".....KKKK.....",
	"....SSSSSS....",
	"...CCCSSCCC...",
	"..CCCCSCCCCC..",
	"..CCCCCCCCCC..",
	"..KCCCCCCCCK..",
	"...CCCCCCCC...",
	"....CCCCCC....",
	".....LL.LL....",
	".....LL.LL....",
	".....bb.bb....",
}

var walkerBack = []string{
	".....HHHH.....",
	"....HHHHHH....",
	"...HHHHHHHH...",
	"HHHHHHHHHHHHHH",
	".....RRRR.....",
	".....RRRR.....",
	".....KKKK.....",
	"....SSSSSS....",
	"...CPPPPPPC...",
	"..CCPPPPPPCC..",
	"..CCPPPPPPCC..",
	"..KCPPPPPPCK..",
	"...CCPPPPCC...",
	"....CCCCCC....",
	".....LL.LL....",
	".....LL.LL....",
	".....bb.bb....",
}

var creatures = map[string]creature{
	"fox": {
		ramps: map[byte]Ramp{'F': fur["fox"], 'T': fur["fox"], 'C': fur["cream"], 's': fur["sock"]},
		flat:  map[byte]string{'e': "2a1e26", 'n': "2a1e26"},
		frames: map[string][]string{
			"idle":  foxBody,
			"walkA": with(foxBody, ".....ss....ss..ss....ss....", ".....ss....ss..ss....ss....", "....ss.....ss.ss.....ss...."),
			"walkB": with(foxBody, ".......ss.ss.....ss.ss.....", ".......ss.ss.....ss.ss.....", ".......ss.ss.....ss.ss....."),
		},
		shadow: 11,
	},
	"deer": {
		ramps: map[byte]Ramp{'D': fur["deer"], 'A': fur["antler"], 'C': fur["cream"], 'W': fur["cream"], 'E': fur["deer"], 's': fur["sock"]},
		flat:  map[byte]string{'e': "2a1e26", 'n': "2a1e26"},
		frames: map[string][]string{
			"idle":  deerBody,
			"walkA": with(deerBody, "...DD...DD..DD...DD......", "..DD.....DD.DD....DD.....", "..ss......ss.ss.....ss..."),
			"walkB": with(deerBody, ".....DDDD......DDDD......", ".....DD.DD.....DD.DD.....", ".....ss.ss.....ss.ss....."),
		},
		shadow: 12,
	},
	"rabbit": {
		ramps: map[byte]Ramp{'R': fur["rabbit"], 'P': fur["pink"], 'C': fur["cream"]},
		flat:  map[byte]string{'e': "2a1e26", 'n': "c47a82"},
		frames: map[string][]string{
			"idle": rabbitBody,
			"hop":  append(with(rabbitBody, ".RR.......RR..."), "...............", "..............."),
		},
		shadow: 6,
	},
	"duck": {
		ramps:  map[byte]Ramp{'G': fur["duckG"], 'B': fur["duckB"], 'W': fur["duckW"], 'Y': fur["bill"]},
		flat:   map[byte]string{'e': "1a1a20"},
		frames: map[string][]string{"idle": duckBody},
	},
	"bird": {
		ramps: map[byte]Ramp{'B': fur["bird"], 'R': fur["breast"]},
		frames: map[string][]string{
			"up":   {"BB.......BB", ".BBB...BBB.", "...BBRBB...", "....BBB....", ".....B....."},
			"down": {"...........", "....BRB....", "..BBBBBBB..", ".BB.....BB.", "BB.......BB"},
		},
	},
	"dog": {
		ramps: map[byte]Ramp{'D': fur["dog"], 'T': fur["dog"], 'E': fur["ear"], 'C': fur["cream"], 's': fur["dog"]},
		flat:  map[byte]string{'e': "2a1e26", 'n': "2a1e26"},
		frames: map[string][]string{
			"idle":  dogBody,
			"wag":   append([]string{dogBody[0], dogBody[1], dogBody[2], "TT............DDDDDDn.", ".TT...........DDDCC...", "..TT..........DDCC....", "...TDDDDDDDDDDDDCC...."}, dogBody[7:]...),
			"walkA": with(dogBody, "...DD..DD...DD..DD....", "..DD....DD.DD....DD...", "..DD.....DDDD.....DD..", "..ss......ssss.....ss."),
			"walkB": with(dogBody, "....DDDD.....DDDD.....", "....DDDD.....DDDD.....", "....DD.DD....DD.DD....", "....ss.ss....ss.ss...."),
			"sniff": dogSniff,
			"sit":   dogSit,
			"lie":   dogLie,
		},
		shadow: 9,
	},
	"walker": {
		ramps: map[byte]Ramp{'H': fur["hat"], 'K': fur["skin"], 'S': fur["scarf"], 'C': fur["cloak"], 'P': fur["pack"], 'L': fur["sock"], 'b': fur["pack"], 'R': fur["hair"]},
		flat:  map[byte]string{'e': "3a2a30"},
		frames: map[string][]string{
			"front":  walkerFront,
			"frontA": with(walkerFront, ".....bb.LL....", "........bb...."),
			"frontB": with(walkerFront, ".....LL.bb....", ".....bb......."),
			"back":   walkerBack,
			"sit":    append(append([]string{}, walkerSide[:14]...), "....CLLLLL....", "....bb...bb..."),
			"backA":  with(walkerBack, ".....bb.LL....", "........bb...."),
			"backB":  with(walkerBack, ".....LL.bb....", ".....bb......."),
			"side":   walkerSide,
			"walkA":  with(walkerSide, "....LL...LL...", "...LL.....LL..", "...bb.....bb.."),
			"walkB":  with(walkerSide, "......LLL.....", "......LL......", "......bb......"),
		},
		shadow: 6,
	},
}

// Creature returns one frame of a named creature, facing right.
func Creature(name, frame string) *Sprite {
	k := name + "/" + frame
	if v, ok := creatureCache.Load(k); ok {
		return v.(*Sprite)
	}
	sp := creature1(name, frame)
	creatureCache.Store(k, sp)
	return sp
}

// creatureCache holds built frames; the walker's art was rebuilt every frame, and bakers ask for it from other goroutines.
var creatureCache sync.Map

func creature1(name, frame string) *Sprite {
	c := creatures[name]
	rows, ok := c.frames[frame]
	if !ok {
		for _, r := range c.frames {
			rows = r
			break
		}
	}
	return shadeRegions(rows, c)
}
