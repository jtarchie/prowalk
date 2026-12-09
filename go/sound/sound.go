// Package sound synthesises the whole soundscape from noise and sines, so there are no audio assets and it never repeats.
package sound

import (
	"encoding/binary"
	"math"
	"sync"
)

const Rate = 44100

// Params is the state of the world as the ear cares about it; all values 0..1.
type Params struct {
	Wind, Rain, Night, Water float64
	Snow                     float64 // falling snow: hushes everything a little
	WaterPan                 float64 // -1 water to the left … +1 to the right
	Falls, FallsPan          float64 // a waterfall's nearness and side
	Fire                     float64 // a lit torch's nearness
}

// Ground is what a footstep lands on.
type Ground uint8

const (
	Grass Ground = iota
	Path
	Sand
	Splash
	Oar
	Crunch // a boot in snow
)

type voiceKind uint8

const (
	vStep voiceKind = iota
	vDrop
	vBird
)

type voice struct {
	kind     voiceKind
	ground   Ground
	t, dur   float64 // seconds
	f0, f1   float64
	amp, pan float64
	notes    int
	gap      float64
	phase    float64
	lp       float64
	song     uint8   // bird: 0 chip, 1 trill, 2 whistle
	vib, vd  float64 // bird vibrato rate (Hz) and depth (fraction of pitch)
}

// Synth is an io.Reader of float32 stereo samples; Set and Step are safe to call from the game loop.
type Synth struct {
	mu       sync.Mutex
	want     Params
	queued   []Ground
	Muted    bool
	cur      Params
	rng      uint64
	t        float64
	wl, wr   float64 // wind filters
	wl2      float64
	rainLP   float64
	waterA   float64
	waterB   float64
	voices   []voice
	crickets [3]struct{ f, period, off float64 }
	foot     float64
	fallsLP  float64
}

func New(seed uint64) *Synth {
	s := &Synth{rng: seed | 1}
	for i := range s.crickets {
		s.crickets[i].f = 3200 + s.rand()*600
		s.crickets[i].period = 0.7 + s.rand()*0.6
		s.crickets[i].off = s.rand() * 2
	}
	return s
}

// bird picks one of three song shapes so the chorus has a few distinct voices rather than one random beeper.
func (s *Synth) bird() voice {
	f := 2000 + s.rand()*2200
	v := voice{kind: vBird, amp: 0.03 + 0.04*s.rand(), pan: s.rand(), f0: f}
	switch v.song = uint8(s.rand() * 3); v.song {
	case 0: // chip-chip-chip: quick falling notes
		v.dur, v.f1, v.notes, v.gap = 0.025+s.rand()*0.02, f*0.6, 3+int(s.rand()*6), 0.04+s.rand()*0.05
	case 1: // trill: one long warble
		v.dur, v.f1, v.notes, v.vib, v.vd = 0.4+s.rand()*0.5, f*(0.85+s.rand()*0.3), 1, 20+s.rand()*15, 0.08+s.rand()*0.07
	default: // whistle: a few slow sliding notes
		v.f0 = f * 0.6
		v.dur, v.f1, v.notes, v.gap, v.vib, v.vd = 0.12+s.rand()*0.15, v.f0*(0.8+s.rand()*0.5), 2+int(s.rand()*2), 0.08+s.rand()*0.1, 6, 0.02
	}
	return v
}

func boolF(b bool) float64 {
	if b {
		return 1
	}
	return 0
}

func (s *Synth) Set(p Params) { s.mu.Lock(); s.want = p; s.mu.Unlock() }

func (s *Synth) Step(g Ground) { s.mu.Lock(); s.queued = append(s.queued, g); s.mu.Unlock() }

func (s *Synth) rand() float64 {
	s.rng ^= s.rng << 13
	s.rng ^= s.rng >> 7
	s.rng ^= s.rng << 17
	return float64(s.rng>>11) / (1 << 53)
}

func (s *Synth) noise() float64 { return s.rand()*2 - 1 }

