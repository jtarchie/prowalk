package game

import (
	"fmt"
	"math"

	"prowalk/art"
	"prowalk/sound"
	"prowalk/world"
)

// Input is one tick of player intent, decoupled from any keyboard library.
type Input struct {
	DX, DY       float64
	Run          bool
	ToggleWander bool
	CycleTime    bool
	NextWeather  bool
	Sit          bool
	Pointer      bool // the mouse or a touch is over the frame, and mouse play is on
	PX, PY       int  // where, in frame pixels
	Down         bool // the button (or a finger) is down
}

const idleToWander = 45 * 60 // long enough for shy animals to come close before the walker sets off

type Game struct {
	World      *world.World
	Chunks     *Chunks
	Player     Player
	Wander     Wander
	Wandering  bool
	idle       int
	Tick       int
	camX, camY float64
	camZ       float64
	sprites    *spriteCache
	Sky        *Sky
	actors     map[[2]int]*Actor
	flock      *Flock
	still      int // ticks the walker has stood still
	rest       int // ticks left in an idle-walker rest
	restCool   int
	chose      bool         // the player sat down themselves
	route      [][2]float64 // detour waypoints around water the player is pushing against
	routeAng   float64
	blockAng   float64
	blockX     float64
	blockY     float64
	blockT     int
	wadeT      int
	routeBest  float64
	routeStall int
	hugDir     float64
	hugFrom    float64
	hug        float64 // -1/+1 while following a shore round a lake too wide to plan around
	dog        *Dog    // the dog walking with us, if any
	boat       *Boat
	rowDir     float64
	boatCool   int
	ladder     world.Ladder // the one being climbed
	climbK     float64      // 0 at its foot, 1 at its top
	climbDir   float64      // +1 climbing up, -1 down: where the idle walker keeps going
	ladderCool int
	dockCool   int // the idle walker won't head for a dock (it was out of reach)
	prints     []footprint
	cold       float64 // how cold it is where the walker stands
	dawn       float64 // dawn frost strength this frame
	wet        float64 // how full the puddles are
	splashes   []splash
	water      float64
	waterPan   float64
	falls      float64
	fallsPan   float64
	fire       float64        // nearness of a lit torch, for its crackle
	Steps      []sound.Ground // footfalls this tick, drained by the caller
	Wide       bool           // the view should zoom out: a hilltop, or resting
	prom       float64        // smoothed prominence
	viewWant   int            // ticks the view has wanted to switch
	viewHold   int            // ticks since the last switch
	note       string         // a brief card about something that happened
	noteT      int
	ptr        pointer
	ds         []drawable // the frame's sprites, kept to reuse the memory
	cloudField []float64
	view       view // what the last frame drew, for turning a click into a place or a thing
}

// view is the last frame's ground rows per pixel and its clickable sprites.
type view struct {
	rows   []int32
	w, h   int
	ox, oy int
	hits   []hit
}

func New(seed uint64) *Game {
	w := world.New(seed)
	g := &Game{viewHold: 600, World: w, Chunks: NewChunks(w), Wandering: true, sprites: newSpriteCache(), Sky: NewSky(seed)}
	g.Player.X, g.Player.Y = w.Spawn()
	g.Player.Facing = 1
	g.camX, g.camY = g.Player.X, g.Player.Y
	g.camZ = w.Surface(g.Player.X, g.Player.Y)
	return g
}

