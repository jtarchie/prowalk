package game

import (
	"image"
	"image/color"
	"math"

	"prowalk/art"
	"prowalk/world"
)

const (
	holdToSteer = 30     // ticks a still press waits before it becomes steering; moving the pointer steers sooner
	dragToSteer = 6      // px the pointer moves while pressed before a click becomes steering
	cursorRest  = 3 * 60 // a still cursor fades after this long
	goalGiveUp  = 8 * 60 // no closer for this long and a click target is dropped; long enough to walk a detour round a pond
	arrive      = 3.0    // px from a spot that counts as there
	actReach    = 12.0   // px from a thing that counts as there, before doing its action
)

// pointer is the mouse or a touch, in frame pixels; the game turns it into a target to walk to.
type pointer struct {
	x, y     int
	on       bool // inside the frame, with mouse play enabled
	still    int  // ticks since it last moved
	held     int  // ticks the button has been down
	steering bool
	goal     *goal
	press    image.Point // where the button went down
	moved    bool        // dragged since then: a real steer, not a slow click
	clicked  *goal       // what the press itself asked for, kept if it turns out to be a slow click
	hover    hit
	hovering bool
}

// goal is where a click sent the walker: a spot, perhaps via a ladder, perhaps to do a thing's action there.
type goal struct {
	x, y  float64
	via   [][2]float64 // waypoints first, such as a ladder's foot
	thing *world.Thing // do its action (sit, invite, board) on arrival
	ring  bool
	age   int
	best  float64
	stall int
}

// hit is something drawn last frame that a click can act on, or the walker themself.
type hit struct {
	e      drawable
	thing  world.Thing
	walker bool
}

// actionable reports what a click on a thing would do, as the bottom card words it.
func actionable(t world.Thing) (string, bool) {
	switch {
	case t.Seat():
		return "sit and rest", true
	case t.Kind == world.Dog:
		return "invite the dog along", true
	case t.Kind == world.Boat:
		return "take the rowboat", true
	}
	return "", false
}

// pick returns the world point under a frame pixel, using the ground row the last frame drew there.
func (g *Game) pick(x, y int) (float64, float64, bool) {
	v := g.view
	if v.rows == nil || x < 0 || y < 0 || x >= v.w || y >= v.h {
		return 0, 0, false
	}
	return float64(x + v.ox), float64(v.rows[y*v.w+x]), true
}

// under finds the front-most actionable sprite (or the walker) at a frame pixel.
func (g *Game) under(x, y int) (hit, bool) {
	for i := len(g.view.hits) - 1; i >= 0; i-- {
		h := g.view.hits[i]
		s := h.e.s
		dx := x - h.e.x
		if h.e.flip {
			dx = -dx
		}
		sx, sy := s.AX+dx, s.AY+y-h.e.y
		if image.Pt(sx, sy).In(s.Img.Rect) && s.Img.RGBAAt(sx, sy).A != 0 {
			return h, true
		}
	}
	return hit{}, false
}

// usePointer turns the pointer into this tick's input: a direction toward the goal, or E on arrival.
func (g *Game) usePointer(in *Input) {
	pt := &g.ptr
	if in.PX != pt.x || in.PY != pt.y || !in.Pointer {
		pt.still = 0
	} else {
		pt.still++
	}
	pt.x, pt.y, pt.on = in.PX, in.PY, in.Pointer
	pt.hover, pt.hovering = hit{}, false
	if pt.on && pt.still < cursorRest { // no hover once the cursor has faded: a resting mouse says nothing
		if h, ok := g.under(pt.x, pt.y); ok && (!h.walker || g.canSitHere()) {
			pt.hover, pt.hovering = h, true
		}
	}
	keys := math.Hypot(in.DX, in.DY) > 0.01
	if keys {
		pt.goal, pt.steering = nil, false // the last input wins
	}
	switch {
	case !pt.on || !in.Down:
		if pt.steering {
			pt.goal = nil // let go of a steer and the walker stops
			if !pt.moved && pt.clicked != nil {
				pt.goal = pt.clicked // a slow click that never moved: still go there, and do what it pointed at
			}
		}
		pt.held, pt.steering, pt.moved, pt.clicked = 0, false, false, nil
	case pt.held == 0:
		pt.held, pt.press = 1, image.Pt(pt.x, pt.y)
		g.click(in)
		pt.clicked = pt.goal
	default:
		pt.held++
		if d := image.Pt(pt.x, pt.y).Sub(pt.press); d.X*d.X+d.Y*d.Y >= dragToSteer*dragToSteer {
			pt.moved = true
		}
		if (pt.held > holdToSteer || pt.moved) && !keys {
			// held: the target follows the cursor and no ring is shown
			if x, y, ok := g.pick(pt.x, pt.y); ok {
				pt.steering = true
				pt.goal = &goal{x: x, y: y, best: math.Inf(1)}
			}
		}
	}
	if pt.goal != nil && !keys {
		g.towardGoal(in)
	}
}