func (s *Synth) Read(buf []byte) (int, error) {
	s.mu.Lock()
	want, muted := s.want, s.Muted
	for _, g := range s.queued {
		dur := map[Ground]float64{Grass: 0.07, Path: 0.09, Sand: 0.08, Splash: 0.22, Oar: 0.45, Crunch: 0.13}[g]
		// feet alternate left and right, and no two land quite alike, so steps read as walking rather than a metronome
		s.foot = -s.foot + boolF(s.foot == 0)
		s.voices = append(s.voices, voice{kind: vStep, ground: g, dur: dur, amp: 0.5 + 0.3*s.rand(), pan: 0.5 + 0.12*s.foot, f0: 0.8 + 0.4*s.rand()})
	}
	s.queued = s.queued[:0]
	s.mu.Unlock()

	n := len(buf) / 8
	const dt = 1.0 / Rate
	for i := range n {
		// glide toward the game's values so weather changes swell instead of switching
		k := 0.00005
		s.cur.Wind += (want.Wind - s.cur.Wind) * k
		s.cur.Rain += (want.Rain - s.cur.Rain) * k
		s.cur.Night += (want.Night - s.cur.Night) * k
		s.cur.Water += (want.Water - s.cur.Water) * k
		s.cur.Snow += (want.Snow - s.cur.Snow) * k
		s.cur.WaterPan += (want.WaterPan - s.cur.WaterPan) * k
		s.cur.Falls += (want.Falls - s.cur.Falls) * k
		s.cur.FallsPan += (want.FallsPan - s.cur.FallsPan) * k
		s.cur.Fire += (want.Fire - s.cur.Fire) * k
		l, r := s.sample()
		s.t += dt
		if muted {
			l, r = 0, 0
		}
		binary.LittleEndian.PutUint32(buf[i*8:], math.Float32bits(float32(math.Tanh(l))))
		binary.LittleEndian.PutUint32(buf[i*8+4:], math.Float32bits(float32(math.Tanh(r))))
	}
	return n * 8, nil
}

