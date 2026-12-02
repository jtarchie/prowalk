package game

import (
	"path/filepath"
	"testing"
)

func TestResumeWhereYouLeftOff(t *testing.T) {
	g := New(42)
	for range 3600 {
		g.Update(Input{})
	}
	path := filepath.Join(t.TempDir(), "sub", "save.json")
	if err := WriteSave(path, g.Snapshot()); err != nil {
		t.Fatal(err)
	}
	s, ok := ReadSave(path)
	if !ok {
		t.Fatal("save not read back")
	}
	h := Resume(s)
	if h.World.Seed != 42 || h.Player.X != g.Player.X || h.Player.Y != g.Player.Y || h.Sky.Day != g.Sky.Day || h.Sky.Target != g.Sky.Target {
		t.Errorf("resumed %+v, left %v,%v day %v", h.Player, g.Player.X, g.Player.Y, g.Sky.Day)
	}
	if _, ok := ReadSave(filepath.Join(t.TempDir(), "missing.json")); ok {
		t.Error("missing save should mean a fresh walk")
	}
}

func TestSnapshotOnWaterLandsAshore(t *testing.T) {
	g, dk, bt := dockGame(t)
	g.Update(Input{Sit: true})
	ux, uy := float64(bt.WX-dk.WX), float64(bt.WY-dk.WY)
	for range 120 {
		g.Update(Input{DX: ux, DY: uy})
	}
	if !g.Player.Rowing || g.World.Depth(g.Player.X, g.Player.Y) <= 0 {
		t.Fatal("test setup: should be out rowing")
	}
	s := g.Snapshot()
	if g.World.Depth(s.X, s.Y) >= 0 {
		t.Errorf("saved at depth %.1f", g.World.Depth(s.X, s.Y))
	}
}
