package game

import (
	"image"
	"image/color"
	"math"
	"sort"
	"sync"

	"prowalk/art"
	"prowalk/world"
)

const (
	maxRise    = 100 // tallest ground in screen px; bounds how far below the frame terrain can rise into view
	waterCycle = 8.0 // seconds per water animation loop
)

type Renderer struct {
	Img   *image.RGBA
	depth *art.Depth
}

func NewRenderer(w, h int) *Renderer {
	return &Renderer{Img: image.NewRGBA(image.Rect(0, 0, w, h)), depth: &art.Depth{W: w, Row: make([]int32, w*h)}}
}

type spriteKey struct {
	kind   world.Kind
	v      uint64
	autumn bool
	snowy  bool
	frame  string
}

type spriteCache struct{ m map[spriteKey]*art.Sprite }

func newSpriteCache() *spriteCache { return &spriteCache{m: map[spriteKey]*art.Sprite{}} }

func (c *spriteCache) get(t world.Thing, frame string) *art.Sprite {
	k := spriteKey{t.Kind, t.Var, t.Autumn, t.Snowy, frame}
	if t.Kind >= world.Deer {
		k.v = 0 // creatures share art per frame
	}
	if s, ok := c.m[k]; ok {
		return s
	}
	if len(c.m) > 6000 {
		clear(c.m)
	}
	s := t.Sprite(frame)
	c.m[k] = s
	return s
}

type drawable struct {
	s      *art.Sprite
	x, y   int
	row    int
	flip   bool
	shadow bool
	walker bool
	sway   float64 // tip displacement in px at the sprite's top
	phase  float64
	thing  world.Thing // what a click on it acts on
	acts   bool
	wade   int // >0: standing this many px deep in water, so the legs are hidden below the waterline
}

// swayAmp is how much each kind bends: grasses whip, trunks barely move.
func swayAmp(k world.Kind) float64 {
	switch k {
	case world.Broadleaf, world.Conifer:
		return 1.6
	case world.Bush:
		return 0.8
	case world.Tuft, world.Flowers, world.Reeds:
		return 2.2
	}
	return 0
}

