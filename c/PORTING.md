# Porting the Go tree to C

`../go` is the reference implementation. The C port must reproduce its behaviour: the same world, sprites and frames, with the same logic. Port faithfully, function by function. Don't redesign, don't "improve", and don't drop branches. Use native libm math and natural C, not hand-copies of Go's math or of its FMA placement, so the compiler can optimise.

## Layout
- `src/core.h`/`core.c`: the shared runtime. Images (`Image` = `*image.RGBA`, `Color` = `color.RGBA`, `Point`, `Rect`), Go-exact `Rand` (math/rand/v2 PCG: `rand_pcg`, `rand_float64`, `rand_intn`), `VEC(T)` slices, `Map` (Go map), `parallel_for`, `go_spawn`, `Chan`, `Mutex`. Use these. Don't write your own.
- One `.c` per Go file, named `<pkg>_<file>.c`. For example, `go/art/trees.go` becomes `src/art_trees.c`.
- One public header per Go package: `src/art.h`, `src/world.h`, `src/sound.h`, `src/game.h`. Use an internal header, e.g. `src/art_internal.h`, for unexported things shared across that package's files.
- Tests go in `tests/<pkg>_test.c`, one binary each with its own `main()`. Use `tests/test.h` (`CHECK`, `RUN`, `TEST_END`, `golden_*`).

## Naming (mechanical, so separately ported packages link up)
- Exported func `p.F` becomes `p_F`, e.g. `art.Hash` → `art_Hash`.
- Method `(T) M` becomes `p_T_M(T *self, ...)`, e.g. `Ramp.Pick` → `art_Ramp_Pick`.
- Type `p.T` becomes `PT`, e.g. `art.Sprite` → `ArtSprite` and `world.Thing` → `WorldThing`. When `T` already starts with the package name, it stays as is: `world.World` → `World`, `game.Game` → `Game`.
- Constants, enum members and package vars become `p_X`, e.g. `art.KGrass` → `art_KGrass` and `art.Squash` → `art_Squash`.
- Unexported functions are `static` inside their file. If another file in the same package needs one, use `p_name` with the Go casing, e.g. `art_newSprite`, and declare it in the internal header.
- Multiple returns become out-params, or a small struct when that reads better.

## Semantics to get right
- Go `int` is 64-bit. Use C `int` for pixel and loop math. Use `int64_t` where values can pass 2^31, or where `uint64(int64(x))` feeds a hash.
- Go `uint64` arithmetic wraps, and so does C's `uint64_t`. Signed overflow is UB in C, so cast to unsigned first when the Go code relies on wrapping.
- `int(f)` becomes `(int)f`, or `f2i(f)` when `f` may be out of range. `uint8(f)` becomes `f2u8(f)`.
- Go `%` and `/` truncate exactly like C's. Go's `min`/`max` become `imin`/`imax` and `fmin2`/`fmax2`. `math.Floor`, `math.Sqrt` and friends become libm.
- Go's `for i := range n` is `for (int i = 0; i < n; i++)`.
- Go zero values: struct literals with omitted fields are zero, so use `(T){0}` or `calloc`.
- `map` iteration order is random in Go. If output depends on it, keep Go's semantics; otherwise iterate the C map in slot order.
- Package `init()` and package-level `var x = func(){...}()` become an explicit `p_init(void)`, which must be idempotent and called before use. Keep Go's file order for multiple inits: alphabetical by file name.
- Generated sprites are heap-allocated and owned by the caller (`art_Sprite_free`).

## Toolchain rules
- C17, built with `make` (zig cc). The build must pass the `Makefile`'s `WARN` set (`-Werror -Wconversion -Wshadow ...`). Make conversions explicit with casts.
- `make fmt` (clang-format) before you finish. Keep `make tidy` and `make cppcheck` clean for your files.
- Comments are a single line and say WHY, never WHAT; a hook rejects multi-line comment runs. Carry over the Go comments that explain why, collapsed to one line.
- `//` lines starting with `*` look like comments to that hook. Write `p[0] = ...` instead of `*p = ...` at the start of a line.

## Goldens (proving parity)
- Go side: add `go/<pkg>/golden_<topic>_test.go` with `func TestGolden<Topic>(t *testing.T)`, using `prowalk/internal/golden` (`golden.Dir`, `Writer.F/I/U/S`, `golden.RGBA`). These are internal tests, so they can reach unexported code.
- `make golden` (in `c/`) writes everything to `c/testdata/golden/`.
- C side: read the goldens and compare. Ints, kinds, positions and logic must match exactly. Floats must be within `near(a, b, 1e-9)`, or a looser bound commented with the reason.
- Images: report the differing pixel count and the max channel delta. Small, scattered float-rounding diffs pass under an explicit per-test bound (e.g. ≤0.5% of pixels, at most one ramp step). Structural diffs, such as a missing or moved sprite or a wrong region, are bugs: fix them, don't widen the bound.
