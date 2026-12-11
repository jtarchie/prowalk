-- How the walker finds its own way when left alone; scripts/README.md explains each word here.

local sin, cos, abs, max, min, atan, pi, huge =
  math.sin, math.cos, math.abs, math.max, math.min, math.atan, math.pi, math.huge
local depth, depth_surface, hypot, remainder, noise = depth, depth_surface, hypot, remainder, noise
local nearest_trail, trail_points, visited, remember = nearest_trail, trail_points, visited, remember
local step_deep, trail_stretches = step_deep, trail_stretches

local trail_reach = 90 -- how far off a trail still counts as beside it
local trail_lost = 150 -- farther than this from its next point, a boat or a detour has carried us off
local trail_lag = 5 * 60 -- this long without getting closer means the trail is blocked
local trail_blocked = 10 * 3600 -- how long a blocked trail is left alone
local probes = { 2, 12, 28, 48 } -- how far ahead each way is felt out; 2 is the very next step, or a shelf pins us
local neighbours = { 1, 0, -1, 0, 0, 1, 0, -1, 1, 1, -1, -1 }

local pts = {}
local cands = {}
for i = 1, 25 do
  cands[i] = {}
end

local function ang_diff(a, b) return abs(remainder(a - b, 2 * pi)) end

-- open_way is the bearing with the longest run of walkable ground, leaning toward the journey.
local function open_way(p, journey)
  local best, best_score = journey, -huge
  for i = 0, 15 do
    local a = i * pi / 8
    local reach = 0.0
    for d = 8, 160, 8 do
      local dep = depth(cos(a) * d + p.X, sin(a) * d + p.Y)
      if dep >= step_deep then break end
      reach = d
      if dep > 0 then reach = reach - 4 end -- dry beats wading
    end
    local s = 40 * cos(a - journey) + reach
    if s > best_score then
      best, best_score = a, s
    end
  end
  return best
end

local function blocked(wd, ax, ay, bx, by)
  local b = wd.blocked
  for i = 0, 3 do
    local k = i * 4
    if
      wd.blockedT[i + 1] > 0
      and (
        (b[k + 1] == ax and b[k + 2] == ay and b[k + 3] == bx and b[k + 4] == by)
        or (b[k + 1] == bx and b[k + 2] == by and b[k + 3] == ax and b[k + 4] == ay)
      )
    then
      return true
    end
  end
  return false
end

-- give_up leaves the trail being followed and keeps off it for a while.
local function give_up(wd)
  if not wd.following then return end
  local b, k = wd.blocked, wd.bi * 4
  b[k + 1], b[k + 2], b[k + 3], b[k + 4] = wd.fromX, wd.fromY, wd.toX, wd.toY
  wd.blockedT[wd.bi + 1] = trail_blocked
  wd.bi = (wd.bi + 1) % 4
  wd.following = false
end

-- acquire steps onto the nearest trail, heading for whichever end has not been visited lately.
local function acquire(wd, p)
  local ax, ay, bx, by, seg = nearest_trail(p.X, p.Y, trail_reach)
  if not ax or blocked(wd, ax, ay, bx, by) then return false end
  local sa, sb = visited(ax, ay), visited(bx, by)
  if sa and sb then return false end -- both ways lead back: walk on across country until a fresh trail turns up
  local fwd = sa
  if not sa and not sb then
    trail_points(ax, ay, bx, by, pts)
    local k = seg * 2
    fwd = (pts[k + 3] - pts[k + 1]) * cos(wd.journey) + (pts[k + 4] - pts[k + 2]) * sin(wd.journey) >= 0
  end
  if fwd then
    wd.fromX, wd.fromY, wd.toX, wd.toY, wd.seg = ax, ay, bx, by, seg
  else
    wd.fromX, wd.fromY, wd.toX, wd.toY, wd.seg = bx, by, ax, ay, trail_stretches - 1 - seg
  end
  wd.following = true
  wd.lead = huge
  wd.lag = 0
  remember(wd.fromX, wd.fromY)
  return true