// Draw renders one frame into r.Img; it is pure CPU work so tests and the PNG dump share it with the window.
func (g *Game) Draw(r *Renderer) {
	img, d := r.Img, r.depth
	W, H := img.Rect.Dx(), img.Rect.Dy()
	ox := int(math.Round(g.camX)) - W/2
	oy := int(math.Round(g.camY*art.Squash-g.camZ)) - H/2
	t := math.Mod(float64(g.Tick)/60/waterCycle, 1)
	near := int(float64(oy+H+maxRise)/art.Squash) + 2

	g.dawn = g.dawnFrost()
	g.Chunks.Collect()
	cx0, cx1 := floorDiv(ox, CS), floorDiv(ox+W-1, CS)
	cy0, cy1 := floorDiv(int(float64(oy-maxRise)/art.Squash)-2, CS), floorDiv(near, CS)
	// a two-chunk ring around the view bakes in the background before the walker gets there
	for cy := cy0 - 2; cy <= cy1+2; cy++ {
		for cx := cx0 - 2; cx <= cx1+2; cx++ {
			g.Chunks.Prefetch(cx, cy)
		}
	}
	cols := make([][]*chunk, cx1-cx0+1)
	for cx := cx0; cx <= cx1; cx++ {
		col := make([]*chunk, cy1-cy0+1)
		for cy := cy0; cy <= cy1; cy++ {
			col[cy-cy0] = g.Chunks.get(cx, cy)
		}
		cols[cx-cx0] = col
	}
	// columns only read baked chunks, so they can be drawn in parallel
	const bands = 8
	var wg sync.WaitGroup
	for band := range bands {
		wg.Go(func() {
			for sx := band * W / bands; sx < (band+1)*W/bands; sx++ {
				g.terrainColumn(img, d, sx, ox, oy, near, t, cols[floorDiv(sx+ox, CS)-cx0], cy0)
			}
		})
	}
	wg.Wait()
	g.drawPrints(img, d, ox, oy)
	g.drawPuddles(img, d, ox, oy)

	wind := g.Sky.Wind()
	_, _, _, night := g.Sky.Light()
	lit := night > 0.1
	lights := []light{{0, 0, lanternR, 1, plain}} // the walker's own lantern, placed once the walker is
	var ds []drawable
	ground := func(wx, wy float64) int {
		return int(math.Floor(wy*art.Squash-g.World.Surface(wx, wy))) - oy
	}
	for cy := floorDiv(int(float64(oy-60)/art.Squash), CS); cy <= floorDiv(near, CS); cy++ {
		for cx := floorDiv(ox-40, CS); cx <= floorDiv(ox+W+40, CS); cx++ {
			cch := g.Chunks.get(cx, cy)
			for ti, th := range cch.things {
				if th.Kind == world.Waterfall {
					g.drawFalls(img, d, th, ox, oy) // drawn onto the terrain, before any sprite can stand in front
					continue
				}
				if isAnimal(th.Kind) || (g.dog != nil && same(th, g.dog.home)) || (g.boat != nil && same(th, g.boat.home)) {
					continue // drawn from live actors, or out walking with us
				}
				ch, i := g.Chunks.at(th.WX, th.WY)
				e := drawable{s: cch.sprites[ti], x: th.WX - ox, y: int(math.Floor(float64(th.WY)*art.Squash-float64(ch.surf[i]))) - oy,
					row: th.WY, flip: th.Flip, shadow: th.Shadow}
				if lit {
					e.s = g.light(th, e, &lights)
				}
				if _, ok := actionable(th); ok {
					e.thing, e.acts = th, true
				}
				if a := swayAmp(th.Kind); a > 0 {
					// gusts roll across the land as travelling waves, so grass ripples rather than pulsing in unison
					gust := 0.6 + 0.8*art.Noise(g.World.Seed+57, (float64(th.WX)-g.Sky.WindX*4)/140, float64(th.WY)/140)
					e.sway = a * wind * gust
					e.phase = float64(g.Tick)*0.05 + float64(th.WX)*0.045
				}
				ds = append(ds, e)
			}
		}
	}
	for _, a := range g.actors {
		th := a.T
		ds = append(ds, drawable{s: g.sprites.get(th, a.Frame()), x: int(math.Round(a.X)) - ox, y: ground(a.X, a.Y), row: int(math.Floor(a.Y)),
			flip: a.FacingLeft, shadow: th.Shadow})
	}
	p := &g.Player
	if dg := g.dog; dg != nil {
		f, left := dg.Frame(g.Tick, p)
		e := drawable{s: art.Creature("dog", f), x: int(math.Round(dg.X)) - ox, y: ground(dg.X, dg.Y),
			row: int(math.Floor(dg.Y)), flip: left, shadow: !dg.Swimming}
		if dep := g.World.Depth(dg.X, dg.Y); dep > 0 && !dg.Swimming {
			e.wade, e.shadow = 2+int(dep), false // paddling through the shallows: legs under the water
		}
		ds = append(ds, e)
	}
	lift := p.Lift
	if b := g.boat; b != nil {
		oar := 0
		if p.Rowing && p.Moving {
			oar = []int{-1, 1}[int(b.strokes*2)%2]
		}
		bob := int(math.Round(math.Sin(float64(g.Tick)*0.05+b.X*0.1) * 0.7))
		bt := b.home
		bt.WX, bt.WY = int(b.X), int(b.Y) // beached where we left it
		ds = append(ds, drawable{s: art.Rowboat(oar), x: int(math.Round(b.X)) - ox, y: ground(b.X, b.Y) + bob, row: int(math.Floor(b.Y)), flip: b.FacingLeft,
			thing: bt, acts: !p.Rowing})
		if p.Rowing {
			lift = 1 - bob // drawn before the boat so the near gunwale hides the legs; rides the same swell
		}
	}
	ws := art.Creature("walker", p.Frame())
	wk := drawable{s: ws, x: int(math.Round(p.X)) - ox, y: ground(p.X, p.Y) - lift, row: int(math.Floor(p.Y)) - boolInt(p.Rowing), flip: p.Flip(), shadow: !p.Wading && !p.Rowing, walker: true}
	if p.Climbing {
		// on the rungs: drawn in front of the bank it climbs, rising up the ladder's height on screen
		wk.y = ground(g.ladder.X, g.ladder.Foot) - int(g.climbK*float64(g.ladder.H-6))
		wk.row, wk.shadow = int(g.ladder.Foot)+1, false
	}
	ds = append(ds, wk)
	sort.SliceStable(ds, func(a, b int) bool { return ds[a].row < ds[b].row })
	g.view = view{rows: d.Row, w: W, h: H, ox: ox, oy: oy, hits: g.view.hits[:0]}
	for _, e := range ds {
		if e.acts || e.walker {
			g.view.hits = append(g.view.hits, hit{e: e, thing: e.thing, walker: e.walker})
		}
	}

	for _, e := range ds {
		if e.shadow {
			art.CastShadowAt(img, d, e.s, e.x, e.y, e.row)
		}
	}
	for _, e := range ds {
		switch {
		case e.walker:
			g.drawWalker(img, d, e)
		case e.wade > 0:
			cut := e.y - min(e.wade, 4)
			blit(img, d, e, func(x, y int) bool { return y >= cut })
			ripple(img, e.x, cut, 4+float64(g.Tick/8%3))
		default:
			blit(img, d, e, nil)
		}
	}
	switch {
	case g.Player.Rowing: // the hull hides the legs on purpose
	case g.Player.Wading:
		silhouette(img, wk, wk.y-4) // above the waterline only
	default:
		silhouette(img, wk, img.Rect.Max.Y)
	}
	g.drawDogSplash(img, ox, oy)
	g.drawFlock(img, ox, oy)
	g.clouds(img, d, ox)
	if sn := g.snowing(); sn > 0.01 {
		g.snowfall(img, sn)
	} else {
		g.rain(img)
	}
	lights[0].x, lights[0].y = wk.x, wk.y-8
	g.grade(img, d, lights, wk.row)
	if lit {
		g.windows(img, lights[1:])
	}
	g.fireflies(img, ox, oy)
	g.drawPointer(img, ox, oy)
}

