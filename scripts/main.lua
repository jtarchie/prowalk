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
      local ok, err = pcall(characters[name].tick, who, world)
      if not ok then failed[name] = err or "failed" end
    end
  end
  return failed
end
