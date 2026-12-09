package game

import (
	"math"
	"math/rand/v2"

	"prowalk/world"
)

const (
	dogStay   = 15 * 60 * 60 // how long a dog walks with you before heading home
	dogBye    = 90           // ticks it stops, looks back and wags before it goes
	dogForget = 500          // farther than this from the walker and a homeward dog is simply home
	dogLost   = 480          // farther than this and the dog has lost you: it comes running in from out of sight
	dogBack   = 22.0         // how far back along the walker's trail the dog keeps
	dogOffscr = 400.0        // where a lost dog reappears: past the edge of even the wide view, inside dogLost
	swimIn    = 1.4          // deeper than this a dog starts to swim…
	swimOut   = 0.8          // …and shallower than this it stands again, so a ford's edge can't toggle it
	dogSwim   = 1.1          // top swimming speed: a little quicker than rowing, so it keeps up with the boat
	dogHold   = 12           // ticks a dog keeps a view before it may turn again
)

// Dog walks with the player for a while after being invited, then trots home to its landmark.
type Dog struct {
	home     world.Thing
	X, Y     float64
	tx, ty   float64
	t, wait  int
	homeward bool
	moving   bool
	sniffing bool
	Swimming bool
	shake    int // ticks left shaking off water
	swum     int // ticks since it started swimming
	dist     float64
	sector   int // 8-way view, as for the walker
	hold     int // ticks since the view last changed
	left     bool
	rng      *rand.Rand
	trail    [][2]float64 // the walker's footsteps, oldest first, about 2 px apart
	next     int          // the trail point the dog is heading for
	shore    *[2]float64  // where it waits ashore while the boat sits still
	bye      int          // ticks left of its goodbye
}

// dryNear is the dry spot nearest (x,y) within r, or (x,y) itself if there is none.
func (g *Game) dryNear(x, y, r float64) (float64, float64, bool) {
	if g.World.Depth(x, y) < 0 {
		return x, y, true
	}
	for rr := 4.0; rr <= r; rr += 4 {
		for a := 0.0; a < 2*math.Pi; a += 3 / rr {
			if px, py := x+math.Cos(a)*rr, y+math.Sin(a)*rr; g.World.Depth(px, py) < 0 {
				return px, py, true
			}
		}
	}
	return x, y, false
}

// homeDog is a dozing dog within reach of the walker, unless one is already with us.
func (g *Game) homeDog() (world.Thing, bool) {
	if g.dog != nil {
		return world.Thing{}, false
	}
	return g.nearest(28, func(t world.Thing) bool { return t.Kind == world.Dog })
}

func (g *Game) invite() bool {
	t, ok := g.homeDog()
	if !ok {
		return false
	}
	g.adopt(t)
	return true
}

func (g *Game) adopt(t world.Thing) {
	g.dog = &Dog{home: t, X: float64(t.WX), Y: float64(t.WY), tx: float64(t.WX), ty: float64(t.WY), wait: 40, sector: 2,
		rng: rand.New(rand.NewPCG(t.Var, uint64(g.Tick)))}
}

// follow aims at one path only (catch-up point or dogBack px back), so the target never jumps sideways.
func (d *Dog) follow(p *Player) (float64, float64) {
	back, i := 0.0, len(d.trail)-1
	px, py := p.X, p.Y
	for ; i >= 0; i-- {
		qx, qy := d.trail[i][0], d.trail[i][1]
		l := math.Hypot(px-qx, py-qy)
		if l > 0 && back+l >= dogBack {
			// slide along this step, so the target glides with the walker instead of hopping crumb to crumb
			k := (dogBack - back) / l
			px, py = px+(qx-px)*k, py+(qy-py)*k
			break
		}
		back += l
		px, py = qx, qy
	}
	if i < 0 {
		// trail too short to have a point that far back: heel behind the walker's real heading
		return p.X - p.HX*dogBack, p.Y - p.HY*dogBack
	}
	for d.next < i && math.Hypot(d.trail[d.next][0]-d.X, d.trail[d.next][1]-d.Y) < 5 {
		d.next++
	}
	if d.next < i {
		return d.trail[d.next][0], d.trail[d.next][1]
	}
	d.next = i
	return px, py
}

