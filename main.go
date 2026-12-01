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
	rw        *game.Renderer // the wide view, made at whatever size the window needs
	imgw      *ebiten.Image
	cur, prev *ebiten.Image // last composed screens, kept for the zoom dissolve
	wide      bool
	fade      int
}

const fadeFrames = 45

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
	if a.g.Wide != a.wide && a.cur != nil {
		a.wide = a.g.Wide
		a.prev, a.cur = a.cur, a.prev // prev now holds the last frame at the old zoom
		a.fade = fadeFrames
	}
	a.synth.Set(a.g.Audio())
	for _, st := range a.g.Steps {
		a.synth.Step(st)
	}
	return nil
}

var letterbox = color.RGBA{0x2e, 0x26, 0x32, 0xff}

func (a *app) Draw(screen *ebiten.Image) {
	sw, sh := screen.Bounds().Dx(), screen.Bounds().Dy()
	// whole-number scale only, so every art pixel stays the same size
	k := max(1, min(sw/W, sh/H))
	r, img := a.r, a.img
	if a.wide && k >= 3 {
		// one step coarser scale shows ~1.5x more land; below 3x that would cost too many pixels
		kw := k * 2 / 3
		ww, wh := W*k/kw, H*k/kw
		if a.rw == nil || a.rw.Img.Rect.Dx() != ww || a.rw.Img.Rect.Dy() != wh {
			a.rw, a.imgw = game.NewRenderer(ww, wh), ebiten.NewImage(ww, wh)
		}
		r, img, k = a.rw, a.imgw, kw
	}
	t0 := time.Now()
	a.g.Draw(r)
	if a.maxFrames > 0 {
		a.work = append(a.work, a.upd+time.Since(t0))
	}
	img.WritePixels(r.Img.Pix)
	if a.cur == nil || a.cur.Bounds().Dx() != sw || a.cur.Bounds().Dy() != sh {
		a.cur, a.prev, a.fade = ebiten.NewImage(sw, sh), ebiten.NewImage(sw, sh), 0
	}
	a.cur.Fill(letterbox)
	iw, ih := img.Bounds().Dx(), img.Bounds().Dy()
	op := &ebiten.DrawImageOptions{}
	op.GeoM.Scale(float64(k), float64(k))
	op.GeoM.Translate(float64((sw-iw*k)/2), float64((sh-ih*k)/2))
	a.cur.DrawImage(img, op)
	screen.DrawImage(a.cur, nil)
	if a.fade > 0 {
		f := &ebiten.DrawImageOptions{}
		f.ColorScale.ScaleAlpha(float32(a.fade) / fadeFrames)
		screen.DrawImage(a.prev, f)
		a.fade--
	}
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
