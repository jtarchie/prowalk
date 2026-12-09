package game

import (
	"image/png"
	"math"
	"os"
	"testing"

	"prowalk/world"
)

// pointerGame stands the walker on open ground and draws a frame, so clicks have something to land on.
func pointerGame(t *testing.T) (*Game, *Renderer) {
	g := New(7)
	g.Wandering = false
	x, y, ok := dryRun(g, 1, 0)
	if !ok {
		t.Fatal("no open ground")
	}
	g.Player.X, g.Player.Y = x+200, y
	g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
	r := NewRenderer(480, 270)
	g.Draw(r)
	return g, r
}

func press(g *Game, r *Renderer, x, y int, ticks int, also Input) {
	for range ticks {
		in := also
		in.Pointer, in.PX, in.PY, in.Down = true, x, y, true
		g.Update(in)
		g.Draw(r)
	}
}

func idle(g *Game, r *Renderer, x, y int, ticks int) {
	for range ticks {
		g.Update(Input{Pointer: true, PX: x, PY: y})
		if g.Tick%4 == 0 {
			g.Draw(r)
		}
	}
}

// TestClickToWalk: a click on the ground sends the walker to that exact spot, where it stops.
func TestClickToWalk(t *testing.T) {
	g, r := pointerGame(t)
	wx, wy, ok := g.pick(240-70, 135+10)
	if !ok {
		t.Fatal("nothing under the click")
	}
	press(g, r, 240-70, 135+10, 1, Input{})
	if g.ptr.goal == nil || !g.ptr.goal.ring {
		t.Fatal("a click should set a marked goal")
	}
	idle(g, r, 240-70, 135+10, 20)
	g.Sky.Day = 0.45
	g.Draw(r)
	if dir := shotDirEnv(); dir != "" {
		savePNG(dir+"/click-walk.png", r)
	}
	idle(g, r, 240-70, 135+10, 6*60)
	if d := math.Hypot(g.Player.X-wx, g.Player.Y-wy); d > arrive+1 || g.Player.Moving || g.ptr.goal != nil {
		t.Errorf("walker %.1f px from the click, moving %v, goal %v", d, g.Player.Moving, g.ptr.goal != nil)
	}
}

// TestHoldToSteer: holding the button steers toward the cursor; letting go stops.
func TestHoldToSteer(t *testing.T) {
	g, r := pointerGame(t)
	x0 := g.Player.X
	press(g, r, 400, 135, 3*60, Input{})
	if !g.ptr.steering || g.Player.X-x0 < 60 {
		t.Fatalf("steering %v, walked %.0f px", g.ptr.steering, g.Player.X-x0)
	}
	idle(g, r, 400, 135, 30)
	if g.Player.Moving || g.ptr.goal != nil {
		t.Error("letting go should stop the walker")
	}
}

// TestKeysCancelClick: a movement key overrides a click target.
func TestKeysCancelClick(t *testing.T) {
	g, r := pointerGame(t)
	press(g, r, 100, 135, 1, Input{})
	g.Update(Input{DX: 1})
	if g.ptr.goal != nil {
		t.Error("a key should drop the click target")
	}
}

// TestClickWalkerSits: clicking the walker sits down; clicking again stands.
func TestClickWalkerSits(t *testing.T) {
	g, r := pointerGame(t)
	var wx, wy int
	for _, h := range g.view.hits {
		if h.walker {
			wx, wy = h.e.x, h.e.y-6
		}
	}
	press(g, r, wx, wy, 1, Input{})
	idle(g, r, wx, wy, 2)
	if !g.Player.Sitting {
		t.Fatal("clicking the walker should sit")
	}
	g.Draw(r)
	press(g, r, wx, wy, 1, Input{})
	if g.Player.Sitting {
		t.Error("clicking again should stand")
	}
}

// TestClickBench: hovering a bench names its action; a click walks there and sits on it.
func TestClickBench(t *testing.T) {
	g := New(7)
	g.Wandering = false
	var l world.Landmark
	for cy := -12; cy <= 12 && l.Kind != world.LBench; cy++ {
		for cx := -12; cx <= 12; cx++ {
			if l = g.World.Landmark(cx, cy); l.Kind == world.LBench {
				break
			}
		}
	}
	g.Player.X, g.Player.Y = l.X+40, l.Y+40
	g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
	r := NewRenderer(480, 270)
	g.Draw(r)
	bx, by := -1, -1
	for _, h := range g.view.hits {
		if h.thing.Kind == world.Bench {
			bx, by = h.e.x, h.e.y-3
		}
	}
	if bx < 0 {
		t.Fatal("bench not clickable")
	}
	idle(g, r, bx, by, 1)
	if pr := g.Prompt(); pr != "click  sit and rest" {
		t.Errorf("hover prompt %q", pr)
	}
	press(g, r, bx, by, 1, Input{})
	idle(g, r, bx, by, 6*60)
	if !g.Player.Sitting || g.Player.Lift != 4 {
		t.Errorf("should be sitting on the bench: sitting %v lift %d at %.0f,%.0f bench %.0f,%.0f", g.Player.Sitting, g.Player.Lift, g.Player.X, g.Player.Y, l.X, l.Y)
	}
	shot(t, g, "click-bench")
}