// lost puts the dog behind the walker, out of view, so it runs in rather than popping up beside you.
func (g *Game) lost(d *Dog) {
	p := &g.Player
	hx, hy := p.HX, p.HY
	if hx == 0 && hy == 0 {
		hx = p.Facing
	}
	d.X, d.Y = p.X-hx*dogOffscr, p.Y-hy*dogOffscr
	d.trail, d.next = d.trail[:0], 0
}

func (g *Game) updateDog() {
	d := g.dog
	if d == nil {
		// the idle walker befriends about half the dogs it passes
		if g.Wandering && g.Tick%30 == 0 && !g.Player.Rowing {
			if t, ok := g.nearest(60, func(t world.Thing) bool { return t.Kind == world.Dog }); ok && t.Var>>20%2 == 0 {
				g.adopt(t)
			}
		}
		return
	}
	p := &g.Player
	d.t++
	d.hold++
	if n := len(d.trail); p.Moving && (n == 0 || math.Hypot(p.X-d.trail[n-1][0], p.Y-d.trail[n-1][1]) >= 2) {
		d.trail = append(d.trail, [2]float64{p.X, p.Y})
	}
	if g.still > 30 {
		d.trail, d.next = d.trail[:0], 0 // a real stop: start a fresh trail when the walker sets off again
	}
	if d.next > 400 {
		d.trail, d.next = append(d.trail[:0], d.trail[d.next:]...), 0 // forget footsteps the dog has passed
	}
	toP := math.Hypot(p.X-d.X, p.Y-d.Y)
	if !d.homeward && d.t > dogStay && !p.Sitting && !p.Rowing {
		d.homeward, d.bye = true, dogBye
		g.say("the dog heads home")
	}
	if d.bye > 0 {
		d.bye--
		d.moving = false
		d.turn(p.X-d.X, p.Y-d.Y) // a last look back
		return
	}
	speed, following := 0.0, false
	d.sniffing = false
	switch {
	case d.homeward:
		if toP > dogForget {
			g.dog = nil // out of sight it is already home, curled up where it started
			return
		}
		d.tx, d.ty, speed = float64(d.home.WX), float64(d.home.WY), 1.0
		if math.Hypot(d.tx-d.X, d.ty-d.Y) < 2 {
			g.dog = nil
			return
		}
	case toP > dogLost:
		g.lost(d)
		return
	case p.Sitting:
		// lie down beside the walker, on whichever side is dry
		if d.t%30 == 0 {
			d.tx, d.ty, _ = g.dryNear(p.X-p.Facing*13, p.Y+3, 40)
		}
		speed = 0.8
	case p.Rowing && g.still > 180:
		// the boat has stopped out on the water: rather than tread water, paddle ashore and wait there
		if d.shore == nil {
			if x, y, ok := g.dryNear(d.X, d.Y, 240); ok {
				d.shore = &[2]float64{x, y}
			}
		}
		if d.shore != nil {
			d.tx, d.ty, speed = d.shore[0], d.shore[1], 0.8
		}
	case p.Moving || len(d.trail) > 0:
		d.shore = nil
		// follow the walker's own footsteps, so it goes the same way round water and up the same bank
		d.tx, d.ty = d.follow(p)
		following = p.Moving
		speed = math.Min(2.6, 0.3+math.Hypot(d.tx-d.X, d.ty-d.Y)*0.12)
		d.wait = 60
	case d.wait > 0:
		d.wait--
	default:
		// the walker has stopped: potter about nearby, nose down at each spot
		if math.Hypot(d.tx-d.X, d.ty-d.Y) < 2 {
			for range 4 { // sniff about on dry ground, not out in the shallows
				a := d.rng.Float64() * 2 * math.Pi
				d.tx, d.ty = p.X+math.Cos(a)*(14+d.rng.Float64()*20), p.Y+math.Sin(a)*(10+d.rng.Float64()*14)
				if g.World.Depth(d.tx, d.ty) < 0 {
					break
				}
			}
			d.wait = 90 + d.rng.IntN(180)
			d.sniffing = true
		}
		speed = 0.5
	}
	if d.wait > 0 && !p.Moving && !d.homeward && !p.Sitting && len(d.trail) == 0 {
		d.sniffing = toP > 20 // beside the walker it wags instead
	}
	if d.shake > 0 {
		d.shake--
		if toP < 60 {
			speed = 0 // stops to shake off, unless it would fall behind
		}
	}
	mx, my := d.tx-d.X, d.ty-d.Y
	ml := math.Hypot(mx, my)
	d.moving = following // trotting at heel even on a tick it has nothing to close, so the gait never stutters
	if speed == 0 || ml < 0.05 {
		if g.still > 30 && !d.homeward && toP > 4 {
			d.turn(p.X-d.X, p.Y-d.Y) // at rest it keeps an eye on you
		}
		return
	}
	if d.Swimming {
		speed = math.Min(speed, dogSwim)
	} else {
		here := g.World.Surface(d.X, d.Y)
		speed *= Pace((g.World.Surface(d.X+mx/ml*4, d.Y+my/ml*4) - here) / 4) // scrambles up banks, like the walker
	}
	v := math.Min(speed, ml)
	nx, ny := d.X+mx/ml*v, d.Y+my/ml*v
	switch dep := g.World.Depth(nx, ny); {
	case !d.Swimming && dep > swimIn:
		d.Swimming, d.swum = true, 0
	case d.Swimming && dep < swimOut:
		d.Swimming = false
		if d.swum > 60 {
			d.shake = 40 // only a real swim earns a shake
		}
	}
	d.swum++
	if !d.Swimming && math.Floor((d.dist+v)/5) != math.Floor(d.dist/5) {
		g.stamp(nx, ny+float64(int(d.dist/5)%2), 1) // paw prints, a little line beside your boots
	}
	d.dist += v
	d.X, d.Y, d.moving = nx, ny, true
	if ml > 1 {
		d.turn(mx, my) // a dog nudging the last pixel onto its spot keeps the way it faces
	}
}

