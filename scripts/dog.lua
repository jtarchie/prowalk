-- How the dog that walks with you behaves; scripts/README.md explains each word here and what the game provides.

local sin, cos, min, floor, pi = math.sin, math.cos, math.min, math.floor, math.pi
local depth, surface, hypot, random, random_int = depth, surface, hypot, random, random_int
local pace, face, dry_near, paw_print, say = pace, face, dry_near, paw_print, say
local trail_count, trail_at, trail_clear = trail_count, trail_at, trail_clear

local dog = {
  stay = 15 * 60 * 60, -- ticks it walks with you before heading home (60 a second)
  bye = 90, -- ticks it stops, looks back and wags before it goes
}

local forget = 500 -- farther than this from the walker and a homeward dog is simply home
local lost_at = 480 -- farther than this and the dog has lost you: it comes running in from out of sight
local back = 22.0 -- how far back along the walker's trail the dog keeps
local offscreen = 400.0 -- where a lost dog reappears: past the edge of even the wide view, inside lost_at
local swim_in = 1.4 -- deeper than this a dog starts to swim
local swim_out = 0.8 -- and shallower than this it stands again, so a ford's edge can't toggle it
local swim_speed = 1.1 -- top swimming speed: a little quicker than rowing, so it keeps up with the boat

-- follow aims at one path only (catch-up point or back px behind), so the target never jumps sideways.
local function follow(d, p)
  local gone = 0.0
  local i = trail_count()
  local px, py = p.X, p.Y
  while i >= 1 do
    local qx, qy = trail_at(i)
    local l = hypot(px - qx, py - qy)
    if l > 0 and gone + l >= back then
      -- slide along this step, so the target glides with the walker instead of hopping crumb to crumb
      local k = (back - gone) / l
      px = (qx - px) * k + px
      py = (qy - py) * k + py
      break
    end
    gone = gone + l
    px, py = qx, qy
    i = i - 1
  end
  if i < 1 then
    -- trail too short to have a point that far back: heel behind the walker's real heading
    return -p.HX * back + p.X, -p.HY * back + p.Y
  end
  while d.next < i do
    local qx, qy = trail_at(d.next)
    if hypot(qx - d.X, qy - d.Y) >= 5 then break end
    d.next = d.next + 1
  end
  if d.next < i then return trail_at(d.next) end
  d.next = i
  return px, py
end

-- lost puts the dog behind the walker, out of view, so it runs in rather than popping up beside you.
local function lost(d, p)
  local hx, hy = p.HX, p.HY
  if hx == 0 and hy == 0 then hx = p.facing end
  d.X = -hx * offscreen + p.X
  d.Y = -hy * offscreen + p.Y
  trail_clear()
  d.next = 1
end

-- tick moves the dog one tick; setting d.gone sends it back to doze where it was found.
function dog.tick(d, world)
  local p, still = world.walker, world.still
  local toP = hypot(p.X - d.X, p.Y - d.Y)
  if not d.homeward and d.t > dog.stay and not p.sitting and not p.rowing then
    d.homeward = true
    d.bye = dog.bye
    say("the dog heads home")
  end
  if d.bye > 0 then
    d.bye = d.bye - 1
    d.moving = false
    face(p.X - d.X, p.Y - d.Y) -- a last look back
    return
  end
  local speed = 0.0
  local following = false
  d.sniffing = false
  if d.homeward then
    if toP > forget then
      d.gone = true
      return
    end -- out of sight it is already home, curled up where it started
    d.tx = d.homeX
    d.ty = d.homeY
    speed = 1.0
    if hypot(d.tx - d.X, d.ty - d.Y) < 2 then
      d.gone = true
      return
    end
  elseif toP > lost_at then
    lost(d, p)
    return
  elseif p.sitting then
    -- lie down beside the walker, on whichever side is dry
    if d.t % 30 == 0 then
      local _, x, y = dry_near(-p.facing * 13 + p.X, p.Y + 3, 40)
      d.tx, d.ty = x, y
    end
    speed = 0.8
  elseif p.rowing and still > 180 then
    -- the boat has stopped out on the water: rather than tread water, paddle ashore and wait there
    if not d.hasShore then
      local found, x, y = dry_near(d.X, d.Y, 240)
      if found then
        d.hasShore = true
        d.shoreX, d.shoreY = x, y
      end
    end
    if d.hasShore then
      d.tx, d.ty = d.shoreX, d.shoreY
      speed = 0.8
    end
  elseif p.moving or trail_count() > 0 then
    d.hasShore = false
    -- follow the walker's own footsteps, so it goes the same way round water and up the same bank
    d.tx, d.ty = follow(d, p)
    following = p.moving
    speed = min(2.6, hypot(d.tx - d.X, d.ty - d.Y) * 0.12 + 0.3)
    d.wait = 60
  elseif d.wait > 0 then
    d.wait = d.wait - 1
  else
    -- the walker has stopped: potter about nearby, nose down at each spot
    if hypot(d.tx - d.X, d.ty - d.Y) < 2 then
      for _ = 1, 4 do -- sniff about on dry ground, not out in the shallows
        local a = random(d) * 2 * pi
        local ax = random(d) * 20 + 14
        local ay = random(d) * 14 + 10
        d.tx = cos(a) * ax + p.X
        d.ty = sin(a) * ay + p.Y
        if depth(d.tx, d.ty) < 0 then break end
      end
      d.wait = 90 + random_int(d, 180)
      d.sniffing = true
    end
    speed = 0.5
  end
  if d.wait > 0 and not p.moving and not d.homeward and not p.sitting and trail_count() == 0 then
    d.sniffing = toP > 20 -- beside the walker it wags instead
  end
  if d.shake > 0 then
    d.shake = d.shake - 1
    if toP < 60 then speed = 0 end -- stops to shake off, unless it would fall behind
  end
  local mx, my = d.tx - d.X, d.ty - d.Y
  local ml = hypot(mx, my)
  d.moving = following -- trotting at heel even on a tick it has nothing to close, so the gait never stutters
  if speed == 0 or ml < 0.05 then
    if still > 30 and not d.homeward and toP > 4 then
      face(p.X - d.X, p.Y - d.Y) -- at rest it keeps an eye on you
    end
    return
  end
  if d.swimming then
    speed = min(speed, swim_speed)
  else
    local here = surface(d.X, d.Y)
    -- scrambles up banks, like the walker
    speed = speed * pace((surface(mx / ml * 4 + d.X, my / ml * 4 + d.Y) - here) / 4)
  end
  local v = min(speed, ml)
  local nx, ny = mx / ml * v + d.X, my / ml * v + d.Y
  local dep = depth(nx, ny)
  if not d.swimming and dep > swim_in then
    d.swimming = true
    d.swum = 0
  elseif d.swimming and dep < swim_out then
    d.swimming = false
    if d.swum > 60 then d.shake = 40 end -- only a real swim earns a shake
  end
  d.swum = d.swum + 1
  if not d.swimming and floor((d.dist + v) / 5) ~= floor(d.dist / 5) then
    paw_print(nx, ny + d.dist // 5 % 2) -- paw prints, a little line beside your boots
  end
  d.dist = d.dist + v
  d.X = nx
  d.Y = ny
  d.moving = true
  if ml > 1 then face(mx, my) end -- a dog nudging the last pixel onto its spot keeps the way it faces
end

characters.dog = dog
