# prowalk

A calm, endless 2.5D pixel-art walking game in C17. The game draws every pixel itself on the CPU; raylib only opens the
window, uploads the frame, and handles input and audio. Targets: desktop (macOS, Linux) and the browser via Emscripten,
where phones matter most. README.md has setup, controls and the full list of make targets.

## Commands

- While working, run `make test` (about a minute: it compiles with all warnings as errors and runs the tests). That is
  the loop.
- `make check` is the full gate: format check, clang-tidy, cppcheck, tests, tests under the address/leak sanitizers
  (`make asan`) and again under the thread sanitizer (`make tsan`). It takes about 17 minutes, most of it the thread
  sanitizer. Run it only when asked, not before every commit. Run `make fmt` first.
- `make run` plays on the desktop. `build/prowalk -seed 7 -frames 600` is a smoke run that prints frame timings.
- `make serve` / `make serve-mt` build the browser game (single-threaded / threaded) and serve it at
  http://localhost:8642 with the cross-origin isolation headers threads need. Test UI changes there, in a desktop
  window and in phone emulation (390x844 upright and sideways), before calling them done.
- `make bench` times the drawing paths, with each part of a frame apart; `make bench-web` is the same as wasm under
  node. Run them only when asked.
- `build/shot SEED FRAMES out.png` (after `make shot`) screenshots with no window: useful for a before/after.
- Deploying: `make site`, then publish to the Top Banana site `tinytools` (game at `/prowalk/play`). Once the new build
  is verified live, always delete the older hashed `assets/prowalk-*.{js,wasm}` pairs; no need to ask first.

## Where things are

- `src/core.*`: shared runtime (Image, Color, Rand, `VEC(T)`, `Map`, `parallel_for`, `go_spawn`, `Chan`, `Mutex`).
  Use these; don't add parallel versions.
- `src/art_*`, `world_*`, `game_*`, `sound_*`: one area each, one public header per area (`art.h`, ...) and an
  `*_internal.h` for what its files share. All art is generated in code; there are no image assets.
- Behaviour lives beside each character's other code: animals in `src/game_animals.c` (the `species` table, then
  `decide`, whose order is the priority), the dog in `src/game_dog.c`, the idle walker in `src/game_wander.c`.
  `game_isAnimal` must stay pure (bakers call it off the main thread).
- `src/game_look.c`: looking up at the sky from a seat (`g->Up`, `g->tilt`). The land round the walker is traced once
  into a strip of the whole circle (terrain near to far, then nearby things' own sprites), and each frame paints the
  sky behind it: colours by the sun's height (`game_Sky_Sun`, which must stay in step with `lightKeys`), the land's
  own cloud field under a thin high cloud that is always there (so a clear sky is never bare, and sunsets have
  something to light), the world's seeded stars. The sky is laid out as a Mercator map (a column is one bearing, a
  row one height), which is what lets the land's clouds stand up as heaps for one sweep up each column: don't change
  the projection without replacing that sweep. Near sunrise and sunset the view swings to face the sun
  (`sunSwing`) unless the player has turned it, and land toward the sun goes dark against it. The same stars are laid on still water in the land view. While up,
  `game_Game_look` swallows the input before anything else reads it; the idle walker looks up only when
  `g->AutoLook` is set, which the app leaves off in smoke runs.
- `src/app.*`: input, cards, menus, view scaling. It must not include raylib, so tests can drive it.
- `src/main.c`: the only raylib and Emscripten code (`EM_JS` blocks sit between `// clang-format off/on`).
- `web/shell.html`, `web/load.js`: the page around the browser build. `web/landing.html`: the page about the game. `tools/`: server and site layout scripts.
- The walker, every animal, the rowboat, the seats (bench, hollow log), a signpost's boards, the fox den and the wreck
  are drawn from 3D models; `## 3D sprites` below says how. Other props are flat cut-outs on purpose: use a model only
  for something with a facing, and build anything else from separate flat things, which turn with the view for free.
- Rare places (`world_LRuin` onward in `world.h`) take a cairn's spot where the land suits them; `rarePlace` in
  `src/world_landmarks.c` picks. Ground they lay down (paving, a pool) is painted at bake by `placeFloor`.
  A place's own animals know it (`GameActor.place`, found at wake): den foxes and orchard deer come to a still walker
  (`trust`), wreck herons wake only at dawn.
- `src/game_linger.c`: the rare moments (fawn, owl on a tower, shooting star, aurora; the sky two are drawn in
  `game_look.c`) and their one budget, counted only when a moment is seen and picked by a hash of seed and day, never
  the shared dice. Also the mushroom ring's glow and the lighthouse beam, drawn after the grade; the beam is depth
  tested against the frame's sprites, since the depth buffer holds only the land.

## 3D sprites

- `tools/models/<name>.sculta` is the shape (a Sculta-Pipe script; the tool runs the pinned `sculta-3d` npm
  package); `<name>.json` is its canvas, camera and poses. `python3 tools/sprites3d.py all` (or names; needs node and numpy, not part of the build)
  rasterises each pose at 32 turns into letter grids, packed (cropped, runs of one letter, mirrored turns stored once;
  layout in its `pack`) into `src/art_<name>.c`; `shadeTurned` unpacks them at start. Change the model and rerun it; never edit the tables. A full rerun must leave
  `git diff src/art_*.c` empty.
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
  are where animals go thin. Each pose costs about 2.3 KB of wasm before compression.
- The browser game's `.wasm` must stay under 1 MB uncompressed (`WASM_BUDGET` in the Makefile): `make web` prints the
  room left and fails over it. New things are paid for by finding room, not by raising the line.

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

- To prove a refactor of behaviour changes nothing, print a running hash of every character's state from a wasm build
  before and after, over 100,000 ticks or more, and compare: there the two match bit for bit (natively C fuses
  multiply-adds, so builds that order arithmetic differently can differ in the last bits).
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
