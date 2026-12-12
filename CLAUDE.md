# prowalk

A calm, endless 2.5D pixel-art walking game in C17. The game draws every pixel itself on the CPU; raylib only opens the
window, uploads the frame, and handles input and audio. Targets: desktop (macOS, Linux) and the browser via Emscripten,
where phones matter most. README.md has setup, controls and the full list of make targets.

## Commands

- While working, run `make test` (about a minute: it compiles with all warnings as errors and runs the tests), plus
  `make lualint` after touching a script. That is the loop; do not run the full gate after each change.
- `make check` is the gate, run once before a commit: format check, clang-tidy, cppcheck, the Lua linters, tests, tests
  under the address/leak sanitizers (`make asan`) and again under the thread sanitizer (`make tsan`). It takes about 17
  minutes, most of it the thread sanitizer. Run `make fmt` first.
- `make run` plays on the desktop. `build/prowalk -seed 7 -frames 600` is a smoke run that prints frame timings.
- `make serve` / `make serve-mt` build the browser game (single-threaded / threaded) and serve it at
  http://localhost:8642 with the cross-origin isolation headers threads need. Test UI changes there, in a desktop
  window and in phone emulation (390x844 upright and sideways), before calling them done.
- `make bench` times the drawing paths, with each part of a frame apart; `make bench-web` is the same as wasm under
  node. Run them before and after anything that touches rendering.
- `build/shot SEED FRAMES out.png` (after `make shot`) screenshots with no window: useful for a before/after.

## Where things are

- `src/core.*`: shared runtime (Image, Color, Rand, `VEC(T)`, `Map`, `parallel_for`, `go_spawn`, `Chan`, `Mutex`).
  Use these; don't add parallel versions.
- `src/art_*`, `world_*`, `game_*`, `sound_*`: one area each, one public header per area (`art.h`, ...) and an
  `*_internal.h` for what its files share. All art is generated in code; there are no image assets.
- `scripts/*.lua`: how the animals (`animals.lua`), the dog (`dog.lua`) and the idle walker (`wander.lua`) behave, in
  Lua, so people can change it without a compiler; `scripts/README.md` is written for them. All load into one Lua
  state, and the game makes one call a tick: `tick(world)` in `main.lua`, which runs `characters.<name>.tick` for each
  character present and hands back who failed. `src/game_script.c` hosts it: every bit of state stays in the C structs
  and is copied in and out each tick through one field table per struct (`dogFields`, ...), the dice and world queries
  stay in C, and a script error shows on the note card and leaves that character as it was. The scripts are compiled
  into every build (`build/gen/*_lua.h`); files in a `scripts` folder where the game starts override them and are
  reloaded when they change. To script another character: a field table, a slot in `gameTick`, a name in `main.lua`.
- The wanderer plans a tick ahead so it can share that one call: `wanderSettle` in `src/game_game.c` keeps the plan
  only if the walker is still where it was made from, else undoes it and plans again. The dog's trail and facing, the
  landmarks the wanderer has passed and every lifecycle (wake, adopt, drop) stay in C. `game_isAnimal` must stay pure
  C (bakers call it off the main thread).
- `make lualint` (part of `make check`) runs `luacheck` and `stylua --check` on the scripts; `make fmt` formats them.
- `src/app.*`: input, cards, menus, view scaling. It must not include raylib, so tests can drive it.
- `src/main.c`: the only raylib and Emscripten code (`EM_JS` blocks sit between `// clang-format off/on`).
- `web/shell.html`, `web/load.js`: the page around the browser build. `tools/`: server and site layout scripts.
- The walker, every animal, the rowboat, the seats (bench, hollow log), a signpost's boards, the fox den and the wreck
  are drawn from 3D models; `## 3D sprites` below says how. Other props are flat cut-outs on purpose: use a model only
  for something with a facing, and build anything else from separate flat things, which turn with the view for free.
- Rare places (`world_LRuin` onward in `world.h`) take a cairn's spot where the land suits them; `rarePlace` in
  `src/world_landmarks.c` picks. Ground they lay down (paving, a pool) is painted at bake by `placeFloor`.

## 3D sprites

