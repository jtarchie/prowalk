// Command prowalk is an endless, calm walk through procedurally generated land.
package main

import (
	"flag"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"log"
	"os"
	"runtime/pprof"
	"slices"
	"strings"
	"time"

	"github.com/hajimehoshi/ebiten/v2"
	"github.com/hajimehoshi/ebiten/v2/audio"
	"github.com/hajimehoshi/ebiten/v2/inpututil"
	"github.com/hajimehoshi/ebiten/v2/text/v2"
	"github.com/hajimehoshi/ebiten/v2/vector"
	"golang.org/x/image/font/basicfont"

	"prowalk/game"
	"prowalk/sound"
)

const W, H = 480, 270

// version is stamped at build time (-ldflags "-X main.version=v1.2.3"), so a shipped build can say what it is.
var version = "dev"

type app struct {
	g          *game.Game
	r          *game.Renderer
	img        *ebiten.Image
	frames     int
	maxFrames  int
	hud        bool
	work       []time.Duration
	upd        time.Duration // per-frame update+draw cost, for the smoke-test report
	synth      *sound.Synth
	rw         *game.Renderer // the wide view, made at whatever size the window needs
	imgw       *ebiten.Image
	cur, prev  *ebiten.Image // last composed screens, kept for the zoom dissolve
	wide       bool
	fade       int
	shot       string
	savePath   string
	mouse      bool   // C turns mouse and touch play on and off
	toast      string // a brief card after a toggle
	toastT     int
	fit        image.Point // where the frame sits in the window, and its scale, from the last Draw
	fitK       int
	fitSize    image.Point
	touch      bool          // the last pointer was a finger
	baseK      int           // whole-number scale of the normal view, from the last Draw
	ui         *ebiten.Image // the cards, drawn at the normal view's scale
	cursor     *ebiten.Image
	hintT      int // frames the controls card has left; any input cuts it short
	lastCursor image.Point
}

// save keeps the walk for next time; a failed save is reported but never stops the game.
func (a *app) save() {
	if a.savePath == "" {
		return
	}
	if err := game.WriteSave(a.savePath, a.g.Snapshot()); err != nil {
		log.Print("could not save the walk: ", err)
	}
}

const fadeFrames = 45

const hintFrames = 12 * 60 // a fresh walk; a resumed one gets a short reminder

var hint = []string{
	"WASD walk   shift hurry   space wander",
	"E sit, row, invite   click go   hold steer",
	"T time  N weather  M sound  H info",
	"F fullscreen   C mouse on/off",
}

var (
	face  = text.NewGoXFace(basicfont.Face7x13)
	ink   = color.NRGBA{0xfa, 0xec, 0xcc, 0xff}
	panel = color.NRGBA{0x2e, 0x26, 0x32, 0xc8}
)

// card is a soft plum panel of cream text; bottom centres it above the lower edge, otherwise it sits top-left.
func card(dst *ebiten.Image, lines []string, margin int, bottom bool, alpha float32) {
	w := 0
	for _, l := range lines {
		w = max(w, len(l)*7)
	}
	w, h := w+12, len(lines)*14+6
	x, y := margin, margin
	if bottom {
		x, y = (dst.Bounds().Dx()-w)/2, dst.Bounds().Dy()-h-margin
	}
	bg := panel
	bg.A = uint8(float32(bg.A) * alpha)
	vector.FillRect(dst, float32(x), float32(y), float32(w), float32(h), bg, false)
	op := &text.DrawOptions{}
	op.GeoM.Translate(float64(x+6), float64(y+3))
	op.LineSpacing = 14
	op.ColorScale.ScaleWithColor(ink)
	op.ColorScale.ScaleAlpha(alpha)
	text.Draw(dst, strings.Join(lines, "\n"), face, op)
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
	if ebiten.IsWindowBeingClosed() {
		return ebiten.Termination // main saves on the way out
	}
	if a.frames%(60*60) == 0 && a.frames > 0 {
		a.save() // every minute too, in case of a crash
	}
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
	if inpututil.IsKeyJustPressed(ebiten.KeyC) {
		a.mouse = !a.mouse
		a.toast, a.toastT = map[bool]string{true: "mouse on", false: "mouse off"}[a.mouse], 2*60
	}
	a.pointer(&in)
	if a.hintT > 0 {
		a.hintT--
		if a.frames > 60 && (in.DX != 0 || in.DY != 0 || in.Sit || in.ToggleWander || in.Down) {
			a.hintT = min(a.hintT, 60) // got it: fade out
		}
	}
	t0 := time.Now()
	a.g.Update(in)
	a.upd = time.Since(t0)
	if a.g.Wide != a.wide && a.cur != nil {
		a.wide = a.g.Wide
		if a.baseK >= 3 { // below 3x the wide view isn't drawn, so there is nothing to dissolve between
			a.prev, a.cur = a.cur, a.prev // prev now holds the last frame at the old zoom
			a.fade = fadeFrames
		}
	}
	a.synth.Set(a.g.Audio())
	for _, st := range a.g.Steps {
		a.synth.Step(st)
	}
	return nil
}

