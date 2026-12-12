-- How the animals behave; scripts/README.md explains each word here and what the game provides.

local sin, cos, abs, max, min, floor, pi = math.sin, math.cos, math.abs, math.max, math.min, math.floor, math.pi
local depth, height, hypot, random, random_int = depth, height, hypot, random, random_int -- locals are quicker to reach

local leash = 150 -- no animal goes farther than this from its home
local gap = 9 -- two animals keep at least this far apart

local species = {
  deer = {
    shy = 90,
    speed = 0.9,
    stroll = 0.3,
    bolt = 70,
    range = 50,
    pause = 240,
    when = "twilight",
    herd = 2,
    watch = true,
    friendly = true,
  },
  rabbit = { shy = 60, speed = 1.1, stroll = 0.35, bolt = 25, range = 30, pause = 120, how = "zig", friendly = true },
  fox = {
    shy = 80,
    speed = 1.0,
    stroll = 0.4,
    bolt = 40,
    range = 90,
    pause = 300,
    how = "arc",
    when = "night",
    watch = true,
  },
  duck = {
    shy = 50,
    speed = 0.5,
    stroll = 0.15,
    bolt = 20,
    range = 40,
    pause = 240,
    herd = 3,
    file = true,
    wet = true,
    water = true,
  },
  goat = {
    shy = 75,
    speed = 1.0,
    stroll = 0.3,
    bolt = 45,
    range = 40,
    pause = 240,
    how = "up",
    herd = 2,
    watch = true,
    wet = true,
  },
  marmot = { shy = 55, burrow = true },
  heron = { shy = 60, speed = 0.5, stroll = 0.1, bolt = 15, range = 25, pause = 600, wet = true, wade = true },
  squirrel = { shy = 70, speed = 1.5, stroll = 0.5, bolt = 20, range = 25, pause = 90, how = "tree" },
  hare = { shy = 35, speed = 1.6, stroll = 0.3, bolt = 120, range = 40, pause = 300, how = "zig" },
}

for _, s in pairs(species) do
  for _, k in ipairs({ "shy", "speed", "stroll", "bolt", "range", "pause", "herd" }) do
    s[k] = s[k] or 0
  end
end

-- an animal's var is its own fixed 64-bit number; this is var % m with var read as unsigned, as the game reads it
local function part(var, m) return ((var >> 1) % m * 2 + (var & 1)) % m end

-- can_stand says whether an animal of this kind may be at a spot: ducks out on the water, herons in the shallows.
local function can_stand(kind, x, y)
  local s, d = species[kind], depth(x, y)
  if s.water then return d > 3 end
  if s.wade then return d > 0.2 and d < 2.3 end
  return d < 0.5
end

-- awake is how lively a kind is at this hour and in this weather, 0.3 (mostly standing) to 1.
local function awake(s, night, rain)
  local twilight = 1 - abs(2 * night - 1)
  local act = 1 - 0.6 * night
  if s.when == "twilight" then
    act = 0.4 + 0.6 * twilight
  elseif s.when == "night" then
    act = 0.3 + 0.7 * max(twilight, night)
  end
  if not s.wet and rain > 0.4 then act = act * 0.5 end
  return act
end

