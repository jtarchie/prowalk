package game

import (
	"math"

	"prowalk/world"
)

// Input is one tick of player intent, decoupled from any keyboard library.
type Input struct {
	DX, DY       float64
	Run          bool
	ToggleWander bool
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
}

func New(seed uint64) *Game {
	w := world.New(seed)
	g := &Game{World: w, Chunks: NewChunks(w), Wandering: true, sprites: newSpriteCache()}
	g.Player.X, g.Player.Y = w.Spawn()
	g.Player.Facing = 1
	g.camX, g.camY = g.Player.X, g.Player.Y
	g.camZ = w.Surface(g.Player.X, g.Player.Y)
	return g
}

func (g *Game) Update(in Input) {
	g.Tick++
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
	dx, dy, run := in.DX, in.DY, in.Run
	if g.Wandering && !manual {
		dx, dy = g.Wander.Dir(g.World, &g.Player)
		run = false
	}
	g.Player.Step(g.World, dx, dy, run)
	// soft camera: trails the walker so motion feels unhurried
	g.camX += (g.Player.X - g.camX) * 0.08
	g.camY += (g.Player.Y - g.camY) * 0.08
	g.camZ += (g.World.Surface(g.Player.X, g.Player.Y) - g.camZ) * 0.04
}