// pointer reads the mouse, or the first touch, in frame pixels; outside the frame or with mouse play off it is absent.
func (a *app) pointer(in *game.Input) {
	if a.toastT > 0 {
		a.toastT--
	}
	mode := ebiten.CursorModeVisible
	defer func() {
		if ebiten.CursorMode() != mode {
			ebiten.SetCursorMode(mode)
		}
	}()
	if !a.mouse || a.fitK == 0 {
		return
	}
	x, y := ebiten.CursorPosition()
	down := ebiten.IsMouseButtonPressed(ebiten.MouseButtonLeft)
	moved := image.Pt(x, y) != a.lastCursor
	a.lastCursor = image.Pt(x, y)
	if ids := ebiten.AppendTouchIDs(nil); len(ids) > 0 {
		x, y = ebiten.TouchPosition(ids[0])
		down, a.touch = true, true
	} else if a.touch && !moved {
		return // a finger lifted: no hover, and no cursor left behind where it was
	} else {
		a.touch = false
	}
	px, py := (x-a.fit.X)/a.fitK, (y-a.fit.Y)/a.fitK
	if x < a.fit.X || y < a.fit.Y || px >= a.fitSize.X || py >= a.fitSize.Y {
		return // over the letterbox
	}
	mode = ebiten.CursorModeHidden // the game draws its own pixel cursor
	in.Pointer, in.PX, in.PY, in.Down = true, px, py, down
}

var letterbox = color.RGBA{0x2e, 0x26, 0x32, 0xff}

func (a *app) Draw(screen *ebiten.Image) {
	sw, sh := screen.Bounds().Dx(), screen.Bounds().Dy()
	// whole-number scale only, so every art pixel stays the same size
	k := max(1, min(sw/W, sh/H))
	a.baseK = k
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
	// cards go on their own layer at the normal view's scale, so their text keeps its size when the view widens
	if a.ui == nil {
		a.ui = ebiten.NewImage(W, H)
		a.cursor = ebiten.NewImageFromImage(game.CursorImage())
	}
	a.ui.Clear()
	switch {
	case a.hud:
		card(a.ui, strings.Split(a.g.Status(), "\n"), 6, false, 1)
	case a.hintT > 0:
		card(a.ui, hint, 6, false, min(1, float32(a.hintT)/60))
	}
	if a.toastT > 0 {
		card(a.ui, []string{a.toast}, 8, true, min(1, float32(a.toastT)/30))
	} else if n := a.g.Note(); n != "" {
		card(a.ui, []string{n}, 8, true, 1)
	} else if pr := a.g.Prompt(); pr != "" {
		alpha := float32(1)
		if a.g.Wandering {
			alpha = 0.55 // still says what E would do here, without shouting at someone just watching
		}
		card(a.ui, []string{pr}, 8, true, alpha)
	}
	if a.shot != "" && a.frames == a.maxFrames && !a.wide {
		shot := ebiten.NewImage(W, H)
		shot.DrawImage(img, nil)
		shot.DrawImage(a.ui, nil)
		saveShot(shot, a.shot)
	}
	if a.cur == nil || a.cur.Bounds().Dx() != sw || a.cur.Bounds().Dy() != sh {
		a.cur, a.prev, a.fade = ebiten.NewImage(sw, sh), ebiten.NewImage(sw, sh), 0
	}
	a.cur.Fill(letterbox)
	iw, ih := img.Bounds().Dx(), img.Bounds().Dy()
	op := &ebiten.DrawImageOptions{}
	op.GeoM.Scale(float64(k), float64(k))
	op.GeoM.Translate(float64((sw-iw*k)/2), float64((sh-ih*k)/2))
	a.fit, a.fitK, a.fitSize = image.Pt((sw-iw*k)/2, (sh-ih*k)/2), k, image.Pt(iw, ih)
	a.cur.DrawImage(img, op)
	bk := a.baseK
	ui := &ebiten.DrawImageOptions{}
	ui.GeoM.Scale(float64(bk), float64(bk))
	ui.GeoM.Translate(float64((sw-W*bk)/2), float64((sh-H*bk)/2))
	a.cur.DrawImage(a.ui, ui)
	screen.DrawImage(a.cur, nil)
	if a.fade > 0 {
		f := &ebiten.DrawImageOptions{}
		f.ColorScale.ScaleAlpha(float32(a.fade) / fadeFrames)
		screen.DrawImage(a.prev, f)
		a.fade--
	}
	// the cursor last of all, above the cards and the dissolve, at the normal view's pixel size
	if x, y, show := a.g.Cursor(); show && a.mouse {
		c := &ebiten.DrawImageOptions{}
		c.GeoM.Scale(float64(bk), float64(bk))
		c.GeoM.Translate(float64(a.fit.X+x*a.fitK), float64(a.fit.Y+y*a.fitK))
		screen.DrawImage(a.cursor, c)
	}
}

