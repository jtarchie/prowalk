# Scripts

Behaviour that can change without rebuilding the game lives here, written in [Lua](https://www.lua.org/manual/5.4/).
The drawing, the world and the walker are still C; so far the animals are the only scripted part.

## Trying a change

1. Run the game from the top of the repository: `make run`.
2. Open `scripts/animals.lua` in any text editor, change something and save.
3. The running game loads the new file within half a second. The walk carries on; nothing restarts.

If the file has a mistake, a card in the game shows the line number and the message. A file that cannot be read at
all (a missing bracket, say) leaves the animals on the last version that loaded; a mistake that only shows when a rule
runs makes them stand still. Either way, fix the line and save again. If the game freezes right after a save, a loop in
the script never ends: close the game, fix the loop and start again.

Every build also carries its own copy of the script, taken when it was built, which is what runs when there is no
`scripts/animals.lua` in the folder the game starts in. The browser build always runs that copy, so it needs
`make web` after a change.

## animals.lua

The table at the top, `species`, is the place to start. Each animal has:

| word | meaning |
| --- | --- |
| `shy` | how near the walker may come before it runs, in pixels |
| `bolt` | how much farther than `shy` a fright carries it |
| `speed` | running speed, in pixels a tick (the game runs 60 ticks a second) |
| `stroll` | walking speed |
| `range` | how far from home it strolls |
| `pause` | its longest stand between strolls, in ticks |
| `how` | the way it leaves: `"arc"` off to one side, `"zig"` in zigzags, `"tree"` behind a trunk, `"up"` the hill; left out, straight away |
| `when` | its lively hours: `"twilight"` or `"night"`; left out, the day |
| `herd` | the most companions it may have, up to 3 |
| `file` | companions follow in a line, not a loose group |
| `watch` | stops and looks back at the walker after running |
| `wet` | does not mind rain |
| `water` | swims, and stays off the land |
| `wade` | stands in the shallows |
| `burrow` | ducks into its hole instead of running |
| `friendly` | comes up to a walker who stands still |

Below the table are the rules themselves. The game calls two functions:

- `step_all(actors, n, px, py, still, night, rain)` once a tick. `actors[1]` to `actors[n]` are the animals awake near
  the walker, who is at `px, py` and has stood still for `still` ticks. `night` and `rain` run from 0 to 1.
- `can_stand(kind, x, y)` to ask whether an animal of that kind may be at a spot.

An animal `a` carries: `kind` (its name), `X, Y` (where it is), `hx, hy` (its home), `tx, ty` (where it is heading),
`HX, HY` (the way it faces), `dist` (how far it has walked), `wait` and `watch` (ticks left standing, and looking back),
`moving`, `fleeing`, `startled`, `hiding`, its herd (`leadX, leadY` is the leader's home, `slot` its place, 0 for the
leader), a squirrel's tree (`hasCover`, `coverX, coverY`) and `var`, a fixed number of its own. Whatever the script
leaves in `X, Y, tx, ty, HX, HY, dist, wait, watch, moving, fleeing, startled, hiding` is what the game keeps.

The game provides:

- `depth(x, y)`: how deep the water is at a spot; 0 on land.
- `height(x, y)`: how high the ground is.
- `random(a)`: a number from 0 up to 1, and `random_int(a, n)`: a whole number from 0 to `n - 1`. Use these, not
  `math.random`: each animal has its own dice, which is what makes a seed play out the same way every time.
- `hypot(x, y)`: the length of a step `x` across and `y` down.

Keep everything an animal remembers in its own fields listed above. Anything else the script stores is lost when the
file reloads.
