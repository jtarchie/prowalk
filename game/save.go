package game

import (
	"encoding/json"
	"math"
	"os"
	"path/filepath"
)

// Save is everything needed to pick the walk up again; the world itself is a pure function of the seed.
type Save struct {
	Seed    uint64  `json:"seed"`
	X       float64 `json:"x"`
	Y       float64 `json:"y"`
	Day     float64 `json:"day"`
	Weather int     `json:"weather"`
}

// Snapshot records where the walk is; out on the water it records the nearest dry ground, so a resume never starts in a lake.
func (g *Game) Snapshot() Save {
	x, y := g.Player.X, g.Player.Y
	if g.World.Depth(x, y) > 0 {
		x, y = g.nearestDry(x, y)
	}
	return Save{Seed: g.World.Seed, X: x, Y: y, Day: g.Sky.Day, Weather: g.Sky.Target}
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
	return g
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