// TestClickOverBank: a click on the crest above a ladder routes up the ladder rather than scrambling.
func TestClickOverBank(t *testing.T) {
	g, l := ladderGame(t)
	g.Player.X, g.Player.Y = l.X+10, l.Foot+40
	g.camX, g.camY, g.camZ = l.X, l.Foot, g.World.Surface(l.X, l.Foot)
	r := NewRenderer(480, 270)
	g.Draw(r)
	tx, ty := l.X+5, l.Top-20
	sx := int(tx) - g.view.ox
	sy := int(math.Floor(ty*0.75-g.World.Surface(tx, ty))) - g.view.oy
	if _, wy, ok := g.pick(sx, sy); !ok || wy > l.Top {
		t.Fatalf("pixel %d,%d picks row %.0f, not above the ladder top %.0f", sx, sy, wy, l.Top)
	}
	press(g, r, sx, sy, 1, Input{})
	climbed := false
	for range 12 * 60 {
		g.Update(Input{})
		climbed = climbed || g.Player.Climbing
	}
	if !climbed || g.Player.Y > l.Top {
		t.Errorf("climbed %v, walker at %.0f,%.0f, ladder %.0f..%.0f", climbed, g.Player.X, g.Player.Y, l.Foot, l.Top)
	}
}

func shotDirEnv() string { return os.Getenv("SHOT") }

func savePNG(path string, r *Renderer) {
	f, _ := os.Create(path)
	png.Encode(f, r.Img)
	f.Close()
}

// TestSlowClick: a press held a moment without moving is still a click: on a bench it sits, on the ground it arrives.
func TestSlowClick(t *testing.T) {
	g := New(7)
	g.Wandering = false
	var l world.Landmark
	for cy := -12; cy <= 12 && l.Kind != world.LBench; cy++ {
		for cx := -12; cx <= 12; cx++ {
			if l = g.World.Landmark(cx, cy); l.Kind == world.LBench {
				break
			}
		}
	}
	g.Player.X, g.Player.Y = l.X+40, l.Y+40
	g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
	r := NewRenderer(480, 270)
	g.Draw(r)
	bx, by := -1, -1
	for _, h := range g.view.hits {
		if h.thing.Kind == world.Bench {
			bx, by = h.e.x, h.e.y-3
		}
	}
	press(g, r, bx, by, 45, Input{}) // three quarters of a second
	idle(g, r, bx, by, 6*60)
	if !g.Player.Sitting {
		t.Error("a slow click on a bench should still sit")
	}

	g2, r2 := pointerGame(t)
	wx, wy, _ := g2.pick(240-90, 135)
	press(g2, r2, 240-90, 135, 20, Input{})
	idle(g2, r2, 240-90, 135, 6*60)
	if d := math.Hypot(g2.Player.X-wx, g2.Player.Y-wy); d > arrive+1 {
		t.Errorf("slow ground click stopped %.0f px short", d)
	}
}

// TestParkedCursorSaysNothing: a cursor resting on the walker fades, and so do the outline and the card.
func TestParkedCursorSaysNothing(t *testing.T) {
	g, r := pointerGame(t)
	idle(g, r, 240, 128, 10)
	if g.Prompt() == "" {
		t.Fatal("hovering the walker should offer to sit")
	}
	idle(g, r, 240, 128, cursorRest+10)
	if pr := g.Prompt(); pr != "" || g.ptr.hovering {
		t.Errorf("parked cursor still prompts %q", pr)
	}
}

// TestClickWalkerByDockSits: beside a boat, clicking the walker sits; it doesn't board.
func TestClickWalkerByDockSits(t *testing.T) {
	g, _, _ := dockGame(t)
	r := NewRenderer(480, 270)
	g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
	g.Draw(r)
	var wx, wy int
	for _, h := range g.view.hits {
		if h.walker {
			wx, wy = h.e.x, h.e.y-6
		}
	}
	press(g, r, wx, wy, 1, Input{})
	if g.Player.Rowing || !g.Player.Sitting {
		t.Errorf("rowing %v sitting %v", g.Player.Rowing, g.Player.Sitting)
	}
}
