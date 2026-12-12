# Scripts

Behaviour that can change without rebuilding the game lives here, written in [Lua](https://www.lua.org/manual/5.4/).
The drawing, the world and the walker's own steps are still C; the animals, the dog and the way the walker finds its
own way when left alone are scripted.

## Trying a change

1. Run the game from the top of the repository: `make run`.
2. Open one of the files here in any text editor, change something and save.
3. The running game loads the new file within half a second. The walk carries on; nothing restarts.

If the file has a mistake, a card in the game shows the line number and the message. A file that cannot be read at
all (a missing bracket, say) leaves everything on the last version that loaded. A mistake that only shows when a rule
runs stops that one character (the animals stand still, the dog waits, the walker keeps its heading) while the others
carry on. Either way, fix the line and save again. If the game freezes right after a save, a loop in the script never
ends: close the game, fix the loop and start again.

Every build also carries its own copy of each script, taken when it was built, which is what runs when the file is not
in a `scripts` folder where the game starts. The browser build always runs that copy, so it needs
`make web` after a change.

Before sending a change, run `make lualint` (it needs `luacheck` and `stylua`): the first catches a misspelt name, the
second keeps the files laid out alike. `make fmt` lays them out for you.

## How the game calls the scripts

Once a tick (60 a second) the game calls one function, `tick(world)` in `main.lua`. It gives each character present
its turn, in the order listed at the top of that file, by calling `characters.<name>.tick(who, world)`:

| file | character | `who` is |
| --- | --- | --- |
| `wander.lua` | `characters.wander` | the walker's sense of direction, while it walks by itself |
| `animals.lua` | `characters.animals` | the list of animals awake near the walker |
| `dog.lua` | `characters.dog` | the dog, while one walks with you |

`world` carries what they share: `world.walker` (`X, Y`, where it is; `HX, HY`, the way it last walked; `facing`, -1
left or 1 right; `moving`, `sitting`, `rowing`), `world.still` (ticks the walker has stood), and `world.night` and
`world.rain`, each from 0 to 1.

Everything a character remembers is kept by the game, copied into its table before the tick and back out after.
Anything else a script stores is lost when a file reloads. A number the game cannot use (not a number at all, or
infinite) is ignored and the old value kept.

The game provides these to every script:

- `depth(x, y)`: how deep the water is at a spot; 0 or less on land. A bridge's deck counts as land, and the water just
  beside a railed bridge reads too deep to wade, so anything that keeps out of deep water keeps to the deck.
- `height(x, y)`: how high the ground is. `surface(x, y)`: the ground or the water on it, whichever is higher.
- `hypot(x, y)`: the length of a step `x` across and `y` down.
- `random(a)`: a number from 0 up to 1, and `random_int(a, n)`: a whole number from 0 to `n - 1`, for an animal or the
  dog `a`. Use these, not `math.random`: each has its own dice, which is what makes a seed play out the same way every
  time.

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

Below the table are the rules themselves. What an animal does is the list `behaviours`, most pressing first: hiding
behind its tree, fleeing, running with the herd, looking back, coming up to a still walker, catching up, standing,
picking a stroll, strolling. Each tick an animal does the first one whose `when` is true; to teach them something new,
add a row where it belongs in that order, as for the dog below. `when(a, c)` answers yes or no and `go(a, c)` sets where
the animal is heading (`a.tx, a.ty`) and returns how fast to go there; returning nothing means it stays put this tick.
`c` is what the animal can tell this tick: its kind's row of the table (`c.s`), the walker (`c.px, c.py`, how long it
has stood `c.still`, how far off `c.d`, and the direction from it `c.dx, c.dy`), how near it lets the walker come
(`c.shy`, and `c.reach` once running), how lively it feels (`c.act`), the spot it keeps to (`c.cx, c.cy`), a frightened
herd mate (`c.mate`) and whether it was running a moment ago (`c.ran`). If a behaviour fails, the card names it.

The game uses two of the rules:

- `characters.animals.tick(actors, world)` once a tick. `actors[1]` to `actors[actors.n]` are the animals awake near
  the walker.
- `characters.animals.can_stand(kind, x, y)` to ask whether an animal of that kind may be at a spot.

An animal `a` carries: `kind` (its name), `X, Y` (where it is), `hx, hy` (its home), `tx, ty` (where it is heading),
`HX, HY` (the way it faces), `dist` (how far it has walked), `wait` and `watch` (ticks left standing, and looking back),
`moving`, `fleeing`, `startled`, `hiding`, its herd (`leadX, leadY` is the leader's home, `slot` its place, 0 for the
leader), a squirrel's tree (`hasCover`, `coverX, coverY`) and `var`, a fixed number of its own. Whatever the script
leaves in `X, Y, tx, ty, HX, HY, dist, wait, watch, moving, fleeing, startled, hiding` is what the game keeps.

## dog.lua

