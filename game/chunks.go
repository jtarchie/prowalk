// Package game holds the simulation and a pure CPU renderer; it never imports Ebitengine so it runs headless.
package game

import (
	"image/color"
	"math"

	"prowalk/art"
	"prowalk/world"
)

const CS = 64 // chunk edge in world pixels

type chunk struct {
	surf   [CS * CS]float32 // walker-visible height: ground, or water surface
	depth  [CS * CS]float32 // >0 means water this deep
	col    [CS * CS]color.RGBA
	kind   [CS * CS]art.Kind
	things []world.Thing
	used   int
}

type Chunks struct {
	w     *world.World
	m     map[[2]int]*chunk
	frame int
}

func NewChunks(w *world.World) *Chunks { return &Chunks{w: w, m: map[[2]int]*chunk{}} }

func floorDiv(a, b int) int {
	q := a / b
	if a%b != 0 && (a < 0) != (b < 0) {
		q--
	}
	return q
}

func (c *Chunks) get(cx, cy int) *chunk {
	k := [2]int{cx, cy}
	ch, ok := c.m[k]
	if !ok {
		ch = bake(c.w, cx, cy)
		c.m[k] = ch
	}
	ch.used = c.frame
	return ch
}

// peek returns a chunk only if it is already baked, so background systems never force extra baking.
func (c *Chunks) peek(cx, cy int) *chunk { return c.m[[2]int{cx, cy}] }

// Evict drops chunks unseen for a while so an endless walk keeps memory flat.
func (c *Chunks) Evict() {
	c.frame++
	if len(c.m) < 200 {
		return
	}
	for k, ch := range c.m {
		if c.frame-ch.used > 90 {
			delete(c.m, k)
		}
	}
}

func (c *Chunks) Len() int { return len(c.m) }

// bake reads only the pure world function (with a margin for slopes), so a chunk never depends on its neighbours or on visit order.
func bake(w *world.World, cx, cy int) *chunk {
	const m = 2
	const side = CS + 2*m
	x0, y0 := cx*CS, cy*CS
	var gh [side * side]float64
	var smp [CS * CS]art.Sample
	for y := range side {
		for x := range side {
			s := w.Sample(x0+x-m, y0+y-m)
			gh[y*side+x] = s.H
			if x >= m && y >= m && x < CS+m && y < CS+m {
				smp[(y-m)*CS+(x-m)] = s
			}
		}
	}
	ch := &chunk{}
	for y := range CS {
		for x := range CS {
			i := y*CS + x
			s := smp[i]
			ch.surf[i] = float32(math.Max(s.H, s.WaterH))
			ch.depth[i] = float32(s.WaterH - s.H)
			ch.kind[i] = s.Kind
			if s.WaterH <= s.H {
				gi := (y+m)*side + x + m
				ch.col[i] = art.LandColor(s, x0+x, y0+y, gh[gi+2]-gh[gi-2], gh[gi+2*side]-gh[gi-2*side])
			}
		}
	}
	for cy2 := floorDiv(y0, world.CellH) - 1; cy2 <= floorDiv(y0+CS, world.CellH)+1; cy2++ {
		for cx2 := floorDiv(x0, world.CellW) - 1; cx2 <= floorDiv(x0+CS, world.CellW)+1; cx2++ {
			t := w.Cell(cx2, cy2)
			if t.Kind != world.None && t.WX >= x0 && t.WX < x0+CS && t.WY >= y0 && t.WY < y0+CS {
				ch.things = append(ch.things, t)
			}
		}
	}
	return ch
}

// at returns the baked pixel for world coordinates.
func (c *Chunks) at(wx, wy int) (*chunk, int) {
	cx, cy := floorDiv(wx, CS), floorDiv(wy, CS)
	return c.get(cx, cy), (wy-cy*CS)*CS + (wx - cx*CS)
}
