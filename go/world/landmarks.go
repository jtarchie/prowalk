package world

import (
	"math"

	"prowalk/art"
)

type LKind uint8

const (
	LNone LKind = iota
	LOak
	LStones
	LTower
	LBench
	LShrine
	LMaples
	LCairn // a plain trail junction; real landmarks are rarer, so finding one means something
	LLog
	LFalls
)

const LmW, LmH = 640, 500

type Landmark struct {
	Kind   LKind
	X, Y   float64
	FX, FY float64 // a waterfall's foot, in the pool below its bank
	Var    uint64
}

// Landmark is at most one per large cell, kept to the cell's inner area so clearings never straddle cells.
func (w *World) Landmark(cx, cy int) Landmark {
	k := [2]int32{int32(cx), int32(cy)}
	if l, ok := w.lms[k]; ok {
		return l
	}
	if len(w.lms) > 1<<14 {
		clear(w.lms)
	}
	l := w.placeLandmark(cx, cy)
	w.lms[k] = l
	return l
}

func (w *World) placeLandmark(cx, cy int) Landmark {
	h := art.Hash(w.Seed+30, cx, cy)
	if h%10 >= 8 {
		return Landmark{}
	}
	for i := range 8 {
		hh := art.Hash(w.Seed+31, cx*8+i, cy)
		x := float64(cx*LmW) + LmW*(0.2+0.6*float64(hh%1000)/1000)
		y := float64(cy*LmH) + LmH*(0.2+0.6*float64(hh>>16%1000)/1000)
		if w.Depth(x, y) > -3 || math.Abs(w.Surface(x+10, y)-w.Surface(x-10, y)) > 6 {
			continue
		}
		_, th := w.AtF(x, y)
		l := Landmark{X: x, Y: y, Var: hh}
		switch {
		case hh>>44%6 != 0:
			l.Kind = LCairn
		case w.fallsNear(&l):
			l.Kind = LFalls
		case w.Surface(x, y) > 40:
			l.Kind = LBench
			if hh>>40%2 == 0 {
				l.Kind = LTower
			}
		case th.Wood > 0.5:
			l.Kind = LShrine
			if hh>>36%2 == 0 {
				l.Kind = LLog
			}
		case th.Autumn > 0.5:
			l.Kind = LMaples
		case th.Gold > 0.5:
			l.Kind = LStones
		default:
			l.Kind = LOak
		}
		return l
	}
	return Landmark{}
}

// clearing is how far plants keep back from a landmark.
func (l Landmark) clearing() float64 {
	switch l.Kind {
	case LStones, LMaples:
		return 46
	case LCairn:
		return 12
	case LNone:
		return 0
	}
	return 28
}

// Things expands a landmark into sprites; multi-part landmarks are separate things so each sorts in depth.
func (l Landmark) Things() []Thing {
	at := func(k Kind, dx, dy float64, v uint64) Thing {
		return Thing{Kind: k, Var: v, WX: int(l.X + dx), WY: int(l.Y + dy), Shadow: true}
	}
	var out []Thing
	switch l.Kind {
	case LOak:
		out = append(out, at(GiantOak, 0, 0, l.Var))
	case LTower:
		out = append(out, at(Tower, 0, 0, l.Var))
	case LBench:
		out = append(out, at(Bench, 0, 0, l.Var), at(Lantern, -16, -2, l.Var))
	case LShrine:
		out = append(out, at(Shrine, 0, 0, l.Var), at(Torch, -13, 4, l.Var), at(Torch, 13, 4, l.Var+1))
	case LCairn:
		return []Thing{at(Cairn, 0, 0, l.Var)}
	case LFalls:
		out = append(out, Thing{Kind: Waterfall, Var: l.Var, WX: int(l.FX), WY: int(l.FY)}, at(Boulder, 0, 0, l.Var))
	case LLog:
		lg := at(HollowLog, 0, 0, l.Var)
		lg.Flip = l.Var>>30%2 == 0
		out = append(out, lg)
		if l.Var>>50%3 == 0 {
			// curled up in the hollow, a rabbit or a fox
			k, dx := Rabbit, 10.0
			if l.Var>>52%2 == 0 {
				k = Fox
			}
			if lg.Flip {
				dx = -dx
			}
			a := at(k, dx, 1, l.Var)
			a.Flip = lg.Flip
			out = append(out, a)
		}
	case LStones, LMaples:
		n, rx, ry, k := 7, 26.0, 20.0, StandingStone
		if l.Kind == LMaples {
			n, rx, ry, k = 6, 34, 26, Maple
		}
		for i := range n {
			a := float64(i)/float64(n)*2*math.Pi + 0.3
			out = append(out, at(k, math.Cos(a)*rx, math.Sin(a)*ry, l.Var+uint64(i)))
		}
		if l.Kind == LStones {
			out = append(out, at(Campfire, 0, 0, l.Var))
		}
	}
	if l.Kind != LNone {
		out = append(out, at(Signpost, 16, 16, l.Var))
	}
	if l.Kind != LNone && l.Var>>48%3 == 0 {
		out = append(out, at(Dog, -20, 12, l.Var)) // about one landmark in three has a dog dozing by it
	}
	return out
}

