# prowalk

A calm, endless 2.5D pixel-art walk through rolling hills, with a dog. No goals and no score: walk, sit on a bench,
row across a lake, watch the weather and the day go by. Left alone, the walker wanders on their own.

**[Play it in your browser](https://tinytools.studio/prowalk)**: free, nothing to install, phones included.

![The walker on a path through a meadow, a deer near the trees and a stream below](docs/meadow.png)

Written in C17. Every pixel is drawn in software by the game itself, and all the art is generated in code: there are
no image files. [raylib](https://www.raylib.com) only opens the window, uploads the finished frame, and handles input
and sound. It runs on the desktop and, through Emscripten, in a browser (phones included).

## Quick start

```sh
make run        # build and play on the desktop
make serve      # build for the browser and serve it at http://localhost:8642
make test       # compile and run the tests: about a minute, the loop while you work
make check      # format, lint, tests, sanitizers: about 17 minutes, run once before a commit
```

The first build downloads raylib's source (pinned version, checked against a hash) into `vendor/raylib/`.

## What to install

**macOS** (what this is developed on):

```sh
brew install zig llvm cppcheck emscripten
```

**Linux** (Debian/Ubuntu names; the Makefile has a Linux branch, but it has not been run on Linux yet, so expect to
fix a path or a library flag):

```sh
sudo apt install build-essential clang clang-format clang-tidy cppcheck python3 curl \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev libasound2-dev
# zig: https://ziglang.org/download/   emscripten: https://emscripten.org/docs/getting_started/downloads.html
```

| Tool | For | Needed by |
| --- | --- | --- |
| `zig` (0.17) | the C compiler (`zig cc`) | everything native |
| a system `cc` | building raylib for the desktop | `make run` |
| LLVM (`clang-format`, `clang-tidy`, `clang`) | format, lint, sanitizer build | `make check`, `make fmt` |
| `cppcheck` | a second linter | `make check` |
| `emcc` (Emscripten 7) | the browser build | `make web`, `make serve`, `make site` |
| `python3` | the local web server and the site layout script | `make serve`, `make site` |
| `node`, `numpy` | rebuilding the walker's and animals' sprites from their 3D models | `python3 tools/sprites3d.py all` (or names: `walker fox`) |

Only want to play or change the game on the desktop? `zig` and a system compiler are enough.
If LLVM lives somewhere unusual: `make check LLVM=/path/to/llvm/bin`.

## Changing how the animals behave

Each character's rules sit beside the rest of its code: the animals' in `src/game_animals.c` (a table of kinds, then
the behaviours in priority order), the dog's in `src/game_dog.c` and the idle walker's in `src/game_wander.c`.

## Playing

![The walker beside a river winding between wooded banks](docs/river.png)

| | Keyboard and mouse | Touch |
| --- | --- | --- |
| Walk | `WASD` or arrows; click to go there; hold to steer | tap to go; hold to steer |
| Hurry | `Shift` | tap or hold far from the walker |
| Sit, row, invite the dog | `E` when a prompt shows | tap the thing, or the button at the bottom |
| Look up at the sky, and back down | `L` (sits you down first); any walk key or a click looks down | sit, then the `look up` button |
| Turn the view a quarter round the walker | `<` / `>` (comma / period) | the `<` `>` buttons, lower left |
| Let the walker wander | `Space` | `?` menu |
| Time speed / weather / sound | `T` / `N` / `M` | `?` menu |
| Next song (or all songs) | `J` | `?` menu |
| Info card / help / full screen | `H` / `?` / `F` | `?` menu |

Desktop flags: `build/prowalk -seed 7` picks a world, `-new` starts a fresh walk (replacing the saved one),
`-frames 600` runs that many frames and exits with timings, `-shot out.png` saves the last frame.
Your walk is saved when you quit and picked up next time.

## Testing in a browser

```sh
make serve       # single-threaded build      -> http://localhost:8642
make serve-mt    # threaded build (faster)    -> http://localhost:8642
```

Both build first, then serve until you press ctrl-c. Edit, run it again, reload the page.

<img src="docs/phone.png" width="260" align="right" alt="The game on an upright phone: a tall view of lakes and woods, with the touch menu open in the bottom right corner">

- Add `?new` to the address for a fresh walk and `?seed=7` for a particular world. The browser keeps its own save.
- Press `H` in the game for the info card: it shows the build and how long a frame takes.
- **Why two builds:** browsers only allow threads on a page served with two special headers
  (`Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy: require-corp`). `tools/serve.py` sends
  them, so `serve-mt` works locally. The single-threaded build runs anywhere, about three times slower per frame.
- **Trying the phone layout:** in Chrome's developer tools, turn on device emulation and reload; the view takes the
  screen's shape and the controls become a `?` menu and a button under the thumb (pictured).
- **On a real phone on your network:** change `127.0.0.1` to `0.0.0.0` in `tools/serve.py`. The threaded build then
  needs HTTPS (browsers only isolate secure pages); the single-threaded one does not.
- The browser build opens on a "tap to begin" card, because browsers stay silent until the first tap or key.

<br clear="right">

### Publishing

`make web` leaves a plain static site in `build-web/` (`index.html`, `index.js`, `index.wasm`): put it on any host.
For threads, build with `make web WEB=build-web-mt WEB_THREADS=1` and have the host send the two headers above.

`make site` lays out the site for a host in `build-web/site/`: `prowalk.html`, the page about the game (from
`web/landing.html`, with screenshots taken by `build/shot`); `prowalk/play.html`, the game, which picks the threaded
build when the host sends the two headers and the plain one when it doesn't; and each build's script and module in
`assets/`, named by their content so a cached page never meets a newer module. `prowalk-fn.js` is a redirect for the
game's oldest address. The heading font goes up as `assets/prowalk-pixelify.css`, since the host takes no font files. `python3 tools/serve.py 8643 build-web/site` serves it at the addresses the host uses.

## Make targets

| Target | Does |
| --- | --- |
| `make` / `make run` | build `build/prowalk` / build and run it |
| `make test` | compile and run the tests: the quick check while working |
| `make check` | `fmt-check`, `tidy`, `cppcheck`, `test`, `asan`, `tsan`: the full gate, once before a commit |
| `make fmt` | format the code in place |
| `make asan` | the tests again under address, leak and undefined-behaviour sanitizers |
| `make tsan` | the tests again under the thread sanitizer, for data races |
| `make bench` | time the hot drawing paths, at desktop and phone sizes, with each part of a frame timed apart; its walks draw every frame twice, from the kept land and afresh, and compare the two (`build/tests/game_bench walks` runs only those) |
| `make bench-web` | the same timings as wasm under node, nearer what a browser runs (`WEB=build-web-mt WEB_THREADS=1` for the threaded build) |
| `make shot` | build `build/shot SEED FRAMES out.png`, a screenshot with no window |
| `make web` / `serve` / `serve-mt` / `site` | the browser builds, above |
| `make clean` | remove the build directories |

## Layout

```
src/        the game
  core.*      shared runtime: images, random numbers, lists, maps, threads
  art_*       every sprite and tile, generated in code
  world_*     the endless world: terrain, regions, where things stand
  game_*      the walker, dog, animals, boats, weather, sky, rendering, saving
  sound_*     the synthesised ambience, music and footsteps
  app.*       input, cards and menus, the view; no raylib in here
  main.c      the only file that touches raylib and the browser
tests/      one test program per area, plus game_bench.c
tools/      local web server, site layout, headless screenshot, the 3D models for the walker, animals and turning props
web/        the page the browser build lives in, icons, manifest
docs/       the pictures in this file
vendor/     stb (committed); raylib (downloaded by make)
```

## Tests

`make test` builds and runs one program per area (`tests/core_test.c`, `world_test.c`, `game_test.c`,
`sound_test.c`). They play the game in code, with no window: walk for half an hour and check the walker never gets
stuck, row across a lake, click a bench, save and resume, and so on. Each prints `ok` or `FAIL` per test.

The generated art has no tests of its own; look at it. `make shot` gives a quick before-and-after picture.

The game began as a Go program and was ported to C; some names and comments still show it.

## Code conventions

See [CLAUDE.md](CLAUDE.md): it is written for an AI coding assistant, but it is the same list a person needs.
