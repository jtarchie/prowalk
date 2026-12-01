// Command prowalk is an endless, calm walk through procedurally generated land.
package main

import (
	"flag"
	"fmt"
	"image/color"
	"log"
	"os"
	"runtime/pprof"
	"slices"
	"time"

	"github.com/hajimehoshi/ebiten/v2"
	"github.com/hajimehoshi/ebiten/v2/audio"
	"github.com/hajimehoshi/ebiten/v2/ebitenutil"
	"github.com/hajimehoshi/ebiten/v2/inpututil"

	"prowalk/game"
	"prowalk/sound"
)

const W, H = 480, 270

type app struct {
	g         *game.Game
	r         *game.Renderer
	img       *ebiten.Image
	frames    int
	maxFrames int
	hud       bool
	work      []time.Duration
	upd       time.Duration // per-frame update+draw cost, for the smoke-test report
	synth     *sound.Synth
}

func pressed(keys ...ebiten.Key) bool {
	for _, k := range keys {
		if ebiten.IsKeyPressed(k) {
			return true
		}
	}
	return false
}

func (a *app) Update() error {
	if a.maxFrames > 0 && a.frames >= a.maxFrames {
		slices.Sort(a.work)
		fmt.Printf("tps %.1f fps %.1f  work p50 %v p99 %v max %v  sync bakes %d\n", ebiten.ActualTPS(), ebiten.ActualFPS(),
			a.work[len(a.work)/2], a.work[len(a.work)*99/100], a.work[len(a.work)-1], a.g.Chunks.SyncBakes)
		return ebiten.Termination
	}
	a.frames++
	var in game.Input
	if pressed(ebiten.KeyArrowLeft, ebiten.KeyA) {
		in.DX--
	}
	if pressed(ebiten.KeyArrowRight, ebiten.KeyD) {
		in.DX++
	}
	if pressed(ebiten.KeyArrowUp, ebiten.KeyW) {
		in.DY--
	}
	if pressed(ebiten.KeyArrowDown, ebiten.KeyS) {
		in.DY++
	}
	in.Run = pressed(ebiten.KeyShiftLeft, ebiten.KeyShiftRight)
	in.ToggleWander = inpututil.IsKeyJustPressed(ebiten.KeySpace)
	in.CycleTime = inpututil.IsKeyJustPressed(ebiten.KeyT)
	in.NextWeather = inpututil.IsKeyJustPressed(ebiten.KeyN)
	in.Sit = inpututil.IsKeyJustPressed(ebiten.KeyE)
	if inpututil.IsKeyJustPressed(ebiten.KeyM) {
		a.synth.Muted = !a.synth.Muted // ponytail: unsynchronised bool; a missed toggle frame is harmless
	}
	if inpututil.IsKeyJustPressed(ebiten.KeyH) {
		a.hud = !a.hud
	}
	if inpututil.IsKeyJustPressed(ebiten.KeyF) {
		ebiten.SetFullscreen(!ebiten.IsFullscreen())
	}
	t0 := time.Now()
	a.g.Update(in)
	a.upd = time.Since(t0)
	a.synth.Set(a.g.Audio())
	for _, st := range a.g.Steps {
		a.synth.Step(st)
	}
	return nil
}

var letterbox = color.RGBA{0x2e, 0x26, 0x32, 0xff}

func (a *app) Draw(screen *ebiten.Image) {
	t0 := time.Now()
	a.g.Draw(a.r)
	if a.maxFrames > 0 {
		w := a.upd + time.Since(t0)
		a.work = append(a.work, w)
	}
	a.img.WritePixels(a.r.Img.Pix)
	screen.Fill(letterbox)
	sw, sh := screen.Bounds().Dx(), screen.Bounds().Dy()
	// whole-number scale only, so every art pixel stays the same size
	k := max(1, min(sw/W, sh/H))
	op := &ebiten.DrawImageOptions{}
	op.GeoM.Scale(float64(k), float64(k))
	op.GeoM.Translate(float64((sw-W*k)/2), float64((sh-H*k)/2))
	screen.DrawImage(a.img, op)
	switch {
	case a.hud:
		ebitenutil.DebugPrintAt(screen, a.g.Status(), 12, 10)
	case a.frames < 8*60:
		ebitenutil.DebugPrintAt(screen, "WASD/arrows walk · shift faster · space wander · E sit · M mute · T time · N weather · H info · F fullscreen", 12, 10)
	}
}

func (a *app) Layout(ow, oh int) (int, int) {
	s := ebiten.Monitor().DeviceScaleFactor()
	return int(float64(ow) * s), int(float64(oh) * s)
}

func main() {
	seed := flag.Uint64("seed", 0, "world seed (0 picks one at random)")
	frames := flag.Int("frames", 0, "quit after this many frames (for smoke tests)")
	prof := flag.String("cpuprofile", "", "write a CPU profile here")
	flag.Parse()
	if *prof != "" {
		f, err := os.Create(*prof)
		if err != nil {
			log.Fatal(err)
		}
		pprof.StartCPUProfile(f)
		defer pprof.StopCPUProfile()
	}
	if *seed == 0 {
		*seed = uint64(time.Now().UnixNano()%1_000_000) + 1
	}
	fmt.Printf("prowalk seed %d\n", *seed)

	a := &app{g: game.New(*seed), r: game.NewRenderer(W, H), img: ebiten.NewImage(W, H), maxFrames: *frames}
	a.synth = sound.New(*seed)
	pl, err := audio.NewContext(sound.Rate).NewPlayerF32(a.synth)
	if err != nil {
		log.Fatal(err)
	}
	pl.SetBufferSize(100 * time.Millisecond)
	pl.Play()
	ebiten.SetWindowTitle("prowalk")
	ebiten.SetWindowSize(W*3, H*3)
	ebiten.SetWindowResizingMode(ebiten.WindowResizingModeEnabled)
	if err := ebiten.RunGame(a); err != nil {
		log.Print(err)
	}
}
