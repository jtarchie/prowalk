package world

import (
	"math"

	"prowalk/art"
)

const (
	LadW, LadH = 400, 400 // at most one ladder per cell this size
	ladSpan    = 14.0     // a ladder reaches this far either side of its middle, in world rows
	ladRise    = 22.0     // a bank must climb at least this much over the span to earn a ladder
)

// Ladder leans on a camera-facing bank: Foot and Top are its world rows, H its height on screen.
type Ladder struct {
	X, Foot, Top float64
	H            int
	ok           bool
}

// Ladder returns the cell's ladder, if it has a bank steep enough and facing the camera.
func (w *World) Ladder(cx, cy int) (Ladder, bool) {
	k := [2]int32{int32(cx), int32(cy)}
	l, hit := w.ladders[k]
	if !hit {
		if len(w.ladders) > 1<<14 {
			clear(w.ladders)
		}
		l = w.placeLadder(cx, cy)
		w.ladders[k] = l
	}
	return l, l.ok
}

func (w *World) placeLadder(cx, cy int) Ladder {
	var best Ladder
	bestScore := 0.0
	for i := range 48 {
		h := art.Hash(w.Seed+70, cx*48+i, cy)
		x := float64(cx*LadW) + float64(h%LadW)
		y := float64(cy*LadH) + float64(h>>16%LadH)
		lo, hi := w.Surface(x, y+ladSpan), w.Surface(x, y-ladSpan)
		rise := hi - lo
		// only banks facing the camera: one facing away hides behind its crest, one side-on shows the ladder edge-on
		if rise < ladRise || math.Abs(w.Surface(x+6, y)-w.Surface(x-6, y)) > rise*0.4 {
			continue
		}
		if w.Depth(x, y+ladSpan) > -1 || w.Depth(x, y-ladSpan) > -1 || w.Depth(x, y+ladSpan+12) > -1 {
			continue // dry at both ends and a step beyond the foot
		}
		score := rise
		if w.PathDist(x, y) < 60 {
			score += 15 // where a trail meets the bank, people would have put one
		}
		if score > bestScore {
			bestScore = score
			best = Ladder{X: x, Foot: y + ladSpan, Top: y - ladSpan, H: int(2*ladSpan*art.Squash+rise) + 4, ok: true}
		}
	}
	return best
}

// Thing is the ladder as a sprite standing at its foot; Var carries its height.
func (l Ladder) Thing() Thing {
	return Thing{Kind: LadderK, Var: uint64(l.H), WX: int(l.X), WY: int(l.Foot), Shadow: true}
}

// nearLadder keeps trees and scatter off a ladder, so nothing hides it.
func (w *World) nearLadder(x, y, r float64) bool {
	for cy := floorDiv(int(y-ladSpan-r), LadH); cy <= floorDiv(int(y+ladSpan+r), LadH); cy++ {
		for cx := floorDiv(int(x-r), LadW); cx <= floorDiv(int(x+r), LadW); cx++ {
			if l, ok := w.Ladder(cx, cy); ok && math.Abs(x-l.X) < r && y > l.Top-r && y < l.Foot+r {
				return true
			}
		}
	}
	return false
}