// same compares things by kind and place, since flags like Snowy are added when a chunk bakes.
func same(a, b world.Thing) bool { return a.Kind == b.Kind && a.WX == b.WX && a.WY == b.WY }

func blit(dst *image.RGBA, d *art.Depth, e drawable, skip func(x, y int) bool) {
	s := e.s
	sw, sh := s.Img.Rect.Dx(), s.Img.Rect.Dy()
	W, H := dst.Rect.Dx(), dst.Rect.Dy()
	src, out := s.Img.Pix, dst.Pix
	bend := e.sway * math.Sin(e.phase)
	// straight into the pixel slices: this loop is most of the frame, and RGBAAt/SetRGBA per pixel doubled its cost
	for sy := range sh {
		y := e.y + sy - s.AY
		if y < 0 || y >= H {
			continue
		}
		shear := 0
		if bend != 0 && sy < s.AY {
			// shear: the top bends most, the base stays planted
			k := float64(s.AY-sy) / float64(s.AY)
			shear = int(math.Round(bend * k * k))
		}
		srow := sy * s.Img.Stride
		drow := y * dst.Stride
		rows := d.Row[y*W : (y+1)*W]
		for sx := range sw {
			si := srow + sx*4
			if src[si+3] == 0 {
				continue
			}
			dx := sx - s.AX
			if e.flip {
				dx = s.AX - sx
			}
			x := e.x + dx + shear
			if x < 0 || x >= W || int(rows[x]) > e.row || (skip != nil && skip(x, y)) {
				continue
			}
			di := drow + x*4
			out[di], out[di+1], out[di+2], out[di+3] = src[si], src[si+1], src[si+2], src[si+3]
		}
	}
}

