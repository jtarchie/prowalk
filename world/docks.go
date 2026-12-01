package world

import "prowalk/art"

const DockW, DockH = 480, 400

type dockPair struct {
	dock, boat Thing
	ok         bool
}

var dirs = [4][2]float64{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}

// Dock returns the dock and its moored boat in a cell, if the cell has a shore facing open water.
func (w *World) Dock(cx, cy int) (dock, boat Thing, ok bool) {
	k := [2]int32{int32(cx), int32(cy)}
	if d, hit := w.docks[k]; hit {
		return d.dock, d.boat, d.ok
	}
	if len(w.docks) > 1<<14 {
		clear(w.docks)
	}
	d := w.placeDock(cx, cy)
	w.docks[k] = d
	return d.dock, d.boat, d.ok
}

func (w *World) placeDock(cx, cy int) dockPair {
	for i := range 24 {
		h := art.Hash(w.Seed+60, cx*24+i, cy)
		sx := float64(cx*DockW) + float64(h%DockW)
		sy := float64(cy*DockH) + float64(h>>16%DockH)
		if d := w.Depth(sx, sy); d > -0.2 || d < -1.5 {
			continue // a dock starts right at the water's edge
		}
		for j := range 4 {
			dir := (j + int(h>>40%4)) % 4
			ux, uy := dirs[dir][0], dirs[dir][1]
			// open water: deep at the dock's end and well beyond, so the boat has somewhere to go
			if w.Depth(sx+ux*art.DockLen, sy+uy*art.DockLen) < WadeDepth || w.Depth(sx+ux*70, sy+uy*70) < WadeDepth || w.Depth(sx+ux*120, sy+uy*120) < WadeDepth {
				continue
			}
			v := h&^3 | uint64(dir)
			dk := Thing{Kind: Dock, Var: v, WX: int(sx), WY: int(sy)}
			if dir == 1 {
				dk.WY += art.DockLen // anchored at the far end so the planks sort in front of the water
			}
			bx, by := sx+ux*(art.DockLen+10), sy+uy*(art.DockLen+10)
			return dockPair{dk, Thing{Kind: Boat, Var: v, WX: int(bx), WY: int(by), Shadow: false}, true}
		}
	}
	return dockPair{}
}
