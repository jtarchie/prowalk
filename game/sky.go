package game

import (
	"math"
	"math/rand/v2"

	"prowalk/art"
)

const (
	dayTicks  = 25 * 60 * 60 // a day lasts 25 real minutes, so light changes are felt, not watched
	fadeRate  = 1.0 / 1800   // weather cross-fades over roughly thirty seconds
	minHold   = 3 * 60 * 60
	extraHold = 5 * 60 * 60
)

type weather struct {
	Name                   string
	Cloud, Rain, Fog, Wind float64
	weight                 int
}

var weathers = []weather{
	{"clear", 0.25, 0, 0, 0.3, 3},
	{"breezy", 0.4, 0, 0, 0.8, 2},
	{"cloudy", 0.7, 0, 0.05, 0.5, 2},
	{"drizzle", 0.75, 0.35, 0.1, 0.4, 1},
	{"rain", 0.9, 0.8, 0.15, 0.6, 1},
	{"fog", 0.5, 0, 0.8, 0.15, 1},
}

// Sky owns time of day, weather and wind; everything eases so nothing ever snaps.
type Sky struct {
	Day          float64 // days elapsed; fraction is time of day
	Speed        float64
	Boost        float64 // extra speed while resting, eased by the game
	Now          weather // current blended values
	Target       int
	hold         int
	rng          *rand.Rand
	WindX, WindY float64 // accumulated drift for clouds
	WindDir      float64
	tick         float64
}

func NewSky(seed uint64) *Sky {
	s := &Sky{Day: 0.3, Speed: 1, Boost: 1, rng: rand.New(rand.NewPCG(seed, 77)), hold: minHold}
	s.Now = weathers[0]
	return s
}

func (s *Sky) Update() {
	s.tick++
	s.Day += s.Speed * s.Boost / dayTicks
	if s.hold--; s.hold <= 0 {
		s.Next()
	}
	t := weathers[s.Target]
	ease := func(a *float64, b float64) { *a += (b - *a) * fadeRate * math.Max(1, s.Speed*s.Boost/4) }
	ease(&s.Now.Cloud, t.Cloud)
	ease(&s.Now.Rain, t.Rain)
	ease(&s.Now.Fog, t.Fog)
	ease(&s.Now.Wind, t.Wind)
	s.WindDir = (art.Noise(55, s.tick/7200, 0) - 0.5) * 4
	w := s.Wind()
	s.WindX += math.Cos(s.WindDir) * w * 0.25
	s.WindY += math.Sin(s.WindDir) * w * 0.25
}

// Next never repeats the current weather, so pressing N always visibly changes the sky.
func (s *Sky) Next() {
	total := 0
	for _, w := range weathers {
		total += w.weight
	}
	r := s.rng.IntN(total)
	for i, w := range weathers {
		if r -= w.weight; r < 0 {
			if i == s.Target {
				i = (i + 1) % len(weathers)
			}
			s.Target = i
			break
		}
	}
	s.hold = minHold + s.rng.IntN(extraHold)
}

// Wind is the current strength with a slow gusting wobble.
func (s *Sky) Wind() float64 {
	return s.Now.Wind * (0.75 + 0.5*art.Noise(56, s.tick/240, 0))
}

func (s *Sky) TimeOfDay() float64 { return s.Day - math.Floor(s.Day) }

type key struct{ t, r, g, b float64 }

// light keyframes: night is ~20% of the day and tinted plum rather than blue so it stays warm; golden hour lingers
var lightKeys = []key{
	{0.00, 0.48, 0.44, 0.54},
	{0.10, 0.48, 0.44, 0.54},
	{0.16, 0.96, 0.68, 0.68}, // dawn, the same rose
	{0.24, 1.02, 0.94, 0.84},
	{0.32, 1.00, 1.00, 1.00},
	{0.62, 1.00, 1.00, 1.00},
	{0.68, 1.10, 0.90, 0.68},
	{0.78, 1.10, 0.80, 0.62},
	{0.845, 0.86, 0.58, 0.66}, // dusk leans rose-plum, not mud
	{0.88, 0.48, 0.44, 0.54},
	{1.00, 0.48, 0.44, 0.54},
}

// Light returns the ambient colour multiplier and how much of night it is (0–1).
func (s *Sky) Light() (r, g, b, night float64) {
	t := s.TimeOfDay()
	for i := 1; i < len(lightKeys); i++ {
		a, k := lightKeys[i-1], lightKeys[i]
		if t <= k.t {
			f := (t - a.t) / (k.t - a.t)
			r, g, b = a.r+(k.r-a.r)*f, a.g+(k.g-a.g)*f, a.b+(k.b-a.b)*f
			break
		}
	}
	night = math.Max(0, math.Min(1, (1-(r*0.3+g*0.59+b*0.11))/0.6))
	return
}

func (s *Sky) Clock() (int, int) {
	m := int(s.TimeOfDay() * 24 * 60)
	return m / 60, m % 60
}

// dawnFrost is how much overnight frost lies on cool ground: it settles after dusk and melts away by mid-morning.
func (g *Game) dawnFrost() float64 {
	t := g.Sky.TimeOfDay()
	switch {
	case t < 0.2:
		return 1
	case t < 0.32:
		return (0.32 - t) / 0.12
	case t > 0.9:
		return (t - 0.9) / 0.1
	}
	return 0
}