end

-- onward picks the next trail out of the landmark just reached: not the one arrived by, not to one lately passed.
local function onward(wd)
  local ax, ay = wd.toX, wd.toY
  remember(ax, ay)
  local best_score = -huge
  local bx, by = 0, 0
  for i = 1, 11, 2 do
    local cx, cy = ax + neighbours[i], ay + neighbours[i + 1]
    if not visited(cx, cy) and not blocked(wd, ax, ay, cx, cy) and trail_points(ax, ay, cx, cy, pts) ~= 0 then
      local dx, dy = pts[9] - pts[1], pts[10] - pts[2]
      local score = (dx * cos(wd.journey) + dy * sin(wd.journey)) / hypot(dx, dy) -- the one that best suits the journey
      if score > best_score then
        best_score = score
        bx, by = cx, cy
      end
    end
  end
  if best_score == -huge then
    wd.following = false
    return false
  end
  wd.fromX, wd.fromY, wd.toX, wd.toY = ax, ay, bx, by
  wd.seg = 0
  wd.lead = huge
  wd.lag = 0
  return true
end

-- follow aims the walker along its trail; false when there is no trail to follow and it should wander freely.
local function follow(wd, p)
  for i = 1, 4 do
    if wd.blockedT[i] > 0 then wd.blockedT[i] = wd.blockedT[i] - 1 end
  end
  if not wd.following and not acquire(wd, p) then return false end
  local n
  for turn = 0, 1 do
    n = trail_points(wd.fromX, wd.fromY, wd.toX, wd.toY, pts)
    if n == 0 then
      wd.following = false
      return false
    end
    -- a point is passed once we are level with it, not only on top of it, so a step aside never sends us back
    while wd.seg < n - 1 do
      local k = wd.seg * 2
      if (p.X - pts[k + 3]) * (pts[k + 3] - pts[k + 1]) + (p.Y - pts[k + 4]) * (pts[k + 4] - pts[k + 2]) < 0 then
        break
      end
      wd.seg = wd.seg + 1
      wd.lead = huge
      wd.lag = 0
    end
    -- the landmark stands on the trail's end: turn onto the next trail from its clearing, not from its doorstep
    if wd.seg < n - 3 or hypot(pts[n * 2 + 1] - p.X, pts[n * 2 + 2] - p.Y) > 26 then break end
    if turn == 1 or not onward(wd) then
      wd.following = false
      return false
    end
  end
  local tx, ty = pts[wd.seg * 2 + 3], pts[wd.seg * 2 + 4]
  local d = hypot(tx - p.X, ty - p.Y)
  if d > trail_lost then
    wd.following = false
    return false
  end
  if d < wd.lead - 1 then
    wd.lead = d
    wd.lag = 0
  else
    wd.lag = wd.lag + 1
    if wd.lag > trail_lag then
      give_up(wd)
      return false
    end
  end
  wd.desire = atan(ty - p.Y, tx - p.X)
  return true
end

local function cheaper_turn(a, b)
  if a.base ~= b.base then return a.base < b.base end
  return a.i < b.i
end

