package game

import (
	"fmt"
	"math"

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
}

const idleToWander = 20 * 60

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
	water      float64
	Steps      []sound.Ground // footfalls this tick, drained by the caller
	Wide       bool           // the view should zoom out: a hilltop, or resting
	prom       float64        // smoothed prominence
	viewWant   int            // ticks the view has wanted to switch
	viewHold   int            // ticks since the last switch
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
		if g.idle > idleToWander {
			g.Wandering = true
		}
	}
	g.updateRest(in, manual)
	dx, dy, run := in.DX, in.DY, in.Run
	if g.Wandering && !manual {
		dx, dy = g.Wander.Dir(g.World, &g.Player)
		run = false
	}
	if manual && !g.Player.Sitting {
		dx, dy = g.detour(dx, dy)
	}
	if g.Player.Sitting {
		dx, dy = 0, 0
	}
	before := g.Player.dist
	g.Player.Step(g.World, dx, dy, run)
	g.footstep(before)
	if g.Player.Moving {
		g.still = 0
	} else {
		g.still++
	}
	g.updateView()
	g.Chunks.Evict()
	g.updateActors()
	g.updateFlock()
	// soft camera: trails the walker so motion feels unhurried
	g.camX += (g.Player.X - g.camX) * 0.08
	g.camY += (g.Player.Y - g.camY) * 0.08
	g.camZ += (g.World.Surface(g.Player.X, g.Player.Y) - g.camZ) * 0.04
}

// Status is the one-glance info card text.
func (g *Game) Status() string {
	h, m := g.Sky.Clock()
	wander := ""
	if g.Wandering {
		wander = " · wander"
	}
	if g.Player.Sitting {
		wander += " · resting"
	}
	return fmt.Sprintf("day %d  %02d:%02d  ·  %s  ·  wind %.1f\nx %.0f  y %.0f%s  ·  time %.0fx\nseed %d",
		int(g.Sky.Day)+1, h, m, weathers[g.Sky.Target].Name, g.Sky.Wind(), g.Player.X, g.Player.Y, wander, g.Sky.Speed, g.World.Seed)
}
