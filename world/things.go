package world

import "prowalk/art"

type Kind uint8

const (
	None Kind = iota
	Broadleaf
	Conifer
	Bush
	Flowers
	Tuft
	Boulder
	Reeds
	Lily
	Deer
	Rabbit
	Fox
	Duck
)

// Thing is one scattered object; it is fully described by its cell, so revisits match exactly.
type Thing struct {
	Kind   Kind
	Var    uint64
	WX, WY int
	Flip   bool
	Shadow bool
	Autumn bool
}

const CellW, CellH = 14, 12

// Cell decides what, if anything, grows in a scatter cell.
func (w *World) Cell(cx, cy int) Thing {
	s := w.Seed
	h := art.Hash(s+6, cx, cy)
	wx, wy := cx*CellW+int(h%CellW), cy*CellH+int(h>>8%CellH)
	sm, th := w.At(wx, wy)
	r := art.Rand01(s+5, cx, cy)
	g := art.FBM(s+9, float64(wx)/260, float64(wy)/210, 3)
	f := art.FBM(s+11, float64(wx)/120, float64(wy)/100, 2)
	grove := 0.73 - 0.13*th.Wood
	t := Thing{Var: h, WX: wx, WY: wy, Shadow: true}
	t.Autumn = th.Autumn+(art.Rand01(s+12, cx, cy)-0.5)*0.6 > 0.5
	depth := sm.WaterH - sm.H
	switch {
	case depth > 0 && depth < 2.5 && r < 0.12:
		t.Kind, t.Shadow = Reeds, false
	case depth > 3 && r < 0.012:
		t.Kind, t.Shadow = Lily, false
	case depth > 5 && r < 0.016:
		t.Kind, t.Shadow, t.Flip = Duck, false, h%2 == 0
	case depth > 0:
	case sm.Kind == art.KSand:
		if r < 0.01 {
			t.Kind = Boulder
		}
	case g > grove && r < 0.42:
		t.Kind = Broadleaf
		if sm.H > 55 || h>>20%4 == 0 {
			t.Kind = Conifer
		}
	case g > grove-0.05 && r < 0.1:
		t.Kind = Bush
	case r < 0.006:
		t.Kind = Broadleaf // lone tree in the open
	case f > 0.62 && r < 0.06+0.26*(1-th.Gold):
		t.Kind = Flowers
	case r < 0.02:
		t.Kind = Tuft
	case r < 0.024:
		t.Kind = Boulder
	case r < 0.0265 && th.Wood > 0.4:
		t.Kind, t.Flip = Deer, h%2 == 0
	case r < 0.029 && sm.Kind == art.KMeadow:
		t.Kind, t.Flip = Rabbit, h%2 == 0
	case r < 0.0292 && th.Wood > 0.25:
		t.Kind, t.Flip = Fox, h%2 == 0
	}
	return t
}

// Frames lists a thing's animation frames; plants have one.
func (t Thing) Frames() []string {
	switch t.Kind {
	case Deer, Fox:
		return []string{"idle", "idle", "walkA"}
	case Rabbit:
		return []string{"idle", "idle", "idle", "hop"}
	}
	return []string{""}
}

// Sprite builds the art for one frame; callers cache it because growing a tree is not free.
func (t Thing) Sprite(frame string) *art.Sprite {
	leaves := art.Leaf
	if t.Autumn {
		leaves = art.Autumn
	}
	switch t.Kind {
	case Broadleaf:
		return art.Broadleaf(t.Var, leaves)
	case Conifer:
		return art.Conifer(t.Var, false)
	case Bush:
		return art.Bush(t.Var, leaves)
	case Flowers:
		return art.Flowers(t.Var)
	case Tuft:
		return art.Tuft(t.Var, art.Grass, 1)
	case Boulder:
		return art.Boulder(t.Var, 3+int(t.Var>>30%4), t.Var%2 == 0)
	case Reeds:
		return art.Reeds(t.Var, 1)
	case Lily:
		return art.LilyPad(t.Var)
	case Deer:
		return art.Creature("deer", frame)
	case Rabbit:
		return art.Creature("rabbit", frame)
	case Fox:
		return art.Creature("fox", frame)
	case Duck:
		return art.Creature("duck", "idle")
	}
	return nil
}

// Tall reports things the walker can pass behind, which get a see-through cut-out.
func (t Thing) Tall() bool { return t.Kind == Broadleaf || t.Kind == Conifer }