func (s *Synth) sample() (float64, float64) {
	const dt = 1.0 / Rate
	c := s.cur
	var l, r float64

	// wind: low-passed noise whose brightness and loudness follow the wind in the world
	gust := 1.0 // the game's Wind already carries the gusts you see in the grass
	a := 0.004 + 0.02*gust*c.Wind
	s.wl += (s.noise() - s.wl) * a
	s.wr += (s.noise() - s.wr) * a
	s.wl2 += (s.wl - s.wl2) * a
	wamp := (0.3 + 1.6*c.Wind*gust) * 3
	l += s.wl2 * wamp
	r += (s.wr*0.6 + s.wl2*0.4) * wamp

	// rain: bright hiss plus scattered drops
	if c.Rain > 0.01 {
		n := s.noise()
		s.rainLP += (n - s.rainLP) * 0.3
		h := (n - s.rainLP) * 0.07 * c.Rain
		l, r = l+h, r+h*0.9
		if s.rand() < c.Rain*0.0015 {
			s.voices = append(s.voices, voice{kind: vDrop, dur: 0.004 + s.rand()*0.01, amp: 0.1 + 0.2*s.rand(), pan: s.rand()})
		}
	}

	// water: band-passed noise, its loudness bubbling on a few uneven wobbles
	if c.Water > 0.01 {
		n := s.noise()
		s.waterA += (n - s.waterA) * 0.12
		s.waterB += (s.waterA - s.waterB) * 0.03
		bp := s.waterA - s.waterB
		bub := math.Abs(math.Sin(s.t*5.3) + math.Sin(s.t*7.9+2) + math.Sin(s.t*3.1+4))
		w := bp * c.Water * (0.25 + 0.25*bub)
		l, r = l+w*(1-0.6*c.WaterPan), r+w*(1+0.6*c.WaterPan)
	}

	// birds sing by day when it's dry
	if c.Night < 0.4 && c.Rain < 0.3 && c.Snow < 0.3 && s.rand() < (1-c.Night)/(Rate*2.5) {
		s.voices = append(s.voices, s.bird())
	}

	// a waterfall: a steady bright rush, louder as you near, from its side
	if c.Falls > 0.01 {
		n := s.noise()
		s.fallsLP += (n - s.fallsLP) * 0.35
		f := (s.fallsLP*0.7 + (n-s.fallsLP)*0.3) * 0.35 * c.Falls
		l, r = l+f*(1-0.7*c.FallsPan), r+f*(1+0.7*c.FallsPan)
	}

	// a torch: soft pops and snaps, more of them the closer you stand
	if c.Fire > 0.01 && s.rand() < c.Fire*0.0004 {
		s.voices = append(s.voices, voice{kind: vDrop, dur: 0.002 + s.rand()*0.006, amp: 0.04 + 0.1*s.rand()*c.Fire, pan: s.rand()})
	}

	// an owl now and then in the dark
	if c.Night > 0.6 && c.Rain < 0.3 && s.rand() < 1/(Rate*30.0) {
		s.voices = append(s.voices, voice{kind: vBird, song: 3, dur: 0.38, f0: 390, f1: 340, notes: 2 + int(s.rand()*2), gap: 0.22, vib: 5, vd: 0.01, amp: 0.05, pan: s.rand()})
	}

	// a very quiet low drone underneath, a fifth that swells slowly, lower at night, for warmth
	root := 110 - 23*c.Night
	pad := (math.Sin(2*math.Pi*root*s.t) + 0.6*math.Sin(2*math.Pi*root*1.5*s.t)) * (0.012 + 0.006*math.Sin(s.t*0.13))
	l, r = l+pad, r+pad

	// crickets at night: short trains of pulses on a high carrier
	if c.Night > 0.05 {
		for _, k := range s.crickets {
			ph := math.Mod(s.t+k.off, k.period)
			if ph < 0.12 {
				pulse := math.Sin(math.Pi * math.Mod(ph*30, 1))
				v := math.Sin(2*math.Pi*k.f*s.t) * pulse * pulse * 0.05 * c.Night * (1 - c.Rain)
				l, r = l+v*(0.3+k.off/2), r+v*(1.3-k.off/2)
			}
		}
	}

	live := s.voices[:0]
	for _, v := range s.voices {
		x := 0.0
		if v.t >= 0 {
			e := v.t / v.dur
			switch v.kind {
			case vStep:
				env := math.Exp(-e*5) * math.Min(1, v.t*800)
				n := s.noise()
				switch v.ground {
				case Grass:
					v.lp += (n - v.lp) * v.f0 * 0.15
					x = v.lp * 0.7
				case Path:
					v.lp += (n - v.lp) * v.f0 * 0.5
					if s.rand() < 0.05 {
						v.lp += s.noise() * 2 // grit
					}
					x = v.lp * 0.25
				case Sand:
					v.lp += (n - v.lp) * v.f0 * 0.35
					x = (n - v.lp) * 0.3
				case Splash:
					v.lp += (n - v.lp) * (0.4 - 0.35*e)
					x = v.lp * 0.4
				case Crunch:
					// packed snow: soft body with a crackle of tiny grains
					v.lp += (n - v.lp) * v.f0 * 0.25
					if s.rand() < 0.15 {
						v.lp += s.noise() * 0.8
					}
					x = v.lp * 0.4
				case Oar:
					// a slow dip and pull: soft, low water swelling then fading
					v.lp += (n - v.lp) * (0.08 + 0.1*math.Sin(math.Pi*e))
					x = v.lp * 0.35
					env = math.Sin(math.Pi * e)
				}
				x *= env * v.amp * 1.75
			case vDrop:
				x = s.noise() * v.amp * (1 - e)
			case vBird:
				f := (v.f0 + (v.f1-v.f0)*e*e) * (1 + v.vd*math.Sin(2*math.Pi*v.vib*v.t))
				v.phase += 2 * math.Pi * f * dt
				env := math.Sin(math.Pi * e)
				if v.song == 0 {
					env = math.Min(1, e*10) * (1 - e) * (1 - e) // chips snap on and die away
				}
				// a touch of second harmonic so it sounds like a throat, not a test tone
				x = (math.Sin(v.phase) + 0.25*math.Sin(2*v.phase)) * env * v.amp
			}
		}
		v.t += dt
		if v.t >= v.dur {
			if v.kind != vBird || v.notes <= 1 {
				l, r = l+x*(1-v.pan), r+x*v.pan
				continue
			}
			v.notes--
			v.t = -v.gap // rest before the next note of the phrase
			if v.song == 2 {
				v.f0, v.f1 = v.f1*(0.9+0.25*s.rand()), v.f0
			}
		}
		l, r = l+x*(1-v.pan), r+x*v.pan
		live = append(live, v)
	}
	s.voices = live
	hush := 0.8 * (1 - 0.3*c.Snow)
	return l * hush, r * hush
}
