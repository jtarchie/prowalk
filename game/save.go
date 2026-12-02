package game

import (
	"encoding/json"
	"math"
	"os"
	"path/filepath"

	"prowalk/world"
)

// Save is everything needed to pick the walk up again; the world itself is a pure function of the seed.
type Save struct {
	Seed    uint64  `json:"seed"`
	X       float64 `json:"x"`
	Y       float64 `json:"y"`
	Day     float64 `json:"day"`
	Weather int     `json:"weather"`
	Boat    *Kept   `json:"boat,omitempty"` // a boat we took, so a walk that ended on an island can row home
	Dog     *Kept   `json:"dog,omitempty"`  // the dog walking with us
}

// Kept is something travelling with the walk: where its home is, where it is now, and how long it has been out.
type Kept struct {
	HomeX, HomeY int
	HomeVar      uint64
	X, Y         float64
	T            int
}

// Snapshot records where the walk is; out on the water it records the nearest dry ground, so a resume never starts in a lake.
func (g *Game) Snapshot() Save {
	x, y := g.Player.X, g.Player.Y
	if g.World.Depth(x, y) > 0 {
		x, y = g.nearestDry(x, y)
	}
	s := Save{Seed: g.World.Seed, X: x, Y: y, Day: g.Sky.Day, Weather: g.Sky.Target}
	if b := g.boat; b != nil {
		s.Boat = &Kept{HomeX: b.home.WX, HomeY: b.home.WY, HomeVar: b.home.Var, X: b.X, Y: b.Y}
	}
	if d := g.dog; d != nil && !d.homeward {
		s.Dog = &Kept{HomeX: d.home.WX, HomeY: d.home.WY, HomeVar: d.home.Var, T: d.t}
	}
	return s
}

func (g *Game) nearestDry(x0, y0 float64) (float64, float64) {
	for r := 4.0; r < 4000; r += 4 {
		for a := 0.0; a < 2*math.Pi; a += 4 / r {
			if x, y := x0+r*math.Cos(a), y0+r*math.Sin(a); g.World.Depth(x, y) < 0 {
				return x, y
			}
		}
	}
	return x0, y0
}

// Resume starts a game from a save.
func Resume(s Save) *Game {
	g := New(s.Seed)
	g.Player.X, g.Player.Y = s.X, s.Y
	g.camX, g.camY = s.X, s.Y
	g.camZ = g.World.Surface(s.X, s.Y)
	g.Sky.Day = s.Day
	if s.Weather >= 0 && s.Weather < len(weathers) {
		g.Sky.Target, g.Sky.Now = s.Weather, weathers[s.Weather]
	}
	if b := s.Boat; b != nil {
		g.boat = &Boat{home: world.Thing{Kind: world.Boat, WX: b.HomeX, WY: b.HomeY, Var: b.HomeVar}, X: b.X, Y: b.Y}
	}
	if g.boat == nil && g.stranded() {
		// an island with no boat (an older save, say): one is pulled up on the shore, so the walk can go on
		g.boat = &Boat{home: world.Thing{Kind: world.Boat, WX: int(s.X), WY: int(s.Y)}}
	}
	if b := g.boat; b != nil && math.Hypot(b.X-s.X, b.Y-s.Y) > boatReach-8 {
		b.X, b.Y = g.nearestWater(s.X, s.Y) // we stepped ashore from it, so it is beached beside us
	}
	if d := s.Dog; d != nil {
		g.adopt(world.Thing{Kind: world.Dog, WX: d.HomeX, WY: d.HomeY, Var: d.HomeVar})
		g.dog.X, g.dog.Y, g.dog.t = s.X-20, s.Y+4, d.T
	}
	return g
}

// stranded reports a walker with no way to walk or wade far in any direction.
func (g *Game) stranded() bool {
	p := &g.Player
	for a := 0.0; a < 2*math.Pi; a += math.Pi / 4 {
		if planDetour(g.World, p.X, p.Y, math.Cos(a), math.Sin(a), stepDeep) != nil {
			return false
		}
	}
	return true
}

// nearestWater is the closest spot a boat floats to (x,y), for beaching it beside the walker.
func (g *Game) nearestWater(x0, y0 float64) (float64, float64) {
	for r := 4.0; r < 400; r += 2 {
		for a := 0.0; a < 2*math.Pi; a += 2 / r {
			if x, y := x0+r*math.Cos(a), y0+r*math.Sin(a); g.World.Depth(x, y) > shoreDepth+0.3 {
				return x, y
			}
		}
	}
	return x0, y0
}

// SavePath is where the walk is kept between runs.
func SavePath() (string, error) {
	dir, err := os.UserConfigDir()
	if err != nil {
		return "", err
	}
	return filepath.Join(dir, "prowalk", "save.json"), nil
}

// WriteSave writes atomically (temp file then rename), so a crash mid-write never loses the last good save.
func WriteSave(path string, s Save) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	b, err := json.Marshal(s)
	if err != nil {
		return err
	}
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, b, 0o644); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}

// ReadSave loads a save; a missing or unreadable file just means a fresh walk.
func ReadSave(path string) (Save, bool) {
	b, err := os.ReadFile(path)
	if err != nil {
		return Save{}, false
	}
	var s Save
	if json.Unmarshal(b, &s) != nil || s.Seed == 0 {
		return Save{}, false
	}
	return s, true
}