type Seg struct{ AX, AY, BX, BY float64 }

// edge returns the flattened trail between two landmark cells, or nil if there is none or it would cross deep water.
func (w *World) edge(ax, ay, bx, by int) edgeData {
	k := [4]int32{int32(ax), int32(ay), int32(bx), int32(by)}
	if e, ok := w.edges[k]; ok {
		return e
	}
	if len(w.edges) > 1<<14 {
		clear(w.edges)
	}
	var e edgeData
	a, b := w.Landmark(ax, ay), w.Landmark(bx, by)
	if a.Kind != LNone && b.Kind != LNone {
		e.segs = w.trail(a, b)
	}
	e.x0, e.y0, e.x1, e.y1 = math.Inf(1), math.Inf(1), math.Inf(-1), math.Inf(-1)
	for _, s := range e.segs {
		e.x0, e.x1 = math.Min(e.x0, math.Min(s.AX, s.BX)), math.Max(e.x1, math.Max(s.AX, s.BX))
		e.y0, e.y1 = math.Min(e.y0, math.Min(s.AY, s.BY)), math.Max(e.y1, math.Max(s.AY, s.BY))
	}
	w.edges[k] = e
	return e
}

// edgeData is one trail between neighbouring landmark cells, with its bounding box so lookups can skip it whole.
type edgeData struct {
	segs           []Seg
	x0, y0, x1, y1 float64
}

func (w *World) trail(a, b Landmark) []Seg {
	const n = 28
	dx, dy := b.X-a.X, b.Y-a.Y
	l := math.Hypot(dx, dy)
	px, py := -dy/l, dx/l
	bend := (float64(art.Hash(w.Seed+32, int(a.X), int(b.Y))%1000)/1000 - 0.5) * 0.5 * l
	cx, cy := (a.X+b.X)/2+px*bend, (a.Y+b.Y)/2+py*bend
	pts := make([][2]float64, n+1)
	for i := range n + 1 {
		t := float64(i) / n
		u := 1 - t
		x := u*u*a.X + 2*u*t*cx + t*t*b.X
		y := u*u*a.Y + 2*u*t*cy + t*t*b.Y
		// a gentle meander so trails wander like they were walked, not drawn
		m := math.Sin(t*math.Pi*3+float64(a.Var%7)) * 14 * math.Sin(t*math.Pi)
		x, y = x+px*m, y+py*m
		if w.Depth(x, y) >= WadeDepth {
			return nil
		}
		pts[i] = [2]float64{x, y}
	}
	segs := make([]Seg, n)
	for i := range n {
		segs[i] = Seg{pts[i][0], pts[i][1], pts[i+1][0], pts[i+1][1]}
	}
	return segs
}