-- flight_dir bends "straight away from the walker" (ax, ay) into this kind's own way of leaving.
local function flight_dir(a, s, close, ax, ay)
  local rot = 0
  if close then
    rot = 0 -- the walker is nearly on it: no style, just away
  elseif s.how == "arc" then
    rot = (a.var & 1) ~= 0 and 0.9 or -0.9 -- a fox circles off to one side, always the same side
  elseif s.how == "zig" then
    rot = (a.dist // 14 % 2) ~= 0 and 0.6 or -0.6
  elseif s.how == "up" then
    local best = -1e9
    for k = -2, 2 do
      local r = k * 0.5
      local qx, qy = ax * cos(r) - ay * sin(r), ax * sin(r) + ay * cos(r)
      local h = height(a.X + qx * 30, a.Y + qy * 30) - abs(k) * 0.01
      if h > best and can_stand(a.kind, a.X + qx * 30, a.Y + qy * 30) then
        best = h
        rot = r
      end
    end
  end
  return ax * cos(rot) - ay * sin(rot), ax * sin(rot) + ay * cos(rot)
end

-- leashed keeps a flight target inside the leash: at the edge it slides round the circle, and stands when cornered.
local function leashed(a, ax, ay, tx, ty)
  local hx, hy = a.hx, a.hy
  local rx, ry = tx - hx, ty - hy
  local rl = hypot(rx, ry)
  if rl <= leash then return tx, ty end
  tx = hx + rx / rl * leash
  ty = hy + ry / rl * leash
  if (tx - a.X) * ax + (ty - a.Y) * ay > 1 then return tx, ty end
  local ox, oy = a.X - hx, a.Y - hy
  local ol = max(hypot(ox, oy), 1e-6)
  local sx, sy = -oy / ol, ox / ol
  local along = sx * ax + sy * ay
  if abs(along) < 0.2 then return a.X, a.Y end -- cornered at the far side: stand
  local sg = along < 0 and -1 or 1
  local qx, qy = ox + sx * sg * 40, oy + sy * sg * 40
  local ql = hypot(qx, qy)
  return hx + qx / ql * leash, hy + qy / ql * leash
end

-- apart nudges a spot away from any other animal that was closer than gap last tick.
local function apart(a, seen, n, self, x, y)
  local pushed = false
  for j = 1, n do
    local o = seen[j]
    local mate = o.leadX == a.leadX and o.leadY == a.leadY
    -- in a herd the one in front has right of way while it walks, or its own followers box it in
    if not (j == self or (mate and o.slot > a.slot and a.moving)) then
      local ox, oy = x - o.X, y - o.Y
      local ol = hypot(ox, oy)
      if ol < gap then
        if ol < 1e-3 then -- exactly on top of each other: part along each one's own facing
          ox = sin(part(a.var, 628) / 100)
          oy = cos(part(a.var, 628) / 100)
          ol = 1
        end
        local push = min(0.6, (gap - ol) * ((o.fixed or (mate and o.slot < a.slot)) and 1.0 or 0.5))
        x = x + ox / ol * push
        y = y + oy / ol * push
        pushed = true
      end
    end
  end
  return pushed, x, y
end

-- What an animal does is the first behaviour here whose `when` is true, so the order is the priority. `go` sets where
-- it is heading (a.tx, a.ty) and returns the speed to go there; returning nothing means it stays put this tick.
-- `c` is what the animal can tell this tick; `sense` below fills it in.
local behaviours = {
  {
    name = "hide behind its tree",
    when = function(a, c) return a.fleeing and c.s.how == "tree" and a.hasCover end,
    go = function(a, c)
      local ux, uy = a.coverX - c.px, a.coverY - c.py
      local ul = max(hypot(ux, uy), 1e-6)
      a.tx = a.coverX + ux / ul * 7 -- round the back of its trunk
      a.ty = a.coverY + uy / ul * 7
      a.wait = 0
      a.startled = true
      return c.s.speed
    end,
  },
  {
    name = "flee",
    when = function(a) return a.fleeing end,
    go = function(a, c)
      local s, d, dx, dy, sway = c.s, c.d, c.dx, c.dy, c.sway
      local fx, fy = flight_dir(a, s, d < c.shy * 0.75, dx / d, dy / d)
      a.tx = (fx * cos(sway) - fy * sin(sway)) * 40 + a.X
      a.ty = (fx * sin(sway) + fy * cos(sway)) * 40 + a.Y
      a.tx, a.ty = leashed(a, dx / d, dy / d, a.tx, a.ty)
      a.wait = 0
      a.startled = true
      return s.speed * c.pace
    end,
  },
  {
    name = "run with the herd",
    when = function(_, c) return c.mate and c.d < c.reach * 1.5 end,
    go = function(a, c)
      local mate, d, sway = c.mate, c.d, c.sway
      local lx, ly = c.dx / d * 0.3 + mate.HX, c.dy / d * 0.3 + mate.HY -- with the herd, leaning its own way out
      a.tx = (lx * cos(sway) - ly * sin(sway)) * 40 + a.X
      a.ty = (lx * sin(sway) + ly * cos(sway)) * 40 + a.Y
      a.tx, a.ty = leashed(a, mate.HX, mate.HY, a.tx, a.ty)
      a.wait = 0
      a.startled = true
      return c.s.speed * c.pace
    end,
  },
  {
    name = "look back",
    when = function(_, c) return c.ran end,
    go = function(a, c)
      a.tx = a.X -- the fright is over: stop where it is and look back
      a.ty = a.Y
      a.wait = 90 + random_int(a, 120)
      a.watch = c.s.watch and a.wait or 0
      return c.s.stroll
    end,
  },
  {
    name = "come up to the walker",
    when = function(_, c)
      local s, d, near = c.s, c.d, c.near
      return s.friendly
        and c.still > 300
        and d > 1
        and d < s.shy + s.bolt + 60
        and hypot(c.dx / d * near + c.px - c.hx, c.dy / d * near + c.py - c.hy) < leash
    end,
    go = function(a, c)
      local d, near = c.d, c.near
      if d < near + (a.moving and 4 or 10) then
        a.moving = false -- beside the still walker it keeps them company; strolling off only brings it back
        return
      end
      a.tx = c.dx / d * near + c.px
      a.ty = c.dy / d * near + c.py
      return c.s.stroll * 0.7
    end,
  },
  {
    name = "catch up",
    when = function(a, c) return hypot(c.cx - a.X, c.cy - a.Y) > c.loose end,
    go = function(a, c)
      a.tx = c.cx -- left behind
      a.ty = c.cy
      a.wait = 0
      return min(c.s.speed, c.s.stroll * 1.5)
    end,
  },
  {
    name = "stand",
    when = function(a) return a.wait > 0 end,
    go = function(a, c)
      local d = c.d
      a.wait = a.wait - 1
      a.moving = false
      if a.watch > 1 and d > 0.1 then
        a.watch = a.watch - 1
        a.HX = -c.dx / d
        a.HY = -c.dy / d
      end
    end,
  },
  {
    name = "pick a stroll",
    when = function(a) return hypot(a.tx - a.X, a.ty - a.Y) < 2 end,
    go = function(a, c)
      for _ = 1, 4 do -- a stroll never heads into the walker's reach, which only starts the next fright
        local r = random(a) * c.range
        local ang = random(a) * 2 * pi
        a.tx = cos(ang) * r + c.cx
        a.ty = sin(ang) * r * 0.7 + c.cy
        if hypot(a.tx - c.px, a.ty - c.py) > c.reach + 10 then break end
        a.tx = a.X
        a.ty = a.Y
      end
      a.wait = floor((60 + random_int(a, c.s.pause)) / c.act)
      a.moving = false
    end,
  },
  {
    name = "stroll",
    when = function() return true end,
    go = function(_, c) return c.s.stroll end,
  },
}

local c = {} -- one table reused for every animal, so a tick makes no litter

-- sense works out what an animal can tell this tick: how near the walker is, how lively it feels, where its herd is.
-- still is how long the walker has been motionless; it softens shyness and lets friendly animals come closer.
local function sense(a, px, py, still, night, rain, seen, n, self, s)
  local calm = max(0.3, 1 - still / 600)
  local shy, reach = s.shy * calm, (s.shy + s.bolt) * calm
  local dx, dy = a.X - px, a.Y - py
  local d = hypot(dx, dy)
  local hx, hy = a.hx, a.hy
  local act = awake(s, night, rain)
  local range = s.range * (0.5 + 0.5 * act)
  -- a follower strolls round its place beside its leader instead of round its own home
  local cx, cy, loose = hx, hy, 1e9
  local mate, lead = nil, nil -- a herd mate the walker has frightened; the one it follows
  local ahead = s.file and a.slot - 1 or 0
  for j = 1, n do
    local o = seen[j]
    if not (j == self or o.leadX ~= a.leadX or o.leadY ~= a.leadY) then
      if o.fleeing then mate = o end
      if a.slot > 0 and o.slot == ahead then lead = o end
    end
  end
  if lead then
    if s.file then
      local bx, by = a.X - lead.X, a.Y - lead.Y
      local bl = max(hypot(bx, by), 1e-6)
      cx = lead.X + bx / bl * 11 -- trail the one ahead, so the line bends where the leader turned
      cy = lead.Y + by / bl * 11
      loose = 3
      range = 0
    else
      local ang = a.slot * 2.4 + part(a.var, 7)
      cx = lead.X + cos(ang) * 16
      cy = lead.Y + sin(ang) * 16
      loose = 26
      range = 12
    end
  end
  c.s, c.px, c.py, c.still, c.hx, c.hy = s, px, py, still, hx, hy
  c.shy, c.reach, c.dx, c.dy, c.d, c.act, c.range = shy, reach, dx, dy, d, act, range
  c.cx, c.cy, c.loose, c.mate = cx, cy, loose, mate
  c.near = 30 + 10 * a.slot -- a herd stops in ranks, or the ones behind shove the first into a fright
  -- a follower runs a little off the line and at its own pace, or a herd in flight moves like one animal copied
  c.sway = a.slot > 0 and 0.3 * sin(a.dist / 11 + part(a.var, 628) / 100) or 0
  c.pace = a.slot > 0 and 0.92 + 0.12 * ((a.var >> 10) % 100) / 100 or 1
  c.ran = a.startled
  a.startled = false
  a.fleeing = d > 0.1 and (d < shy or (a.fleeing and d < reach))
end

local animals = { behaviours = behaviours }

-- move has the animal choose what to do, then walks it there: kept on its leash and off ground it cannot stand on.
local function move(a, px, py, still, night, rain, seen, n, self, s)
  sense(a, px, py, still, night, rain, seen, n, self, s)
  local speed
  for i = 1, #behaviours do
    local b = behaviours[i]
    if b.when(a, c) then
      animals.doing = b.name -- so an error can say which behaviour it was in
      speed = b.go(a, c)
      break
    end
  end
  if not speed then return end
  local hx, hy, dx, dy, d = c.hx, c.hy, c.dx, c.dy, c.d
  if not a.startled and hypot(a.tx - hx, a.ty - hy) > leash then
    a.tx = hx
    a.ty = hy
  end
  local mx, my = a.tx - a.X, a.ty - a.Y
  local ml = hypot(mx, my)
  if ml < 0.5 then
    a.moving = false
    if a.fleeing and d > 0.1 then
      a.HX = -dx / d -- cornered or behind its tree: it watches
      a.HY = -dy / d
    end
    return
  end
  local st = min(speed, ml)
  local nx, ny = mx / ml * st + a.X, my / ml * st + a.Y
  if not can_stand(a.kind, nx, ny) then
    -- turned back by water or shore: head home, or stand if that is toward the walker
    if a.fleeing then
      a.tx = a.X
      a.ty = a.Y
    else
      a.tx = hx
      a.ty = hy
    end
    a.moving = false
    return
  end
  a.dist = a.dist + speed
  a.X = nx
  a.Y = ny
  a.moving = true
  a.HX = mx / ml
  a.HY = my / ml
end

local function step(a, px, py, still, night, rain, seen, n, self)
  local s = species[a.kind]
  animals.doing = nil
  if s.burrow then
    local calm = max(0.3, 1 - still / 600)
    -- sit still nearby and it comes back up
    a.hiding = night > 0.6 or rain > 0.5 or hypot(a.X - px, a.Y - py) < s.shy * calm
    return
  end
  local x0, y0 = a.X, a.Y
  move(a, px, py, still, night, rain, seen, n, self, s)
  local pushed, x, y = apart(a, seen, n, self, a.X, a.Y)
  if pushed and can_stand(a.kind, x, y) then
    a.X = x
    a.Y = y
    -- someone stands in the way of a stroll: settle here rather than walk on the spot against them
    if a.moving and not a.startled and hypot(a.tx - x, a.ty - y) > hypot(a.tx - x0, a.ty - y0) - 0.05 then
      a.tx = x
      a.ty = y
      a.moving = false
      a.wait = a.wait > 30 and a.wait or 30
    end
  end
end

local seen = {}

-- tick moves every animal awake one tick; each sees the others as they were, so their order cannot matter.
local function tick(actors, world)
  local n, px, py = actors.n, world.walker.X, world.walker.Y
  local still, night, rain = world.still, world.night, world.rain
  for i = 1, n do
    local a, o = actors[i], seen[i]
    if not o then
      o = {}
      seen[i] = o
    end
    o.X, o.Y, o.HX, o.HY = a.X, a.Y, a.HX, a.HY
    o.leadX, o.leadY, o.slot, o.fleeing, o.fixed = a.leadX, a.leadY, a.slot, a.fleeing, species[a.kind].burrow
  end
  for i = 1, n do
    step(actors[i], px, py, still, night, rain, seen, n, i)
  end
end

animals.species, animals.tick, animals.can_stand = species, tick, can_stand
characters.animals = animals
