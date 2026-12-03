// Package game holds the simulation and a pure CPU renderer; it never imports Ebitengine so it runs headless.
package game

import (
	"image/color"
	"math"
	"runtime"
	"sync"

	"prowalk/art"
	"prowalk/world"
)

const CS = 64 // chunk edge in world pixels

type chunk struct {
	surf    [CS * CS]float32 // walker-visible height: ground, or water surface
	depth   [CS * CS]float32 // >0 means water this deep
	col     [CS * CS]color.RGBA
	kind    [CS * CS]art.Kind
	rime    [CS * CS]uint8   // how heavily dawn frost settles here, from the cold
	wn      [CS * CS]float32 // the water's still ripple texture, baked so each frame only adds the motion
	things  []world.Thing
	sprites []*art.Sprite // grown by the baker, nil for animals, which share per-frame art
	used    int
}

type baked struct {
	k  [2]int
	ch *chunk
}

type Chunks struct {
	w         *world.World
	m         map[[2]int]*chunk
	frame     int
	pending   map[[2]int]bool
	SyncBakes int // chunks the main thread had to bake itself; should stay near zero after start-up
	req       chan [2]int
	done      chan baked
}

const bakers = 3

// NewChunks starts background bakers; each owns a private World, which is safe because the world is a pure function of the seed.
func NewChunks(w *world.World) *Chunks {
	c := &Chunks{w: w, m: map[[2]int]*chunk{}, pending: map[[2]int]bool{}, req: make(chan [2]int, 64), done: make(chan baked, 64)}
	for range bakers {
		go func(w *world.World) {
			for k := range c.req {
				c.done <- baked{k, bake(w, k[0], k[1])}
			}
		}(world.New(w.Seed))
	}
	return c
}

// Prefetch asks a background baker for a chunk; if the queue is full it simply tries again next frame.
func (c *Chunks) Prefetch(cx, cy int) {
	k := [2]int{cx, cy}
	if ch := c.m[k]; ch != nil {
		ch.used = c.frame // the ring counts as in use, or eviction would throw it away and re-bake it forever
		return
	}
	if c.pending[k] {
		return
	}
	select {
	case c.req <- k:
		c.pending[k] = true
	default:
	}
}

// Collect adopts finished background bakes without blocking.
func (c *Chunks) Collect() {
	for {
		select {
		case b := <-c.done:
			delete(c.pending, b.k)
			if c.m[b.k] == nil {
				b.ch.used = c.frame
				c.m[b.k] = b.ch
			}
		default:
			return
		}
	}
}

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
		c.SyncBakes++
	}
	ch.used = c.frame
	return ch
}

// peek returns a chunk only if it is already baked, so background systems never force extra baking.
func (c *Chunks) peek(cx, cy int) *chunk { return c.m[[2]int{cx, cy}] }