// Segments returns every trail segment that may lie within a box, so callers can test many pixels cheaply.
func (w *World) Segments(x0, y0, x1, y1 float64) []Seg {
	var out []Seg
	c0, r0 := int(math.Floor(x0/LmW))-1, int(math.Floor(y0/LmH))-1
	c1, r1 := int(math.Floor(x1/LmW))+1, int(math.Floor(y1/LmH))+1
	for cy := r0; cy <= r1; cy++ {
		for cx := c0; cx <= c1; cx++ {
			for _, n := range [3][2]int{{1, 0}, {0, 1}, {1, 1}} {
				e := w.edge(cx, cy, cx+n[0], cy+n[1])
				if e.x1 < x0 || e.x0 > x1 || e.y1 < y0 || e.y0 > y1 {
					continue // the whole trail misses the box
				}
				for _, s := range e.segs {
					if math.Max(s.AX, s.BX) < x0 || math.Min(s.AX, s.BX) > x1 || math.Max(s.AY, s.BY) < y0 || math.Min(s.AY, s.BY) > y1 {
						continue
					}
					out = append(out, s)
				}
			}
		}
	}
	return out
}

func SegDist(segs []Seg, x, y float64) float64 {
	best := math.Inf(1)
	for _, s := range segs {
		dx, dy := s.BX-s.AX, s.BY-s.AY
		t := math.Max(0, math.Min(1, ((x-s.AX)*dx+(y-s.AY)*dy)/(dx*dx+dy*dy)))
		best = math.Min(best, math.Hypot(x-(s.AX+t*dx), y-(s.AY+t*dy)))
	}
	return best
}

// PathWidth wobbles along the trail so its edges look trodden rather than ruled.
func (w *World) PathWidth(x, y float64) float64 {
	return 2.4 + art.Noise(w.Seed+33, x/9, y/9)*1.6
}

// PathDist is the distance from a point to the nearest trail.
func (w *World) PathDist(x, y float64) float64 {
	return SegDist(w.Segments(x-30, y-30, x+30, y+30), x, y)
}

// NearestOnTrail returns the closest trail point within r and the trail's direction there.
func (w *World) NearestOnTrail(x, y, r float64) (px, py, dx, dy float64, ok bool) {
	best := r
	for _, s := range w.Segments(x-r, y-r, x+r, y+r) {
		sx, sy := s.BX-s.AX, s.BY-s.AY
		l2 := sx*sx + sy*sy
		t := math.Max(0, math.Min(1, ((x-s.AX)*sx+(y-s.AY)*sy)/l2))
		qx, qy := s.AX+t*sx, s.AY+t*sy
		if d := math.Hypot(x-qx, y-qy); d < best {
			l := math.Sqrt(l2)
			best, px, py, dx, dy, ok = d, qx, qy, sx/l, sy/l, true
		}
	}
	return
}

// Puddle is a low spot on a trail where rain collects; where they lie is fixed by the seed, only how full they are changes.
type Puddle struct{ X, Y, RX, RY float64 }

// Puddles lists the puddle spots along trails within a box.
func (w *World) Puddles(x0, y0, x1, y1 float64) []Puddle {
	var out []Puddle
	for _, s := range w.Segments(x0, y0, x1, y1) {
		h := art.Hash(w.Seed+34, int(s.AX*7+s.BX), int(s.AY*7+s.BY))
		if h%100 >= 30 {
			continue
		}
		f := 0.2 + float64(h>>8%60)/100
		p := Puddle{X: s.AX + (s.BX-s.AX)*f, Y: s.AY + (s.BY-s.AY)*f, RX: 3 + float64(h>>16%4), RY: 2 + float64(h>>24%2)}
		if p.X < x0 || p.X > x1 || p.Y < y0 || p.Y > y1 {
			continue
		}
		if smp, _ := w.AtF(p.X, p.Y); smp.Kind == art.KSnow || smp.Kind == art.KIce || smp.WaterH > smp.H {
			continue
		}
		out = append(out, p)
	}
	return out
}

// fallsNear looks around a landmark spot for water at the foot of a tall bank facing the viewer, where a waterfall can spill.
func (w *World) fallsNear(l *Landmark) bool {
	for dy := -60.0; dy <= 60; dy += 6 {
		for dx := -60.0; dx <= 60; dx += 6 {
			x, y := l.X+dx, l.Y+dy
			if w.Depth(x, y) < 0.8 || w.Depth(x-8, y) < 0.3 || w.Depth(x+8, y) < 0.3 || w.Depth(x, y+8) < 0.3 {
				continue
			}
			for d := 2.0; d <= 10; d++ {
				if w.Depth(x, y-d) <= 0 && w.Surface(x, y-d) > 11 {
					l.FX, l.FY = x, y
					return true
				}
			}
		}
	}
	return false
}
