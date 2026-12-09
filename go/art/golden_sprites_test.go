package art

import (
	"bytes"
	"os"
	"path/filepath"
	"sort"
	"testing"

	"prowalk/internal/golden"
)

var goldenRamps = map[string]Ramp{"Grass": Grass, "GoldGrass": GoldGrass, "Leaf": Leaf, "Autumn": Autumn, "Pine": Pine}

// TestGoldenSprites dumps every generator over a spread of seeds and arguments; the C test replays the list it reads.
func TestGoldenSprites(t *testing.T) {
	dir := golden.Dir(t, "art")
	var w golden.Writer
	var pix bytes.Buffer
	emit := func(gen, arg string, seed uint64, a, b int, s *Sprite) {
		w.S(gen)
		w.S(arg)
		w.U(seed)
		w.I(int64(a))
		w.I(int64(b))
		bd := s.Img.Bounds()
		for _, v := range []int{bd.Dx(), bd.Dy(), s.AX, s.AY, s.ShadowRX, s.ShadowRY, s.ShadowOX} {
			w.I(int64(v))
		}
		for y := bd.Min.Y; y < bd.Max.Y; y++ {
			o := s.Img.PixOffset(bd.Min.X, y)
			pix.Write(s.Img.Pix[o : o+4*bd.Dx()])
		}
	}
	b2i := func(b bool) int {
		if b {
			return 1
		}
		return 0
	}
	seeds := []uint64{0, 1, 2, 3, 7, 42, 1234567, 0xdeadbeefcafe}
	for _, s := range seeds {
		for _, r := range []string{"Leaf", "Autumn"} {
			emit("Broadleaf", r, s, 0, 0, Broadleaf(s, goldenRamps[r]))
			emit("Bush", r, s, 0, 0, Bush(s, goldenRamps[r]))
		}
		for _, snowy := range []bool{false, true} {
			emit("Conifer", "-", s, b2i(snowy), 0, Conifer(s, snowy))
		}
		for _, size := range []int{3, 5, 8, 12} {
			for _, mossy := range []bool{false, true} {
				emit("Boulder", "-", s, size, b2i(mossy), Boulder(s, size, mossy))
			}
		}
		for _, r := range []string{"Grass", "GoldGrass"} {
			for sway := -1; sway <= 1; sway++ {
				emit("Tuft", r, s, sway, 0, Tuft(s, goldenRamps[r], sway))
			}
		}
		for sway := -2; sway <= 2; sway++ {
			emit("Reeds", "-", s, sway, 0, Reeds(s, sway))
		}
		for _, dir := range []int{0, 1, 2, 3} {
			emit("Dock", "-", s, dir, 0, Dock(s, dir))
		}
		one := map[string]func(uint64) *Sprite{
			"Flowers": Flowers, "LilyPad": LilyPad, "Mushrooms": Mushrooms, "Cactus": Cactus, "Stump": Stump,
			"StandingStone": StandingStone, "Tower": Tower, "Bench": Bench, "Shrine": Shrine, "Signpost": Signpost,
			"Cairn": Cairn, "HollowLog": HollowLog,
		}
		names := make([]string, 0, len(one))
		for n := range one {
			names = append(names, n)
		}
		sort.Strings(names)
		for _, n := range names {
			emit(n, "-", s, 0, 0, one[n](s))
		}
	}
	for _, s := range seeds[:3] {
		emit("GiantTree", "Leaf", s, 0, 0, GiantTree(s, Leaf))
		emit("SnowCapBroadleaf", "Leaf", s, 0, 0, SnowCap(Broadleaf(s, Leaf)))
		emit("SnowCapBoulder", "-", s, 0, 0, SnowCap(Boulder(s, 8, true)))
		emit("SnowCapStone", "-", s, 0, 0, SnowCap(StandingStone(s)))
	}
	for oar := -1; oar <= 1; oar++ {
		emit("Rowboat", "-", 0, oar, 0, Rowboat(oar))
	}
	for _, h := range []int{3, 4, 9, 13, 20} {
		emit("Ladder", "-", 0, h, 0, Ladder(h))
	}
	for f := -1; f <= 3; f++ {
		emit("Torch", "-", 0, f, 0, Torch(f))
		emit("Campfire", "-", 0, f, 0, Campfire(f))
	}
	for _, lit := range []bool{false, true} {
		emit("LanternPost", "-", 0, b2i(lit), 0, LanternPost(lit))
	}
	var keys []string
	for n, c := range creatures {
		for f := range c.frames {
			keys = append(keys, n+"/"+f)
		}
	}
	sort.Strings(keys)
	for _, k := range keys {
		i := bytes.IndexByte([]byte(k), '/')
		emit("Creature", k, 0, 0, 0, Creature(k[:i], k[i+1:]))
	}
	emit("Creature", "nobody/idle", 0, 0, 0, Creature("nobody", "idle"))
	emit("Creature", "duck/missing", 0, 0, 0, Creature("duck", "missing"))
	w.S("end")
	w.I(int64(len(keys)))
	w.Save(t, filepath.Join(dir, "sprites.txt"))
	if err := os.WriteFile(filepath.Join(dir, "sprites.rgba"), pix.Bytes(), 0o644); err != nil {
		t.Fatal(err)
	}
}
