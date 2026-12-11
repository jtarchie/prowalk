-- The scripts run in the game's own Lua 5.4 with only the base, math, string and table libraries.
std = "lua54"
max_line_length = 120
globals = { "characters", "tick" }
read_globals = {
  "depth", "height", "surface", "depth_surface", "hypot", "remainder", "noise", "pace", "random", "random_int",
  "face", "dry_near", "paw_print", "say", "trail_count", "trail_at", "trail_clear",
  "visited", "remember", "nearest_trail", "trail_points", "step_deep", "trail_stretches",
}
not_globals = { "io", "os", "package", "require", "debug", "coroutine", "utf8", "dofile", "loadfile", "load" }