// Evict drops chunks unseen for a while so an endless walk keeps memory flat.
func (c *Chunks) Evict() {
	c.frame++
	if len(c.m) < 640 { // the prefetch ring alone is ~400 chunks; at ~60 KB each this stays near 40 MB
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
	var thm [CS * CS]world.Theme
	for y := range side {
		for x := range side {
			s, th := w.At(x0+x-m, y0+y-m)
			gh[y*side+x] = s.H
			if x >= m && y >= m && x < CS+m && y < CS+m {
				smp[(y-m)*CS+(x-m)] = s
				thm[(y-m)*CS+(x-m)] = th
			}
		}
	}
	segs := w.Segments(float64(x0-8), float64(y0-8), float64(x0+CS+8), float64(y0+CS+8))
	ch := &chunk{}
	for y := range CS {
		for x := range CS {
			i := y*CS + x
			s := smp[i]
			ch.surf[i] = float32(math.Max(s.H, s.WaterH))
			ch.depth[i] = float32(s.WaterH - s.H)
			ch.kind[i] = s.Kind
			if s.WaterH > s.H {
				ch.wn[i] = float32(art.WaterNoise(x0+x, y0+y))
			}
			if s.WaterH <= s.H {
				if s.Kind == art.KGrass || s.Kind == art.KMeadow {
					ch.rime[i] = uint8(255 * math.Max(0, math.Min(1, (thm[i].Cold-0.1)/0.35)))
				}
				gi := (y+m)*side + x + m
				dx, dy := gh[gi+2]-gh[gi-2], gh[gi+2*side]-gh[gi-2*side]
				ch.col[i] = art.LandColor(s, x0+x, y0+y, dx, dy)
				if len(segs) > 0 {
					fx, fy := float64(x0+x), float64(y0+y)
					d, pw := world.SegDist(segs, fx, fy), w.PathWidth(fx, fy)
					switch {
					case d < pw && s.Kind == art.KSnow:
						ch.col[i] = art.Snow.Pick(0.42+d/pw*0.15, x0+x, y0+y, 0.2) // trampled snow, not bare earth
					case d < pw:
						ch.col[i] = art.PathColor(thm[i].Gold, thm[i].Wood, x0+x, y0+y, dx, dy, d/pw)
					case d < pw+1.3:
						ch.col[i] = art.Darken(ch.col[i], 0.25) // trodden fringe where grass meets the trail
					}
				}
			}
		}
	}
	for ly := floorDiv(y0, world.LmH) - 1; ly <= floorDiv(y0+CS, world.LmH)+1; ly++ {
		for lx := floorDiv(x0, world.LmW) - 1; lx <= floorDiv(x0+CS, world.LmW)+1; lx++ {
			for _, t := range w.Landmark(lx, ly).Things() {
				if t.WX >= x0 && t.WX < x0+CS && t.WY >= y0 && t.WY < y0+CS {
					ch.things = append(ch.things, t)
				}
			}
		}
	}
	for dy := floorDiv(y0, world.DockH) - 1; dy <= floorDiv(y0+CS, world.DockH)+1; dy++ {
		for dx := floorDiv(x0, world.DockW) - 1; dx <= floorDiv(x0+CS, world.DockW)+1; dx++ {
			if dk, bt, ok := w.Dock(dx, dy); ok {
				x, y, ux, uy := dockShore(dk)
				// a lantern on the bank beside the dock, so a boat is easy to find after dark
				lt := world.Thing{Kind: world.Lantern, Var: dk.Var, WX: int(x - ux*3 - uy*8), WY: int(y - uy*3 + ux*8)}
				for _, t := range []world.Thing{dk, bt, lt} {
					if t.WX >= x0 && t.WX < x0+CS && t.WY >= y0 && t.WY < y0+CS {
						ch.things = append(ch.things, t)
					}
				}
			}
		}
	}
	for ly := floorDiv(y0, world.LadH) - 1; ly <= floorDiv(y0+CS, world.LadH)+1; ly++ {
		for lx := floorDiv(x0, world.LadW) - 1; lx <= floorDiv(x0+CS, world.LadW)+1; lx++ {
			if ld, ok := w.Ladder(lx, ly); ok {
				if t := ld.Thing(); t.WX >= x0 && t.WX < x0+CS && t.WY >= y0 && t.WY < y0+CS {
					ch.things = append(ch.things, t)
				}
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
	for i, t := range ch.things {
		if t.Kind != world.Dock && t.Kind != world.Boat && w.Sample(t.WX, t.WY).Kind == art.KSnow {
			ch.things[i].Snowy = true // landmarks in the snow get capped too
		}
	}
	ch.sprites = make([]*art.Sprite, len(ch.things))
	for i, t := range ch.things {
		if !isAnimal(t.Kind) {
			ch.sprites[i] = t.Sprite("") // growing a tree costs ~2 ms, so do it here, off the main thread
		}
	}
	return ch
}

// at returns the baked pixel for world coordinates.
func (c *Chunks) at(wx, wy int) (*chunk, int) {
	cx, cy := floorDiv(wx, CS), floorDiv(wy, CS)
	return c.get(cx, cy), (wy-cy*CS)*CS + (wx - cx*CS)
}

// Warm bakes every missing chunk in the given ranges at once, across all cores, each baker with its own world.
func (c *Chunks) Warm(cx0, cx1, cy0, cy1 int) {
	var keys [][2]int
	for cy := cy0; cy <= cy1; cy++ {
		for cx := cx0; cx <= cx1; cx++ {
			if c.m[[2]int{cx, cy}] == nil {
				keys = append(keys, [2]int{cx, cy})
			}
		}
	}
	out := make([]*chunk, len(keys))
	n := max(1, runtime.NumCPU())
	var wg sync.WaitGroup
	for i := range n {
		wg.Go(func() {
			w := world.New(c.w.Seed)
			for j := i; j < len(keys); j += n {
				out[j] = bake(w, keys[j][0], keys[j][1])
			}
		})
	}
	wg.Wait()
	for j, k := range keys {
		out[j].used = c.frame
		c.m[k] = out[j]
	}
}
