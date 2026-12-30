-- 3 fingers up / down: next / previous wallpaper. This only passes the finger
-- movement on; wallswipe draws the band.
local function tell(text) hl.dispatch(hl.dsp.event("wallswipe," .. text)) end

hl.gesture({
    fingers   = 3,
    direction = "vertical",
    action    = {
        start  = function() tell("start") end,
        update = function(e) tell(string.format("move,%.3f,%d", e.delta.y, e.time_ms)) end,
        finish = function(e) tell(string.format("end,%d", e.time_ms or 0)) end,
    },
})

-- Front to back: the bar, the band, the live wallpaper, awww's wallpaper, and
-- behind that a live one library.py is photographing. A higher order is
-- further back. They must appear and leave at once, without the usual fade.
hl.layer_rule({
    name    = "wallswipe",
    match   = { namespace = "^wallswipe$" },
    no_anim = true,
    order   = 1,
})
hl.layer_rule({
    name    = "live-wallpaper",
    match   = { namespace = "^linux-wallpaperengine$" },
    no_anim = true,
    order   = 2,
})