func (g *Game) Update(in Input) {
	g.Tick++
	g.Steps = g.Steps[:0]
	g.usePointer(&in)
	g.Player.easeSlide()
	if in.CycleTime {
		g.Sky.Speed = map[float64]float64{1: 20, 20: 100, 100: 1}[g.Sky.Speed]
	}
	if in.NextWeather {
		g.Sky.Next()
	}
	g.Sky.Update()
	manual := math.Hypot(in.DX, in.DY) > 0.01
	switch {
	case in.ToggleWander:
		g.Wandering = !g.Wandering
		g.idle = 0
	case manual:
		g.Wandering, g.idle = false, 0
	default:
		g.idle++
		if g.idle > idleToWander && !g.animalComing() {
			g.Wandering = true
		}
	}
	if g.ladderCool > 0 {
		g.ladderCool--
	}
	if g.dockCool > 0 {
		g.dockCool--
	}
	if g.noteT > 0 {
		g.noteT--
	}
	if g.updateBoat(in) {
		in.Sit = false // E was spent stepping into the boat
	}
	if g.Player.Rowing {
		dx, dy := in.DX, in.DY
		if g.Wandering && !manual {
			// the idle walker rows a steady course, easing toward its journey, until a shore takes it
			g.rowDir += math.Remainder(g.Wander.Journey-g.rowDir, 2*math.Pi) * 0.002
			dx, dy = math.Cos(g.rowDir), math.Sin(g.rowDir)
		}
		g.row(dx, dy)
	} else if g.Player.Climbing {
		dy := in.DY
		if g.Wandering && !manual {
			dy = -g.climbDir
		}
		g.climb(dy)
	} else {
		g.updateRest(in, manual)
		dx, dy, run := in.DX, in.DY, in.Run
		if g.Wandering && !manual {
			dx, dy = g.Wander.Dir(g.World, &g.Player)
			if g.Wander.Stalled {
				// a dock or ladder across water too deep to wade pinned us: forget them for a while
				g.dockCool, g.ladderCool, g.Wander.Stalled = boatAgain, ladderAgain, false
			}
			if tx, ty, ok := g.wanderToDock(); ok {
				dx, dy = tx, ty
			}
			if tx, ty, ok := g.wanderToLadder(); ok {
				dx, dy = tx, ty
			}
			run = false
		}
		if manual && !g.Player.Sitting {
			dx, dy = g.detour(dx, dy)
		}
		if g.Player.Sitting {
			dx, dy = 0, 0
		}
		if !g.tryLadder(dx, dy) {
			before := g.Player.dist
			g.Player.Step(g.World, dx, dy, run)
			g.footstep(before)
			g.walkerPrints(before)
		}
	}
	if g.Player.Moving {
		g.still = 0
	} else {
		g.still++
	}
	if g.Tick%15 == 0 {
		_, th := g.World.AtF(g.Player.X, g.Player.Y)
		g.cold = th.Cold
		g.prunePrints(0)
	}
	g.updateWet()
	g.updateView()
	g.Chunks.Evict()
	g.updateActors()
	g.updateDog()
	g.updateFlock()
	// soft camera: trails the walker so motion feels unhurried
	g.camX += (g.Player.X - g.camX) * 0.08
	g.camY += (g.Player.Y - g.camY) * 0.08
	g.camZ += (g.World.Surface(g.Player.X, g.Player.Y) - g.camZ) * 0.04
}

// Status is the one-glance info card text; plain ASCII because the card font has nothing else.
func (g *Game) Status() string {
	h, m := g.Sky.Clock()
	mode := "walking"
	switch {
	case g.Player.Sitting:
		mode = "resting"
	case g.Wandering:
		mode = "wandering"
	}
	return fmt.Sprintf("day %d  %02d:%02d  %s\n%s, %s\nwind %.1f  time %.0fx\nseed %d  at %.0f, %.0f",
		int(g.Sky.Day)+1, h, m, weathers[g.Sky.Target].Name, g.Region(), mode, g.Sky.Wind(), g.Sky.Speed*g.Sky.Boost, g.World.Seed, g.Player.X, g.Player.Y)
}

// Region names the strongest theme underfoot; standing on snow always reads as the snowy uplands.
func (g *Game) Region() string {
	s, th := g.World.AtF(g.Player.X, g.Player.Y)
	if s.Kind == art.KSnow || s.Kind == art.KIce {
		return "snowy uplands"
	}
	name, best := "meadow", 0.5
	for _, c := range []struct {
		n string
		v float64
	}{{"golden hills", th.Gold}, {"woodland", th.Wood}, {"autumn woods", th.Autumn}, {"snowy uplands", th.Cold}} {
		if c.v > best {
			name, best = c.n, c.v
		}
	}
	return name
}

// say shows a brief card, for things worth a word: the dog going home.
func (g *Game) say(s string) { g.note, g.noteT = s, 4*60 }

// Note is the brief card's text while it shows, or "".
func (g *Game) Note() string {
	if g.noteT <= 0 {
		return ""
	}
	return g.note
}

// Prompt is the hint for what E would do right here, or "" when nothing.
func (g *Game) Prompt() string {
	if pr := g.pointerPrompt(); pr != "" {
		return pr
	}
	if g.Player.Sitting || g.Player.Rowing {
		return ""
	}
	if _, ok := g.reachableBoat(); ok {
		return "E  take the rowboat"
	}
	if _, ok := g.homeDog(); ok {
		return "E  invite the dog along"
	}
	if _, ok := g.nearestSeat(24); ok && !g.Player.Wading {
		return "E  sit and rest"
	}
	return ""
}
