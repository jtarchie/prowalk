package game

import (
	"fmt"
	"math"
	"path/filepath"
	"strings"
	"testing"

	"prowalk/art"
	"prowalk/internal/golden"
	"prowalk/world"
)

// pin bakes Draw's whole prefetch ring up front: background bakes land on timing, and actors and seats read baked chunks.
func pin(g *Game, w, h int) {
	ox := int(math.Round(g.camX)) - w/2
	oy := int(math.Round(g.camY*art.Squash-g.camZ)) - h/2
	near := int(float64(oy+h+maxRise)/art.Squash) + 2
	cx0, cx1 := floorDiv(ox, CS), floorDiv(ox+w-1, CS)
	cy0, cy1 := floorDiv(int(float64(oy-maxRise)/art.Squash)-2, CS), floorDiv(near, CS)
	mx, my := 2+(w/2+CS-1)/CS, 2+(h*2/3+CS-1)/CS
	g.Chunks.Warm(cx0-mx, cx1+mx, cy0-my, cy1+my)
}

func pinDraw(g *Game, r *Renderer) {
	pin(g, r.Img.Rect.Dx(), r.Img.Rect.Dy())
	g.Draw(r)
}

// goldenInput is the scripted walk; c/tests/game_test.c mirrors it line for line.
func goldenInput(g *Game, i int) Input {
	switch {
	case i < 600:
		return Input{}
	case i < 900:
		return Input{DX: 1, DY: 0.3, Run: i >= 700 && i < 760}
	case i == 900:
		return Input{Sit: true}
	case i < 1100:
		return Input{}
	case i == 1100:
		return Input{Pointer: true, PX: 170, PY: 150, Down: true}
	case i < 1400:
		return Input{Pointer: true, PX: 170, PY: 150}
	case i < 1460:
		return Input{Pointer: true, PX: 400, PY: 135, Down: true}
	case i == 1460:
		return Input{ToggleWander: true}
	case i == 1600 || i == 1601 || i == 2401:
		return Input{CycleTime: true}
	case i >= 2151 && i < 2200 && g.Sky.Target != 4:
		return Input{NextWeather: true}
	case i > 2401:
		return Input{DX: -0.6, DY: 1}
	}
	return Input{}
}

// goldenShots are the ticks after which frames are dumped, and at which sizes.
var goldenShots = map[int][]int{599: {480}, 1099: {720}, 1399: {480}, 1459: {480}, 2150: {480, 720}, 2400: {480, 720}, 2799: {480}}

const goldenTicks = 2800

func flag(b bool) int64 {
	if b {
		return 1
	}
	return 0
}

// traceTick writes what the C port must agree on after each tick.
func traceTick(w *golden.Writer, g *Game, a [9]float64) {
	p := &g.Player
	w.I(int64(g.Tick))
	w.F(p.X)
	w.F(p.Y)
	w.F(p.Facing)
	w.F(p.pace)
	w.F(p.dist)
	w.I(int64(p.View))
	w.I(flag(p.Moving) | flag(p.Wading)<<1 | flag(p.Sitting)<<2 | flag(p.Rowing)<<3 | flag(p.Climbing)<<4 | flag(g.Wandering)<<5 | flag(g.Wide)<<6)
	w.F(g.Wander.Heading)
	w.F(g.Wander.Desire)
	w.F(g.camX)
	w.F(g.camY)
	w.F(g.camZ)
	w.F(g.Sky.Day)
	w.I(int64(g.Sky.Target))
	w.F(g.Sky.Now.Rain)
	w.F(g.Sky.Boost)
	w.I(int64(len(g.actors)))
	w.I(flag(g.flock != nil))
	if d := g.dog; d != nil {
		w.I(1)
		w.F(d.X)
		w.F(d.Y)
		w.I(flag(d.homeward) | flag(d.Swimming)<<1 | flag(d.sniffing)<<2)
	} else {
		w.I(0)
	}
	if b := g.boat; b != nil {
		w.I(1)
		w.F(b.X)
		w.F(b.Y)
	} else {
		w.I(0)
	}
	w.I(int64(len(g.Steps)))
	for _, s := range g.Steps {
		w.I(int64(s))
	}
	w.I(int64(len(g.prints)))
	w.F(g.wet)
	for _, v := range a {
		w.F(v)
	}
	if g.Tick%30 == 0 {
		w.S(strings.ReplaceAll(g.Status(), "\n", "|"))
		w.S(g.Note())
		w.S(g.Prompt())
	}
}