// click acts on a fresh press: the walker sits or stands, or a target is set on a thing or the ground.
func (g *Game) click(in *Input) {
	pt := &g.ptr
	if pt.hovering && pt.hover.walker {
		// click the walker: sit right here or stand up, never E's other jobs (boarding a boat, inviting a dog)
		if g.Player.Sitting {
			g.stand()
		} else {
			g.sit()
			g.Wandering, g.chose = false, true
		}
		pt.goal = nil
		return
	}
	x, y, ok := g.pick(pt.x, pt.y)
	if !ok {
		return
	}
	gl := &goal{x: x, y: y, ring: true, best: math.Inf(1)}
	if pt.hovering {
		t := pt.hover.thing
		gl.thing, gl.x, gl.y, gl.ring = &t, float64(t.WX), float64(t.WY)+2, false
	}
	gl.via = g.ladderVia(gl.x, gl.y)
	pt.goal = gl
}

// ladderVia routes a click over a bank through a ladder whose foot (or top) lies near the way there.
func (g *Game) ladderVia(x, y float64) [][2]float64 {
	p := &g.Player
	for cy := floorDiv(int(math.Min(p.Y, y))-60, world.LadH); cy <= floorDiv(int(math.Max(p.Y, y))+60, world.LadH); cy++ {
		for cx := floorDiv(int(math.Min(p.X, x))-60, world.LadW); cx <= floorDiv(int(math.Max(p.X, x))+60, world.LadW); cx++ {
			ld, ok := g.World.Ladder(cx, cy)
			if !ok || segDist(p.X, p.Y, x, y, ld.X, (ld.Foot+ld.Top)/2) > 60 {
				continue
			}
			switch {
			case p.Y > ld.Foot && y < ld.Top:
				return [][2]float64{{ld.X, ld.Foot + 2}, {ld.X, ld.Top - ladderReach - 2}}
			case p.Y < ld.Top && y > ld.Foot:
				return [][2]float64{{ld.X, ld.Top - 2}, {ld.X, ld.Foot + ladderReach + 2}}
			}
		}
	}
	return nil
}

func segDist(ax, ay, bx, by, px, py float64) float64 {
	dx, dy := bx-ax, by-ay
	l2 := dx*dx + dy*dy
	k := 0.0
	if l2 > 0 {
		k = math.Max(0, math.Min(1, ((px-ax)*dx+(py-ay)*dy)/l2))
	}
	return math.Hypot(ax+dx*k-px, ay+dy*k-py)
}

// towardGoal feeds the goal in as a held direction, so detours, rowing, ladders and standing up all just work.
func (g *Game) towardGoal(in *Input) {
	p, gl := &g.Player, g.ptr.goal
	gl.age++
	tx, ty := gl.x, gl.y
	if len(gl.via) > 0 {
		tx, ty = gl.via[0][0], gl.via[0][1]
		if math.Hypot(tx-p.X, ty-p.Y) < arrive {
			gl.via = gl.via[1:] // at a ladder's end: on to the next point, which leads straight along the rungs
			gl.best, gl.stall = math.Inf(1), 0
		}
	}
	if p.Climbing {
		in.DY = math.Copysign(1, ty-p.Y) // on the rungs: keep going the way the ladder leads
		return
	}
	d := math.Hypot(tx-p.X, ty-p.Y)
	if len(gl.via) == 0 {
		reach := arrive
		if gl.thing != nil {
			reach = actReach
		}
		if d < reach {
			if gl.thing != nil && !g.ptr.steering {
				in.Sit = true // arrived: do what E would do here
			}
			if !g.ptr.steering {
				g.ptr.goal = nil
			}
			return
		}
	}
	if d < gl.best-0.5 {
		gl.best, gl.stall = d, 0
	} else if gl.stall++; gl.stall > goalGiveUp && !g.ptr.steering {
		g.ptr.goal = nil // can't get any closer: give up quietly
		return
	}
	if d > 0 {
		in.DX, in.DY = (tx-p.X)/d, (ty-p.Y)/d
	}
}