func (a *app) Layout(ow, oh int) (int, int) {
	s := ebiten.Monitor().DeviceScaleFactor()
	return int(float64(ow) * s), int(float64(oh) * s)
}

func saveShot(img *ebiten.Image, path string) {
	b := img.Bounds()
	rgba := image.NewRGBA(b)
	img.ReadPixels(rgba.Pix)
	f, err := os.Create(path)
	if err != nil {
		log.Print(err)
		return
	}
	defer f.Close()
	png.Encode(f, rgba)
}

func main() {
	seed := flag.Uint64("seed", 0, "world seed (0 resumes the last walk, or picks one at random)")
	fresh := flag.Bool("new", false, "start a fresh walk instead of resuming the last one")
	showVersion := flag.Bool("version", false, "print the version and exit")
	frames := flag.Int("frames", 0, "quit after this many frames (for smoke tests)")
	shot := flag.String("shot", "", "with -frames, save the last game frame (with cards) to this PNG")
	prof := flag.String("cpuprofile", "", "write a CPU profile here")
	flag.Parse()
	if *showVersion {
		fmt.Println(version)
		return
	}
	if *prof != "" {
		f, err := os.Create(*prof)
		if err != nil {
			log.Fatal(err)
		}
		pprof.StartCPUProfile(f)
		defer pprof.StopCPUProfile()
	}
	// smoke tests never touch the save; an explicit seed or -new starts fresh, otherwise pick up where we left off
	savePath := ""
	if *frames == 0 {
		if p, err := game.SavePath(); err == nil {
			savePath = p
		} else {
			log.Print("no save location: ", err)
		}
	}
	var g *game.Game
	resumed := false
	s, saved := game.ReadSave(savePath)
	switch {
	case saved && !*fresh && (*seed == 0 || *seed == s.Seed):
		g, *seed = game.Resume(s), s.Seed
		resumed = true
		fmt.Printf("prowalk seed %d, resuming at %.0f, %.0f\n", s.Seed, s.X, s.Y)
	case saved && !*fresh:
		// trying another seed shouldn't cost the walk you were on: only -new replaces a save
		fmt.Printf("prowalk seed %d (not saved; your walk on seed %d is kept, -new replaces it)\n", *seed, s.Seed)
		savePath = ""
		g = game.New(*seed)
	default:
		if *seed == 0 {
			*seed = uint64(time.Now().UnixNano()%1_000_000) + 1
		}
		g = game.New(*seed)
		fmt.Printf("prowalk seed %d\n", *seed)
	}

	a := &app{g: g, r: game.NewRenderer(W, H), img: ebiten.NewImage(W, H), maxFrames: *frames, shot: *shot, savePath: savePath, mouse: true, hintT: hintFrames}
	if resumed {
		a.hintT = 5 * 60
	}
	a.synth = sound.New(*seed)
	g.Warm(W*2, H*2) // bake the first view (wide enough for the zoomed-out one) before the window shows it
	pl, err := audio.NewContext(sound.Rate).NewPlayerF32(a.synth)
	if err != nil {
		log.Fatal(err)
	}
	pl.SetBufferSize(100 * time.Millisecond)
	pl.Play()
	ebiten.SetWindowTitle("prowalk")
	ebiten.SetWindowSize(W*3, H*3)
	ebiten.SetWindowResizingMode(ebiten.WindowResizingModeEnabled)
	ebiten.SetWindowClosingHandled(true)
	if err := ebiten.RunGame(a); err != nil {
		log.Print(err)
	}
	a.save()
}