-- tick turns the walker's heading a little each tick; the game then walks it that way.
local function tick(wd, world)
  local p = world.walker
  wd.t = wd.t + 1
  if p.sitting then return end -- resting: no progress is expected, so the watchdogs must not count it as a stall
  -- the journey hangs off a bearing that turns once an hour; stalls step a quarter turn to one side, then the other
  wd.jTicks = wd.jTicks + 1
  if wd.jTicks >= 3600 then
    if ((p.Y - wd.jy) * sin(wd.journey) + (p.X - wd.jx) * cos(wd.journey)) >= 500 then
      wd.side = 0.0
    elseif wd.side == 0 then
      wd.side = (noise(97, wd.t / 3600, 0) - 0.5) < 0 and -1.0 or 1.0
    else
      wd.side = -wd.side
    end
    wd.jx = p.X
    wd.jy = p.Y
    wd.jTicks = 0
  end
  local target = (wd.side * pi) * 0.5 + (wd.t / (60 * 3600) * 2 * pi)
  wd.journey = remainder(target - wd.journey, 2 * pi) * 0.01 + wd.journey
  wd.desire = (noise(99, wd.t / 900, 0) - 0.5) * 0.004 + wd.desire
  wd.desire = remainder(wd.journey - wd.desire, 2 * pi) * 0.002 + wd.desire
  -- stalled in a bay or a dead end: swing the goal a quarter turn and follow the shore out
  wd.checkTicks = wd.checkTicks + 1
  if wd.checkTicks >= 600 then
    if ((p.Y - wd.checkY) * sin(wd.desire) + (p.X - wd.checkX) * cos(wd.desire)) < 150 then
      wd.desire = wd.desire + pi / 2
    end
    wd.checkX = p.X
    wd.checkY = p.Y
    wd.checkTicks = 0
  end
  -- watchdog: barely moved in 10 s (circling a fork, pinned at a wading limit) means commit to the most open way
  wd.stallT = wd.stallT + 1
  if wd.stallT >= 600 then
    -- a real 10 s walk covers ~480 px; a loop turns the heading a full circle; out-and-back ends near where it was
    local k = wd.pi * 2
    if
      hypot(p.X - wd.sx, p.Y - wd.sy) < 80
      or abs(wd.heading - wd.sh) > 2 * pi
      or (wd.seen >= 3 and hypot(p.X - wd.past[k + 1], p.Y - wd.past[k + 2]) < 120)
    then
      give_up(wd)
      wd.desire = open_way(p, wd.journey)
      wd.escape = 300
      wd.stalled = true
    end
    wd.sx = p.X
    wd.sy = p.Y
    wd.sh = wd.heading
    wd.stallT = 0
    wd.past[k + 1] = p.X
    wd.past[k + 2] = p.Y
    wd.pi = (wd.pi + 1) % 3
    wd.seen = wd.seen + 1
  end
  local trail = false
  if wd.escape > 0 then
    wd.escape = wd.escape - 1
  else
    trail = follow(wd, p)
  end
  local best, best_cost = wd.heading, huge
  local here_depth, here = depth_surface(p.X, p.Y)
  local deep = max(step_deep, here_depth) -- the same limit a step walks to, or it aims where it can't go
  local pull = 1.2
  local steep = 1.5
  if wd.escape > 0 then
    pull = 4 -- escaping: the way out beats slope and habit
  elseif trail then
    pull = 4 -- on a trail: it leads, and its climbs are taken as they come
    steep = 0.3
  end
  -- nearly a full circle of bearings, so a dead end can always be turned out of; tried cheapest turn first
  for i = 0, 24 do
    local c = cands[i + 1]
    local a = (i - 12) * 0.25 + wd.heading
    c.a = a
    c.i = i
    c.base = ang_diff(a, wd.heading) * 0.8 + ang_diff(a, wd.desire) * pull
  end
  table.sort(cands, cheaper_turn)
  local best_i = -1
  for ci = 1, 25 do
    local c = cands[ci]
    if c.base > best_cost or (c.base == best_cost and c.i > best_i) then break end -- sorted: none later can win
    local ux, uy = cos(c.a), sin(c.a)
    local cost = c.base
    for k = 1, 4 do
      local d = probes[k]
      local dep, surf = depth_surface(ux * d + p.X, uy * d + p.Y)
      if dep >= deep then
        cost = cost + 600 / d
        break
      end
      if dep > 0 then cost = cost + 2 end -- wading is allowed but a hiker prefers dry feet, and it halves the pace
      cost = abs(surf - here) / d * steep + cost
    end
    if cost < best_cost or (cost == best_cost and c.i < best_i) then
      best = c.a
      best_cost = cost
      best_i = c.i
    end
  end
  local diff = remainder(best - wd.heading, 2 * pi)
  wd.heading = wd.heading + max(-0.05, min(0.05, diff))
end

characters.wander = { tick = tick }
