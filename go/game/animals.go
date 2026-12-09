package game

import (
	"math"
	"math/rand/v2"

	"prowalk/art"
	"prowalk/world"
)

const (
	actorRadius = 420 // animals farther than this forget everything and reset to their home cell
	leash       = 150
)

// Actor is a scattered animal brought to life while the walker is near; its home keeps the world deterministic.
type Actor struct {
	T          world.Thing
	X, Y       float64
	vx, vy     float64
	tx, ty     float64
	wait       int
	moving     bool
	dist       float64
	FacingLeft bool
	rng        *rand.Rand
}

type species struct {
	shy, speed, stroll float64
	water              bool
	friendly           bool
}

var kinds = map[world.Kind]species{
	world.Deer:   {shy: 90, speed: 0.9, stroll: 0.3, friendly: true},
	world.Rabbit: {shy: 60, speed: 1.1, stroll: 0.35, friendly: true},
	world.Fox:    {shy: 80, speed: 1.0, stroll: 0.4},
	world.Duck:   {shy: 50, speed: 0.5, stroll: 0.15, water: true},
}

func isAnimal(k world.Kind) bool { _, ok := kinds[k]; return ok }

func newActor(t world.Thing) *Actor {
	return &Actor{T: t, X: float64(t.WX), Y: float64(t.WY), tx: float64(t.WX), ty: float64(t.WY), FacingLeft: t.Flip,
		rng: rand.New(rand.NewPCG(t.Var, 5)), wait: int(t.Var % 180)}
}

func (a *Actor) ok(w *world.World, x, y float64, sp species) bool {
	d := w.Depth(x, y)
	if sp.water {
		return d > 3
	}
	return d < 0.5
}

// still is how long the walker has been motionless; it softens shyness and lets friendly animals come closer.
func (a *Actor) Update(w *world.World, px, py float64, still int) {
	sp := kinds[a.T.Kind]
	calm := math.Max(0.3, 1-float64(still)/600)
	shy := sp.shy * calm
	dx, dy := a.X-px, a.Y-py
	d := math.Hypot(dx, dy)
	hx, hy := float64(a.T.WX), float64(a.T.WY)
	speed := sp.stroll
	switch {
	case d < shy && d > 0.1:
		a.tx, a.ty = a.X+dx/d*40, a.Y+dy/d*40
		speed = sp.speed
		a.wait = 0
	case sp.friendly && still > 300 && d < 160 && d > 34:
		a.tx, a.ty = px+dx/d*30, py+dy/d*30
		speed = sp.stroll * 0.7
	case a.wait > 0:
		a.wait--
		a.moving = false
		return
	case math.Hypot(a.tx-a.X, a.ty-a.Y) < 2:
		r, ang := a.rng.Float64()*50, a.rng.Float64()*2*math.Pi
		a.tx, a.ty = hx+math.Cos(ang)*r, hy+math.Sin(ang)*r*0.7
		a.wait = 60 + a.rng.IntN(240)
		a.moving = false
		return
	}
	if math.Hypot(a.tx-hx, a.ty-hy) > leash {
		a.tx, a.ty = hx, hy
	}
	mx, my := a.tx-a.X, a.ty-a.Y
	ml := math.Hypot(mx, my)
	if ml < 0.5 {
		a.moving = false
		return
	}
	nx, ny := a.X+mx/ml*speed, a.Y+my/ml*speed
	if !a.ok(w, nx, ny, sp) {
		a.tx, a.ty = hx, hy // turned back by water or shore: head home
		a.moving = false
		return
	}
	a.dist += speed
	a.X, a.Y, a.moving = nx, ny, true
	if math.Abs(mx) > 0.2 {
		a.FacingLeft = mx < 0
	}
}

func (a *Actor) Frame() string {
	if !a.moving {
		return "idle"
	}
	switch a.T.Kind {
	case world.Rabbit:
		return []string{"hop", "idle"}[int(a.dist/6)%2]
	case world.Duck:
		return "idle"
	}
	return []string{"walkA", "idle", "walkB", "idle"}[int(a.dist/5)%4]
}

// updateActors wakes animals near the walker and drops those far away.
func (g *Game) updateActors() {
	if g.actors == nil {
		g.actors = map[[2]int]*Actor{}
	}
	px, py := g.Player.X, g.Player.Y
	r := actorRadius
	for cy := floorDiv(int(py)-r, CS); cy <= floorDiv(int(py)+r, CS); cy++ {
		for cx := floorDiv(int(px)-r, CS); cx <= floorDiv(int(px)+r, CS); cx++ {
			ch := g.Chunks.peek(cx, cy)
			if ch == nil {
				continue
			}
			for _, t := range ch.things {
				if !isAnimal(t.Kind) {
					continue
				}
				k := [2]int{t.WX, t.WY}
				if _, ok := g.actors[k]; !ok && math.Hypot(float64(t.WX)-px, float64(t.WY)-py) < float64(r) {
					g.actors[k] = newActor(t)
				}
			}
		}
	}
	for k, a := range g.actors {
		if math.Hypot(float64(a.T.WX)-px, float64(a.T.WY)-py) > float64(r)+80 {
			delete(g.actors, k)
			continue
		}
		a.Update(g.World, px, py, g.still)
	}
}

// Flock is a small V of birds crossing the sky in daylight.
type Flock struct {
	X, Y, VX, VY float64
	N            int
	life         int
}

func (g *Game) updateFlock() {
	_, _, _, night := g.Sky.Light()
	if g.flock == nil {
		if night < 0.3 && g.Sky.Now.Rain < 0.4 && art.Rand01(g.World.Seed+71, g.Tick/60, 0) < 0.012 && g.Tick%60 == 0 {
			a := art.Rand01(g.World.Seed+72, g.Tick, 0) * 2 * math.Pi
			g.flock = &Flock{X: g.Player.X - math.Cos(a)*420, Y: g.Player.Y - math.Sin(a)*420, VX: math.Cos(a) * 1.6, VY: math.Sin(a) * 1.6,
				N: 3 + int(art.Hash(g.World.Seed+73, g.Tick, 0)%5), life: 600}
		}
		return
	}
	f := g.flock
	f.X, f.Y = f.X+f.VX, f.Y+f.VY
	if f.life--; f.life <= 0 {
		g.flock = nil
	}
}

// animalComing is true while a friendly animal is walking up to the still walker, so the idle walk waits for it.
func (g *Game) animalComing() bool {
	for _, a := range g.actors {
		if kinds[a.T.Kind].friendly && a.moving && math.Hypot(a.X-g.Player.X, a.Y-g.Player.Y) < 160 && g.still > 300 {
			return true
		}
	}
	return false
}