// silhouette paints a warm outline of the walker wherever trees or hills cover them, so the player is never lost in a wood.
func silhouette(img *image.RGBA, e drawable, below int) {
	s := e.s
	b := s.Img.Bounds()
	// first find which of the walker's pixels ended up covered
	hidden := map[image.Point]bool{}
	mine := map[image.Point]bool{}
	for sy := 0; sy < b.Dy(); sy++ {
		for sx := 0; sx < b.Dx(); sx++ {
			c := s.Img.RGBAAt(sx, sy)
			if c.A == 0 {
				continue
			}
			dx := sx - s.AX
			if e.flip {
				dx = s.AX - sx
			}
			pt := image.Pt(e.x+dx, e.y+sy-s.AY)
			mine[pt] = true
			if pt.Y >= below {
				continue
			}
			if pt.In(img.Rect) && img.RGBAAt(pt.X, pt.Y) != c {
				hidden[pt] = true
			}
		}
	}
	// a cream fill ringed in dark plum reads against green woods and orange autumn alike
	fill, ring := color.RGBA{0xfc, 0xec, 0xc8, 255}, color.RGBA{0x3a, 0x26, 0x3e, 255}
	for pt := range hidden {
		o := img.RGBAAt(pt.X, pt.Y)
		img.SetRGBA(pt.X, pt.Y, color.RGBA{lerp8(o.R, fill.R, 0.8), lerp8(o.G, fill.G, 0.8), lerp8(o.B, fill.B, 0.8), 255})
		for _, n := range [4]image.Point{{1, 0}, {-1, 0}, {0, 1}, {0, -1}} {
			q := pt.Add(n)
			if !mine[q] && q.In(img.Rect) {
				o := img.RGBAAt(q.X, q.Y)
				img.SetRGBA(q.X, q.Y, color.RGBA{lerp8(o.R, ring.R, 0.7), lerp8(o.G, ring.G, 0.7), lerp8(o.B, ring.B, 0.7), 255})
			}
		}
	}
}

func (g *Game) drawWalker(img *image.RGBA, d *art.Depth, e drawable) {
	if !g.Player.Wading {
		blit(img, d, e, nil)
		return
	}
	// knee-deep: hide the legs and ring the waterline with a slow ripple
	cutRow := e.y - 4
	blit(img, d, e, func(x, y int) bool { return y >= cutRow })
	ripple(img, e.x, cutRow, 5+float64(g.Tick/8%4))
}

// ripple rings a waterline with the near half of a slow ring.
func ripple(img *image.RGBA, cx, cy int, r float64) {
	ring := color.RGBA{0xf2, 0xf6, 0xea, 255}
	for a := 0.0; a < 2*math.Pi; a += 0.25 {
		x, y := cx+int(math.Cos(a)*r), cy+int(math.Sin(a)*r*0.4)
		if image.Pt(x, y).In(img.Rect) && y >= cy {
			img.SetRGBA(x, y, ring)
		}
	}
}