- `tools/models/<name>.sculta` is the shape (a Sculta-Pipe script; the tool runs the pinned `sculta-3d` npm
  package); `<name>.json` is its canvas, camera and poses. `python3 tools/sprites3d.py all` (or names; needs node and numpy, not part of the build)
  rasterises each pose at 32 turns into letter grids in `src/art_<name>.c`. Change the model and rerun it; never edit
  the grids. A full rerun must leave `git diff src/art_*.c` empty.
- Model rules: units are sprite pixels, Z is up, the creature faces +X, z = 0 is the ground. Primitives are centred on
  the origin; `rot` is in degrees about the origin, so rotate before moving. Comments are `#`. Write `0 - x`, not `-x`.
  A name starting `_` is a helper and is not drawn. A part's name up to its first `_` picks its letter (`leg_fl`
  uses `leg`).
- The json: `cols`, `rows` and `below` (canvas rows under the ground line) size the sprite, and the tool stops if the
  model leaves it. `elev` is the camera's tilt: 8 for the walker, 25 for long four-legged animals, 15 to 20 for upright
  ones, 48.6 for anything lying flat on the ground or water. `detail` letters (eyes, noses) take one pixel each when
  enough of the part shows. A pose is a name, the model files to join, and the variables they read (leg angles, say).
- Colours are not in the model: each letter gets a ramp or a flat colour in `defineCreatures` in
  `src/art_critters.c`, and the same file's `turned[]` needs a row per model. `art_Turned(name, pose, turn)` returns
  the sprite; turn 0 faces the camera, 8 right, 16 away, 24 left.
- The camera turns in quarter turns (`g->yaw`). Anything drawn at a world spot goes through `game_Game_toView` (and
  depth tests compare view rows); taps come back through `game_Game_fromView`. At yaw 0 both are exact identities.
- An unturned view keeps its land from frame to frame (`land` in `src/game_render.c`): the last frame's ground is slid
  by the camera's move and only the uncovered edges, the water and any cell whose frost has turned are painted.
  `test_kept_land` holds it to a fresh painting, pixel for pixel; `GameRenderer.fresh` turns it off. Turned views
  paint all their land every frame.
- In the game a creature keeps a heading and eases its turn with `game_easeTurn`; don't flip sprites. A sprite that is
  anchored above its bottom edge (the rowboat) must be ordered by its near edge, as `boatNear` does, or the ground in
  front hides its lower half. Seats do it per facing with `nearRows`, since an end-on log reaches far past its middle.
- A signpost's boards point at real places: bake packs their turns into the post's `Var` (`world_World_SignVar`) and
  the renderer draws one `signarm` sprite per board. A model's canvas may be at most `ART_MAXROWS` (64) rows tall.
- Check a model by eye in the real renderer at turns 0, 8, 16 and 24 before wiring it in: head-on and tail-on views
  are where animals go thin. Each pose costs about 18 KB of wasm before compression.

## Conventions

- Names are mechanical (the game was ported from Go, which is where the casing comes from): function `art_Hash`, method `art_Ramp_Pick(self, ...)`,
  type `ArtSprite` (`World`, `Game` when the type already carries the area's name), constant `art_KGrass`.
  File-local functions are `static`; ones shared inside an area are declared in its internal header.
- C `int` for pixel and loop math; `int64_t`/`uint64_t` where values pass 2^31 or feed a hash. Signed overflow is
  undefined: cast to unsigned where wrapping is meant. Float-to-int goes through `f2i` / `f2u8` when it may be out
  of range.
- Comments are one line and say why, never what. No multi-line comment blocks.
- Prefer libm and plain C over clever hand-rolled math; let the compiler optimise.
- Smallest change that works: no speculative abstractions, no new dependencies (Lua, in `vendor/lua`, is the one
  agreed exception: core plus the base, math, string and table libraries only). Mark a deliberate shortcut with
  `// ponytail: <what was skipped and when to fix it>`.
- The web build is single-threaded unless built with `WEB_THREADS=1`; code must work both ways (`parallel_for` runs
  serially without threads, and `go_spawn` must not be reached).

## Tests

- Tests run the real scripts from the repository's top folder. To prove a script port or a change to the host, print a
  running hash of every character's state from a wasm build before and after, over 100,000 ticks or more, and compare:
  there the two match bit for bit (natively C fuses multiply-adds, so a script and the C it replaced differ).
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