// canSitHere is whether clicking the walker does anything: not in the water, a boat or on a ladder.
func (g *Game) canSitHere() bool {
	p := &g.Player
	return !p.Wading && !p.Rowing && !p.Climbing
}

// pointerPrompt is the bottom card while hovering something a click would act on.
func (g *Game) pointerPrompt() string {
	if !g.ptr.hovering {
		return ""
	}
	if g.ptr.hover.walker {
		if g.Player.Sitting {
			return "click  stand up"
		}
		return "click  sit here"
	}
	a, _ := actionable(g.ptr.hover.thing)
	return "click  " + a
}

var cursorRows = [...]string{
	"o.......",
	"oo......",
	"oco.....",
	"occo....",
	"occco...",
	"occcco..",
	"occccco.",
	"occcoooo",
	"ooco....",
	"o..oo...",
}

var (
	cursorCream = color.RGBA{0xfc, 0xec, 0xc8, 255}
	cursorPlum  = color.RGBA{0x3a, 0x26, 0x3e, 255}
)

func setPx(img *image.RGBA, x, y int, c color.RGBA) {
	if image.Pt(x, y).In(img.Rect) {
		img.SetRGBA(x, y, c)
	}
}

// drawPointer adds the hover outline and the destination ring on top of the finished frame.
func (g *Game) drawPointer(img *image.RGBA, ox, oy int) {
	pt := &g.ptr
	if pt.hovering {
		e := pt.hover.e
		s := e.s
		b := s.Img.Bounds()
		op := func(sx, sy int) bool { return image.Pt(sx, sy).In(b) && s.Img.RGBAAt(sx, sy).A != 0 }
		for sy := -1; sy <= b.Dy(); sy++ {
			for sx := -1; sx <= b.Dx(); sx++ {
				if !op(sx, sy) && (op(sx+1, sy) || op(sx-1, sy) || op(sx, sy+1) || op(sx, sy-1)) {
					dx := sx - s.AX
					if e.flip {
						dx = s.AX - sx
					}
					setPx(img, e.x+dx, e.y+sy-s.AY, cursorCream)
				}
			}
		}
	}
	if gl := pt.goal; gl != nil && gl.ring {
		x := int(gl.x) - ox
		y := int(math.Floor(gl.y*art.Squash-g.World.Surface(gl.x, gl.y))) - oy
		r := 3 + math.Min(float64(gl.age), 4)
		if gl.age > 4 {
			r = 5 + math.Sin(float64(gl.age)*0.07)
		}
		for a := 0.0; a < 2*math.Pi; a += 0.12 {
			px, py := x+int(math.Round(math.Cos(a)*r)), y+int(math.Round(math.Sin(a)*r*0.5))
			v := g.view
			if px < 0 || py < 0 || px >= v.w || py >= v.h || int(v.rows[py*v.w+px]) > int(gl.y)+8 {
				continue // hidden behind nearer ground, like anything else standing there
			}
			if art.Bayer(px, py) < 0.8 {
				setPx(img, px, py, cursorCream)
			}
		}
	}
}

// Cursor is where to draw the pointer, in frame pixels, while it should show; the window draws it above the cards.
func (g *Game) Cursor() (x, y int, show bool) {
	return g.ptr.x, g.ptr.y, g.ptr.on && g.ptr.still < cursorRest
}

// CursorImage is the pixel cursor: cream with a plum edge, at the art's own pixel size.
func CursorImage() *image.RGBA {
	img := image.NewRGBA(image.Rect(0, 0, len(cursorRows[0]), len(cursorRows)))
	for j, row := range cursorRows {
		for i := range len(row) {
			switch row[i] {
			case 'o':
				img.SetRGBA(i, j, cursorPlum)
			case 'c':
				img.SetRGBA(i, j, cursorCream)
			}
		}
	}
	return img
}
