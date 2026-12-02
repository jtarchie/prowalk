package game

import (
	"math"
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

// TestResumeAfterRowingKeepsTheBoat: quit while out rowing and the boat is beached beside you on resume.
func TestResumeAfterRowingKeepsTheBoat(t *testing.T) {
	g, dk, bt := dockGame(t)
	g.Update(Input{Sit: true})
	ux, uy := float64(bt.WX-dk.WX), float64(bt.WY-dk.WY)
	for range 120 {
		g.Update(Input{DX: ux, DY: uy})
	}
	h := Resume(g.Snapshot())
	if h.boat == nil {
		t.Fatal("boat lost on resume")
	}
	if _, ok := h.reachableBoat(); !ok {
		t.Errorf("boat at %.0f,%.0f is out of reach of the walker at %.0f,%.0f", h.boat.X, h.boat.Y, h.Player.X, h.Player.Y)
	}
}

// TestResumeOnIslandWithoutBoat: an old save on a small island gets a boat on the shore, and the idle walker leaves.
func TestResumeOnIslandWithoutBoat(t *testing.T) {
	g := Resume(Save{Seed: 7, X: 1427, Y: 1612, Weather: -1})
	if !g.stranded() {
		t.Skip("not an island any more")
	}
	if _, ok := g.reachableBoat(); !ok {
		t.Fatal("stranded with no boat in reach")
	}
	for range 5 * 60 * 60 {
		g.Update(Input{})
	}
	if d := math.Hypot(g.Player.X-1427, g.Player.Y-1612); d < 250 { // the islet is under 100 px across
		t.Errorf("still only %.0f px from the island after 5 min", d)
	}
}

// TestResumeKeepsTheDog: the dog walking with us is still with us after a restart.
func TestResumeKeepsTheDog(t *testing.T) {
	g := dogGame(t)
	g.Update(Input{Sit: true})
	for range 600 {
		g.Update(Input{DX: 1})
	}
	h := Resume(g.Snapshot())
	if h.dog == nil || h.dog.t != g.dog.t || !same(h.dog.home, g.dog.home) {
		t.Errorf("dog not kept: %+v", h.dog)
	}
}