The numbers at the top are the place to start: `dog.stay` is how long a dog walks with you before it heads home and
`dog.bye` how long its goodbye lasts, both in ticks; below them are how far behind it keeps (`back`), how far away it
loses you (`lost_at`), how deep the water is before it swims (`swim_in`, `swim_out`), and its speeds (`trot`, `amble`, `potter`).

What the dog does is the list `dog.behaviours`, most pressing first: saying goodbye, going home, lost, lying down by a
sitting walker, waiting ashore, following, pausing, pottering. Each tick the dog does the first one whose `when` is
true. To teach it something new, add a row where it belongs in that order:

```lua
{
  name = "shelter",
  when = function(d, world, toP) return world.rain > 0.5 and toP < 40 end,
  go = function(d, world, toP)
    d.tx, d.ty = world.walker.X, world.walker.Y + 6
    return amble
  end,
},
```

`when(d, world, toP)` answers yes or no; `toP` is how far the dog is from the walker. `go(d, world, toP)` sets where the
dog is heading (`d.tx, d.ty`) and returns how fast to go there, in pixels a tick; the script then walks it there, slower
up a bank and swimming where it is deep. `go` may also return `true` second if the dog is trotting at heel and `true`
third if its nose is down. Returning nothing means the dog has done all it will this tick. If a behaviour fails, the
card names it.

The game calls `characters.dog.tick(d, world)` once a tick while a dog is with you. Setting `d.gone = true` sends it
back to doze where it was found. If the script fails part-way through a tick the dog stays where it was, but anything
it had already done through `face`, `trail_clear`, `paw_print`, `say` or the dice stays done.

The dog `d` carries: `X, Y` (where it is), `tx, ty` (where it is heading), `homeX, homeY`, `dist` (how far it has
walked), `t` (ticks since it joined you), `wait`, `shake`, `swum` and `bye` (counters, in ticks), `moving`, `sniffing`,
`swimming`, `homeward`, a spot ashore to wait at while you sit in a still boat (`hasShore`, `shoreX, shoreY`), and
`next`, the step of your trail it is making for. Whatever the script leaves in these (but not `t` or the home) is what
the game keeps.

The dog's script may also use these (all but `pace` only from the dog's own tick):

- `pace(grade)`: how much a slope slows a step, 1 on the flat.
- `face(x, y)`: turn the dog to look along a direction; the game steadies it so it does not flicker between views.
- `dry_near(x, y, r)`: the dry spot nearest a place, within `r`: whether one was found, then its `x` and `y`.
- `trail_count()` and `trail_at(i)`: the walker's recent footsteps, oldest first, about 2 pixels apart; `trail_clear()`
  forgets them.
- `paw_print(x, y)`: leave a print on the ground.
- `say(text)`: show a short card, as when the dog heads home.

## wander.lua

This steers the walker when nobody is at the keys: it follows trails from landmark to landmark, keeps a slowly turning
sense of where it is going, and feels out the ground ahead so it goes round deep water and steep slopes. The numbers at
the top are the place to start: how far off a trail still counts as beside it (`trail_reach`), how long a blocked trail
is left alone (`trail_blocked`), and how far ahead each way is felt out (`probes`).

The game calls `characters.wander.tick(wd, world)` once a tick while the walker wanders and is not in a boat. All it
has to do is turn `wd.heading` (an angle, in radians); the game then walks the walker that way.

`wd` carries: `heading`, `desire` (the way it would like to go) and `journey` (the long-range bearing, which turns
once an hour), `t` (ticks it has wandered), the trail it is on (`following`, from landmark `fromX, fromY` to `toX, toY`,
`seg` the stretch reached, `lead` and `lag` for noticing it is stuck), trails given up on (`blocked`, `blockedT`,
`bi`), an `escape` countdown after a stall, `stalled` (set when it gives up, so the game forgets a dock it was making
for), and the bookkeeping its stall checks need (`jx, jy, jTicks, side, checkX, checkY, checkTicks, sx, sy, sh, past,
pi, seen, stallT`). It plans a tick ahead, so `world.walker` is where the walker will step from.

Only the wanderer's script may use `visited` and `remember`; the rest are open to all:

- `depth_surface(x, y)`: the depth of the water at a spot, then the height of its surface, in one call.
- `nearest_trail(x, y, reach)`: the trail nearest a spot: its two landmarks (`ax, ay, bx, by`) and which stretch of it
  is closest; nothing if there is none within `reach`.
- `trail_points(ax, ay, bx, by, into)`: fills the table `into` with the trail's points (`x, y, x, y`, and so on) and
  gives back how many stretches it has (`trail_stretches`), or 0 if those landmarks are not joined.
- `visited(cx, cy)` and `remember(cx, cy)`: whether a landmark was passed lately, and noting that one has been.
- `noise(seed, x, y)`: a smooth random number from 0 to 1 that is the same every time for the same place.
- `remainder(a, b)`: what is left of `a` after the nearest whole number of `b`s; with `2 * math.pi` it is the short way
  round between two angles.
- `step_deep`: the deepest water a step will go into.
