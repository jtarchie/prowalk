package game

import (
	"math"
	"math/rand/v2"

	"prowalk/world"
)

const (
	dogStay    = 4 * 60 * 60 // how long a dog walks with you before heading home
	dogForget  = 500         // farther than this from the walker and a homeward dog is simply home
	dogCatchUp = 280         // farther than this from the walker and a following dog finds its own way back to you
)

// Dog walks with the player for a while after being invited, then trots home to its landmark.
type Dog struct {
	home       world.Thing
	X, Y       float64
	tx, ty     float64
	t, wait    int
	stuck      int
	homeward   bool
	moving     bool
	sniffing   bool
	dist       float64
	FacingLeft bool
	rng        *rand.Rand
	crumbs     [][2]float64 // where the walker has been, for the dog to trace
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
	g.dog = &Dog{home: t, X: float64(t.WX), Y: float64(t.WY), tx: float64(t.WX), ty: float64(t.WY), wait: 40,
		rng: rand.New(rand.NewPCG(t.Var, uint64(g.Tick)))}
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
	if n := len(d.crumbs); p.Moving && (n == 0 || math.Hypot(p.X-d.crumbs[n-1][0], p.Y-d.crumbs[n-1][1]) > 8) {
		d.crumbs = append(d.crumbs, [2]float64{p.X, p.Y})
		if len(d.crumbs) > 60 {
			d.crumbs = d.crumbs[1:] // far behind: let it cut the corner
		}
	}
	if !p.Moving {
		d.crumbs = d.crumbs[:0]
	}
	toP := math.Hypot(p.X-d.X, p.Y-d.Y)
	if !d.homeward && d.t > dogStay && !p.Sitting {
		d.homeward = true
	}
	speed := 0.0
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
	case toP > dogCatchUp:
		// lost behind water or a hill: dogs find a way, so it reappears just behind the walker
		d.X, d.Y = p.X-p.Facing*24, p.Y+6
		d.tx, d.ty = d.X, d.Y
	case p.Sitting:
		d.tx, d.ty, speed = p.X-p.Facing*13, p.Y+3, 0.8
	case p.Moving:
		// follow the walker's own footsteps, so it goes the same way round water; faster the further it has fallen back
		d.tx, d.ty = p.X-p.Facing*20, p.Y+4
		for len(d.crumbs) > 0 && math.Hypot(d.crumbs[0][0]-d.X, d.crumbs[0][1]-d.Y) < 5 {
			d.crumbs = d.crumbs[1:]
		}
		if len(d.crumbs) > 2 {
			d.tx, d.ty = d.crumbs[0][0], d.crumbs[0][1]
		}
		speed = math.Min(2.4, 0.5+toP/30)
		d.wait = 60
	case d.wait > 0:
		d.wait--
	default:
		// the walker has stopped: potter about nearby, nose down at each spot
		if math.Hypot(d.tx-d.X, d.ty-d.Y) < 2 {
			a := d.rng.Float64() * 2 * math.Pi
			d.tx, d.ty = p.X+math.Cos(a)*(14+d.rng.Float64()*20), p.Y+math.Sin(a)*(10+d.rng.Float64()*14)
			d.wait = 90 + d.rng.IntN(180)
			d.sniffing = true
		}
		speed = 0.5
	}
	if d.wait > 0 && !p.Moving && !d.homeward && !p.Sitting {
		d.sniffing = toP > 20 // beside the walker it wags instead
	}
	mx, my := d.tx-d.X, d.ty-d.Y
	ml := math.Hypot(mx, my)
	d.moving = false
	if speed == 0 || ml < 1 {
		if math.Abs(p.X-d.X) > 2 && !d.homeward {
			d.FacingLeft = p.X < d.X // at rest it keeps an eye on you
		}
		return
	}
	v := math.Min(speed, ml)
	nx, ny := d.X+mx/ml*v, d.Y+my/ml*v
	switch {
	case g.World.Depth(nx, ny) < world.WadeDepth:
	case g.World.Depth(nx, d.Y) < world.WadeDepth:
		ny = d.Y
	case g.World.Depth(d.X, ny) < world.WadeDepth:
		nx = d.X
	default:
		// water in the way: after a couple of seconds a dog simply finds its own way round
		if d.stuck++; d.stuck > 120 {
			if d.homeward {
				g.dog = nil
				return
			}
			d.X, d.Y, d.stuck = p.X-p.Facing*20, p.Y+4, 0
		}
		return
	}
	d.stuck = 0
	if math.Floor((d.dist+v)/5) != math.Floor(d.dist/5) {
		g.stamp(nx, ny+float64(int(d.dist/5)%2), 1) // paw prints, a little line beside your boots
	}
	d.dist += v
	d.X, d.Y, d.moving = nx, ny, true
	if math.Abs(mx) > 0.3 {
		d.FacingLeft = mx < 0
	}
}

func (d *Dog) Frame(tick int, p *Player) string {
	switch {
	case d.moving:
		return []string{"walkA", "idle", "walkB", "idle"}[int(d.dist/5)%4]
	case p.Sitting && !d.homeward:
		return "lie"
	case d.sniffing:
		return "sniff"
	case math.Hypot(p.X-d.X, p.Y-d.Y) < 30:
		return []string{"idle", "wag"}[tick/8%2]
	}
	return "sit"
}
