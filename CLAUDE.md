# prowalk

A calm, endless 2.5D pixel-art walking game in C17. The game draws every pixel itself on the CPU; raylib only opens the
window, uploads the frame, and handles input and audio. Targets: desktop (macOS, Linux) and the browser via Emscripten,
where phones matter most. README.md has setup, controls and the full list of make targets.

## Commands

- `make check` is the gate before every commit: format check, clang-tidy, cppcheck, tests, tests under the address/leak
  sanitizers (`make asan`) and again under the thread sanitizer (`make tsan`).
  All warnings are errors. Run `make fmt` first.
- `make run` plays on the desktop. `build/prowalk -seed 7 -frames 600` is a smoke run that prints frame timings.
- `make serve` / `make serve-mt` build the browser game (single-threaded / threaded) and serve it at
  http://localhost:8642 with the cross-origin isolation headers threads need. Test UI changes there, in a desktop
  window and in phone emulation (390x844 upright and sideways), before calling them done.
- `make bench` times the drawing paths. Run it before and after anything that touches rendering.
- `build/shot SEED FRAMES out.png` (after `make shot`) screenshots with no window: useful for a before/after.

## Where things are

- `src/core.*`: shared runtime (Image, Color, Rand, `VEC(T)`, `Map`, `parallel_for`, `go_spawn`, `Chan`, `Mutex`).
  Use these; don't add parallel versions.
- `src/art_*`, `world_*`, `game_*`, `sound_*`: one area each, one public header per area (`art.h`, ...) and an
  `*_internal.h` for what its files share. All art is generated in code; there are no image assets.
- `src/app.*`: input, cards, menus, view scaling. It must not include raylib, so tests can drive it.
- `src/main.c`: the only raylib and Emscripten code (`EM_JS` blocks sit between `// clang-format off/on`).
- `web/shell.html`, `web/load.js`: the page around the browser build. `tools/`: server and site layout scripts.
- The walker, every animal and the rowboat are drawn from 3D models: `tools/models/<name>.sculta` is the shape and
  `<name>.json` its canvas, camera and poses. `python3 tools/sprites3d.py all` (or names; needs node and numpy, not part
  of the build) writes `src/art_<name>.c`, 32 turns per pose. Change the model and rerun it; never edit the grids. A
  new creature also needs a row in `turned[]` in `src/art_critters.c`.

## Conventions

- Names are mechanical (the game was ported from Go, which is where the casing comes from): function `art_Hash`, method `art_Ramp_Pick(self, ...)`,
  type `ArtSprite` (`World`, `Game` when the type already carries the area's name), constant `art_KGrass`.
  File-local functions are `static`; ones shared inside an area are declared in its internal header.
- C `int` for pixel and loop math; `int64_t`/`uint64_t` where values pass 2^31 or feed a hash. Signed overflow is
  undefined: cast to unsigned where wrapping is meant. Float-to-int goes through `f2i` / `f2u8` when it may be out
  of range.
- Comments are one line and say why, never what. No multi-line comment blocks.
- Prefer libm and plain C over clever hand-rolled math; let the compiler optimise.
- Smallest change that works: no speculative abstractions, no new dependencies. Mark a deliberate shortcut with
  `// ponytail: <what was skipped and when to fix it>`.
- The web build is single-threaded unless built with `WEB_THREADS=1`; code must work both ways (`parallel_for` runs
  serially without threads, and `go_spawn` must not be reached).

## Tests

- `tests/<area>_test.c`, each its own program using `tests/test.h` (`CHECK`, `RUN`, `TEST_END`, `near`). They drive
  the game headless: scripted walks, clicks, boats, the dog, saving. Add a test with any behaviour change.
- Nothing checks pictures. For a change to how something looks, take `build/shot` before and after and look at both.
- Smoke runs (`-frames`, `-shot`) never touch the saved walk and never show the browser's "tap to begin" card, so
  their output stays comparable.

## Working on it

- Changes to how the game looks or is laid out: show a mockup and get agreement before writing game code.
  Behaviour-only fixes can be proposed in words.
- Commit only when asked. Commit messages say what changed for the player and why.
- Report what was actually run and seen. If something was not tested (a real phone, Linux, sound), say so.
- The Linux branch of the Makefile has not been run yet; treat the first Linux build as unverified.