// TestGoldenGame plays a scripted walk per seed: wandering, keys, sitting, a click, a steer, night, rain.
func TestGoldenGame(t *testing.T) {
	dir := golden.Dir(t, "game")
	for _, seed := range []uint64{7, 42, 99} {
		g := New(seed)
		r := NewRenderer(480, 270)
		wide := NewRenderer(720, 405)
		var w golden.Writer
		x, y := g.Player.X, g.Player.Y
		w.F(x)
		w.F(y)
		for i := range goldenTicks {
			g.Update(goldenInput(g, i))
			s := g.Audio()
			traceTick(&w, g, [9]float64{s.Wind, s.Rain, s.Night, s.Water, s.Snow, s.WaterPan, s.Falls, s.FallsPan, s.Fire})
			if i%4 == 0 {
				pinDraw(g, r)
			}
			for _, sz := range goldenShots[i] {
				rr := r
				if sz == 720 {
					rr = wide
				}
				pinDraw(g, rr)
				golden.RGBA(t, filepath.Join(dir, fmt.Sprintf("walk-%d-%d-%d.rgba", seed, i, sz)), rr.Img)
			}
		}
		w.Save(t, filepath.Join(dir, fmt.Sprintf("trace-%d.txt", seed)))
	}
}

// TestGoldenShots replaces the PNG-dumping shot tests: TestShot's moods, the spawn views and the landmark views.
func TestGoldenShots(t *testing.T) {
	dir := golden.Dir(t, "game")
	for _, m := range []struct {
		name    string
		day     float64
		weather int
	}{{"day", 0.45, 1}, {"golden", 0.735, 0}, {"night", 0.95, 0}, {"rain", 0.5, 4}, {"fog", 0.35, 5}} {
		g := New(7)
		r := NewRenderer(480, 270)
		for i := range 900 {
			g.Update(Input{})
			if i%30 == 0 {
				pinDraw(g, r)
			}
		}
		g.Sky.Day, g.Sky.Target = m.day, m.weather
		g.Sky.Now = weathers[m.weather]
		pinDraw(g, r)
		golden.RGBA(t, filepath.Join(dir, "shot-"+m.name+".rgba"), r.Img)
	}
	for i, at := range []int{60, 60 * 40} {
		g := New(42)
		r := NewRenderer(480, 270)
		for k := range at {
			g.Update(Input{})
			if k%30 == 0 {
				pinDraw(g, r)
			}
		}
		g.Sky.Day = 0.45
		pinDraw(g, r)
		golden.RGBA(t, filepath.Join(dir, fmt.Sprintf("spawn-%d.rgba", i)), r.Img)
	}
	g := New(7)
	r := NewRenderer(480, 270)
	n := 0
	for cy := -3; cy <= 3 && n < 6; cy++ {
		for cx := -3; cx <= 3 && n < 6; cx++ {
			l := g.World.Landmark(cx, cy)
			if l.Kind == world.LNone {
				continue
			}
			g.Player.X, g.Player.Y = l.X+10, l.Y+40
			g.camX, g.camY, g.camZ = g.Player.X, g.Player.Y, g.World.Surface(g.Player.X, g.Player.Y)
			g.Wandering = false
			for range 3 {
				g.Update(Input{})
				pinDraw(g, r)
			}
			golden.RGBA(t, filepath.Join(dir, fmt.Sprintf("lm-%d.rgba", n)), r.Img)
			n++
		}
	}
}