// drawDogSplash draws a V of foam behind a swimming dog's nose, or droplets flung off as it shakes on the shore.
func (g *Game) drawDogSplash(img *image.RGBA, ox, oy int) {
	dg := g.dog
	if dg == nil || (!dg.Swimming && dg.shake == 0) {
		return
	}
	foam := color.RGBA{0xf2, 0xf6, 0xea, 255}
	x := int(math.Round(dg.X)) - ox
	y := int(math.Floor(dg.Y*art.Squash-g.World.Surface(dg.X, dg.Y))) - oy
	put := func(x, y int) {
		if image.Pt(x, y).In(img.Rect) {
			img.SetRGBA(x, y, foam)
		}
	}
	if dg.shake > 0 {
		for i := range 5 {
			a := float64(g.Tick*7+i*73) * 0.37
			r := 6 + float64((g.Tick+i*3)%5)
			put(x+int(math.Cos(a)*r), y-5+int(math.Sin(a)*r*0.6))
		}
		return
	}
	nose, back := 7, -1
	if _, left := dg.Frame(g.Tick, &g.Player); left {
		nose, back = -7, 1
	}
	for i := 1; i <= 6; i++ {
		if (i+g.Tick/8)%3 == 0 {
			continue // the wake breaks up as it spreads
		}
		sx := x + nose + back*i*2
		put(sx, y-1-i/2)
		put(sx, y+i/2)
	}
}

// drawFlock flies the birds 60 px above the land and drops their shadows straight down onto it.
func (g *Game) drawFlock(img *image.RGBA, ox, oy int) {
	f := g.flock
	if f == nil {
		return
	}
	frame := []string{"up", "down"}[g.Tick/8%2]
	b := art.Creature("bird", frame)
	px, py := -f.VY/1.6, f.VX/1.6 // perpendicular: wings of the V
	for i := range f.N {
		side := float64(i%2*2 - 1)
		rank := float64((i + 1) / 2)
		wx := f.X - f.VX/1.6*rank*10 + px*side*rank*9
		wy := f.Y - f.VY/1.6*rank*10 + py*side*rank*9
		gy := wy*art.Squash - g.World.Surface(wx, wy)
		x, sy, y := int(wx)-ox, int(gy)-oy, int(gy-60)-oy
		bb := b.Img.Bounds()
		for yy := range bb.Dy() {
			for xx := range bb.Dx() {
				if b.Img.RGBAAt(xx, yy).A != 0 {
					art.Shade(img, x+xx-b.AX, sy+yy-b.AY, 0.3)
				}
			}
		}
		art.Blit(img, b, x, y, f.VX < 0)
	}
}

func (g *Game) terrainColumn(img *image.RGBA, d *art.Depth, sx, ox, oy, near int, t float64, col []*chunk, cy0 int) {
	W, H := img.Rect.Dx(), img.Rect.Dy()
	wx := sx + ox
	cx := floorDiv(wx, CS)
	lx := wx - cx*CS
	top := H
	for wy := near; top > 0; wy-- {
		base := float64(wy)*art.Squash - float64(oy)
		if base < 0 {
			break // farther rows project above the frame
		}
		if base-maxRise >= float64(top) {
			continue
		}
		cy := floorDiv(wy, CS)
		if cy-cy0 < 0 || cy-cy0 >= len(col) {
			continue
		}
		ch := col[cy-cy0]
		i := (wy-cy*CS)*CS + lx
		y := int(math.Floor(base - float64(ch.surf[i])))
		if y >= top {
			continue
		}
		water := ch.depth[i] > 0
		c := ch.col[i]
		if water {
			c = art.WaterColor(float64(ch.depth[i]), wx, wy, t)
		} else if g.dawn > 0 && ch.rime[i] > 0 && art.Rand01(72, wx, wy) < g.dawn*float64(ch.rime[i])/255*0.6 {
			c = art.Frosted(c, 0.5)
		}
		span := top - y
		for py := max(y, 0); py < top; py++ {
			cc := c
			if !water && span > 3 && py > y+1 {
				cc = art.BankColor(ch.kind[i], wx, py-y, span) // steep near-face: exposed earth
			}
			img.SetRGBA(sx, py, cc)
			d.Row[py*W+sx] = int32(wy)
		}
		top = y
	}
}

func boolInt(b bool) int {
	if b {
		return 1
	}
	return 0
}