// turn faces the dog along (x,y) with the walker's 8-way steadying, and holds each view a moment.
func (d *Dog) turn(x, y float64) {
	if d.hold < dogHold {
		return
	}
	s := Sector(x, y, d.sector)
	if s != d.sector {
		d.sector, d.hold = s, 0
	}
	switch sectorViews[s].side {
	case 1:
		d.left = false
	case -1:
		d.left = true
	}
}

// Frame picks the dog's sprite frame and whether it is mirrored to face left.
func (d *Dog) Frame(tick int, p *Player) (string, bool) {
	switch {
	case d.Swimming:
		return []string{"swim", "swimB"}[tick/10%2], d.left
	case d.bye > 0:
		return []string{"idle", "wag"}[tick/6%2], d.left
	case d.shake > 0:
		return []string{"shakeA", "shakeB"}[tick/3%2], d.left
	case d.moving:
		step := int(d.dist/5) % 4
		cycle := map[View][4]string{
			Front:     {"frontA", "front", "frontB", "front"},
			Back:      {"backA", "back", "backB", "back"},
			Side:      {"walkA", "idle", "walkB", "idle"},
			FrontSide: {"front3A", "front3", "front3B", "front3"},
			BackSide:  {"back3A", "back3", "back3B", "back3"},
		}[sectorViews[d.sector].v]
		return cycle[step], d.left
	case p.Sitting && !d.homeward:
		return "lie", d.left
	case d.sniffing:
		return "sniff", d.left
	case math.Hypot(p.X-d.X, p.Y-d.Y) < 30:
		return []string{"idle", "wag"}[tick/8%2], d.left
	}
	return "sit", d.left
}
