-- The one thing the game calls each tick: every character present takes its turn, in the order below.

characters = {}

local order = { "wander", "animals", "dog" }
local failed = {}

-- tick runs each character's own tick; one that fails is named in the table handed back, and the rest carry on.
function tick(world)
  for _, name in ipairs(order) do
    failed[name] = nil
    local who = world[name]
    if who then
      local c = characters[name]
      local ok, err = pcall(c.tick, who, world)
      -- a character that works through named behaviours says which one it was in
      if not ok then failed[name] = (c.doing and '"' .. c.doing .. '" ' or "") .. tostring(err or "failed") end
    end
  end
  return failed
end
