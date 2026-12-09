package game

import (
	"math"

	"prowalk/art"
	"prowalk/sound"
	"prowalk/world"
)

const (
	restBoost   = 8           // time runs this much faster while sitting
	wanderRest  = 30 * 60     // how long the idle walker sits when it finds a seat
	wanderAgain = 5 * 60 * 60 // and how long before it will sit again, so it walks on
)

// nearestSeat finds a bench or stone within r of the walker among baked chunks.
func (g *Game) nearestSeat(r float64) (world.Thing, bool) {
	return g.nearest(r, world.Thing.Seat)
}

// nearest finds the closest baked thing within r of the walker that matches ok.
func (g *Game) nearest(r float64, ok func(world.Thing) bool) (world.Thing, bool) {
	p := &g.Player
	var best world.Thing
	bd := r
	for cy := floorDiv(int(p.Y-r), CS); cy <= floorDiv(int(p.Y+r), CS); cy++ {
		for cx := floorDiv(int(p.X-r), CS); cx <= floorDiv(int(p.X+r), CS); cx++ {
			ch := g.Chunks.peek(cx, cy)
			if ch == nil {
				continue
			}
			for _, t := range ch.things {
				if d := math.Hypot(float64(t.WX)-p.X, float64(t.WY)-p.Y); ok(t) && d < bd {
					best, bd = t, d
				}
			}
		}
	}
	return best, bd < r
}

// sit settles onto a nearby seat, or the grass where the walker stands.
func (g *Game) sit() {
	p := &g.Player
	p.Sitting, p.Lift, p.Moving = true, 0, false
	p.View = Side
	if t, ok := g.nearestSeat(24); ok {
		x, y := float64(t.WX), float64(t.WY)+1 // one row nearer so the walker sorts in front of the seat
		switch t.Kind {
		case world.Bench:
			p.Lift = 4
		case world.HollowLog:
			p.Lift, x = 4, x-4 // astride the trunk, clear of the hollow end
			if t.Flip {
				x += 8
			}
		default:
			y += 4 // lean against stones rather than perch on them
		}
		p.settle(x, y)
	}
}

func (g *Game) stand() {
	g.Player.Sitting, g.Player.Lift = false, 0
	g.rest, g.chose = 0, false
}

// updateRest handles sitting: the E key, the idle walker pausing at seats, and time hurrying while at rest.
func (g *Game) updateRest(in Input, manual bool) {
	p := &g.Player
	if g.restCool > 0 {
		g.restCool--
	}
	if in.Sit && !p.Sitting && g.invite() {
		return // E beside a dozing dog invites it along instead of sitting
	}
	switch {
	case in.Sit && p.Sitting, manual && p.Sitting:
		g.stand()
	case in.Sit && p.Wading:
		// nowhere to sit in the water
	case in.Sit:
		g.sit()
		g.Wandering, g.chose = false, true
	case g.Wandering && !p.Sitting && g.restCool == 0:
		if _, ok := g.nearestSeat(16); ok {
			g.sit()
			g.rest = wanderRest
		}
	case g.rest > 0:
		if g.rest--; g.rest == 0 {
			g.stand()
			g.restCool = wanderAgain
		}
	}
	boost := 1.0
	if p.Sitting && g.chose {
		boost = restBoost // only a rest the player chose hurries time; the idle walker's pauses keep the day steady
	}
	if p.Sitting {
		g.still++ // sitting calms animals faster than standing
	}
	g.Sky.Boost += (boost - g.Sky.Boost) * 0.01
}

// footstep reports the ground under a foot each time a foot lands (every other walk frame), for the sound engine.
func (g *Game) footstep(before float64) {
	p := &g.Player
	if !p.Moving || math.Floor(p.dist/18) == math.Floor(before/18) {
		return
	}
	gr := sound.Grass
	s, _ := g.World.AtF(p.X, p.Y)
	switch {
	case p.Wading:
		gr = sound.Splash
	case g.inPuddle(p.X, p.Y):
		gr = sound.Splash
		g.splashes = append(g.splashes, splash{p.X, p.Y, g.Tick})
	case g.World.PathDist(p.X, p.Y) < g.World.PathWidth(p.X, p.Y)+1:
		gr = sound.Path
	case s.Kind == art.KSand:
		gr = sound.Sand
	case s.Kind == art.KSnow:
		gr = sound.Crunch
	case s.Kind == art.KIce:
		gr = sound.Path
	}
	g.Steps = append(g.Steps, gr)
}

// Audio is the world as the sound engine hears it.
func (g *Game) Audio() sound.Params {
	_, _, _, night := g.Sky.Light()
	if g.Tick%10 == 0 {
		// how much of a small ring around the walker is water
		n, side := 0, 0.0
		for a := 0.0; a < 2*math.Pi; a += math.Pi / 6 {
			for _, r := range []float64{20, 50} {
				if g.World.Depth(g.Player.X+math.Cos(a)*r, g.Player.Y+math.Sin(a)*r) > 0 {
					n++
					side += math.Cos(a)
				}
			}
		}
		g.water = float64(n) / 24
		g.waterPan = side / math.Max(1, float64(n))
		g.falls, g.fallsPan, g.fire = 0, 0, 0
		if night > 0.1 {
			g.fire = g.nearFire()
		}
		if d, dx, ok := g.nearFalls(); ok {
			g.falls, g.fallsPan = math.Pow(1-d/300, 2), math.Max(-1, math.Min(1, dx/150))
		}
	}
	sn := g.snowing()
	return sound.Params{Wind: math.Min(1, g.Sky.Wind()/2), Rain: g.Sky.Now.Rain - sn, Night: night, Water: g.water, Snow: sn, WaterPan: g.waterPan, Falls: g.falls, FallsPan: g.fallsPan, Fire: g.fire}
}

// updateView widens the view on hilltops and while resting. A zoom is a big change on screen, so it needs a
// smoothed reading, a wish that lasts a few seconds, and a long hold after each switch, or rolling hills make it pump.
func (g *Game) updateView() {
	g.viewHold++
	if g.Tick%15 != 0 {
		return
	}
	g.prom += (g.prominence() - g.prom) * 0.1
	want := g.Wide
	switch {
	case (g.Player.Sitting && g.chose) || g.Player.Rowing:
		want = true // out on the water, or a rest you chose: take in the view (the idle walker's pauses don't zoom)
	case g.prom > 12:
		want = true
	case g.prom < 4:
		want = false
	}
	if want == g.Wide {
		g.viewWant = 0
		return
	}
	// sitting down zooms promptly; hills must persuade for 6 s and wait 30 s after the last switch, so it rarely pumps
	sat := g.Player.Sitting && g.chose
	if g.viewWant += 15; (sat && g.viewHold >= 300) || (g.viewWant >= 360 && g.viewHold >= 1800) {
		g.Wide, g.viewWant, g.viewHold = want, 0, 0
	}
}

// prominence is how far the walker stands above the land around them; high means a view worth widening for.
func (g *Game) prominence() float64 {
	p := &g.Player
	here, sum := g.World.Surface(p.X, p.Y), 0.0
	for i := range 8 {
		a := float64(i) * math.Pi / 4
		sum += g.World.Surface(p.X+math.Cos(a)*140, p.Y+math.Sin(a)*110)
	}
	return here - sum/8
}
