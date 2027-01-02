
------------------
---- MONITORS ----
------------------

-- See https://wiki.hypr.land/Configuring/Basics/Monitors/
hl.monitor({
    output   = "",
    mode     = "preferred",
    position = "auto",
    scale    = "auto",
})


---------------------
---- MY PROGRAMS ----
---------------------

-- Set programs that you use
local terminal    = "ghostty"
local fileManager = "dolphin"
local menu        = "rofi -show drun"


-------------------
---- AUTOSTART ----
-------------------

hl.on("hyprland.start", function ()
    -- keep.sh: writes messages to the journal and restarts the program if it crashes
    hl.exec_cmd("~/.config/hypr/scripts/keep.sh waybar ~/.config/waybar/start.sh")
    hl.exec_cmd("~/.config/hypr/plugins/swipesync/load.sh") -- lets the Waybar bubble follow 3-finger swipes
    hl.exec_cmd("~/.config/hypr/plugins/livelock/load.sh") -- keeps the wallpaper moving on the lock screen
    hl.exec_cmd("~/.config/hypr/scripts/keep.sh swaync swaync")
    hl.exec_cmd("batsignal -n BAT0 -w 25 -c 12 -m +30") -- warns before the battery runs out
    hl.exec_cmd("~/.config/hypr/scripts/keep.sh awww-daemon awww-daemon")
    hl.exec_cmd("sleep 1 && awww img ~/Pictures/wallpaper.jpg")
    hl.exec_cmd("~/.config/hypr/scripts/keep.sh wallswipe ~/.config/hypr/wallswipe/start.sh") -- 3-finger swipe up/down changes the wallpaper
end)

-------------------------------
---- ENVIRONMENT VARIABLES ----
-------------------------------

hl.env("XCURSOR_SIZE", "24")
hl.env("HYPRCURSOR_SIZE", "24")


-----------------------
---- LOOK AND FEEL ----
-----------------------

-- Your last opacities from the opacity keys (saved by scripts/opacity.sh),
-- so reloading this config doesn't reset them.
local function saved_opacity(name, default)
    local file = io.open(os.getenv("HOME") .. "/.cache/" .. name)
    if not file then return default end
    local value = tonumber(file:read("l"))
    file:close()
    return value or default
end

hl.config({
    general = {
        gaps_in  = 2, --5--
        gaps_out = 13, --8--
        border_size = 2,
        col = {
            active_border   = { colors = {"rgba(ffffffd9)", "rgba(ffffff1f)", "rgba(ffffff1f)", "rgba(ffffff8c)"}, angle = 45 },
            inactive_border = { colors = {"rgba(ffffff80)", "rgba(ffffff14)", "rgba(ffffff14)", "rgba(ffffff4d)"}, angle = 45 },
        },
        resize_on_border = false,
        allow_tearing = false,
        layout = "dwindle",
    },

    decoration = {
        screen_shader  = os.getenv("HOME") .. "/.config/hypr/shaders/vibrance.frag", -- slightly richer colors
        rounding       = 18,   -- same as the terminal's corners
        rounding_power = 2,
        glow = { enabled = true, range = 10, render_power = 2,
                 color = "rgba(00000066)", color_inactive = "rgba(00000066)" },
        active_opacity   = saved_opacity("hypr_opacity", 0.5),
        inactive_opacity = saved_opacity("hypr_inactive_opacity", 0.5),
        shadow = {
            enabled      = false,
            range        = 4,
            render_power = 1,
            color        = 0xee1a1a1a,
        },
        -- Prism glass for the terminal: what is behind it bends and splits into rainbow
        -- colors near the edge. The look itself is in shaders/acrylicfinish.frag (read
        -- when Hyprland starts). On/off: scripts/prism.sh
        blur = {
            enabled    = saved_opacity("hypr_prism", 1) == 1,
            variant    = "acrylic",
            size       = 1,        -- no real blur, the glass is clear
            passes     = 1,
            noise      = 0,
            contrast   = 1,
            brightness = 1,
            vibrancy   = 0,
            acrylic = {
                refraction = 48,   -- how far the edge bends the picture, in pixels (48 is the most)
                bulb       = 48,   -- how far in from the edge it reaches, in pixels
                aberration = 0.25, -- how wide the rainbow is (0 to 0.25)
            },
        },
    },

    animations = {
        enabled = true,
    },
})

hl.curve("easeOutQuint",   { type = "bezier", points = { {0.23, 1},    {0.32, 1}    } })
hl.curve("easeInOutCubic", { type = "bezier", points = { {0.65, 0.05}, {0.36, 1}    } })
hl.curve("linear",         { type = "bezier", points = { {0, 0},       {1, 1}       } })
hl.curve("almostLinear",   { type = "bezier", points = { {0.5, 0.5},   {0.75, 1}    } })
hl.curve("quick",          { type = "bezier", points = { {0.15, 0},    {0.1, 1}     } })
hl.curve("easy",           { type = "spring", mass = 1, stiffness = 238.1191, dampening = 24.21279333 })

hl.animation({ leaf = "global",        enabled = true,  speed = 10,   bezier = "default" })
hl.animation({ leaf = "border",        enabled = true,  speed = 5.39, bezier = "easeOutQuint" })
hl.animation({ leaf = "windows",       enabled = true,  speed = 4.79, spring = "easy" })
hl.animation({ leaf = "windowsIn",     enabled = true,  speed = 4.1,  spring = "easy",         style = "popin 87%" })
hl.animation({ leaf = "windowsOut",    enabled = true,  speed = 1.49, bezier = "linear",       style = "popin 87%" })
hl.animation({ leaf = "fadeIn",        enabled = true,  speed = 1.73, bezier = "almostLinear" })
hl.animation({ leaf = "fadeOut",       enabled = true,  speed = 1.46, bezier = "almostLinear" })
hl.animation({ leaf = "fade",          enabled = true,  speed = 3.03, bezier = "quick" })
hl.animation({ leaf = "layers",        enabled = true,  speed = 3.81, bezier = "easeOutQuint" })
hl.animation({ leaf = "layersIn",      enabled = true,  speed = 4,    bezier = "easeOutQuint", style = "fade" })
hl.animation({ leaf = "layersOut",     enabled = true,  speed = 1.5,  bezier = "linear",       style = "fade" })
hl.animation({ leaf = "fadeLayersIn",  enabled = true,  speed = 1.79, bezier = "almostLinear" })
hl.animation({ leaf = "fadeLayersOut", enabled = true,  speed = 1.39, bezier = "almostLinear" })
hl.animation({ leaf = "workspaces",    enabled = true,  speed = 1.94, bezier = "almostLinear", style = "fade" })
hl.animation({ leaf = "workspacesIn",  enabled = true,  speed = 1.21, bezier = "almostLinear", style = "fade" })
hl.animation({ leaf = "workspacesOut", enabled = true,  speed = 1.94, bezier = "almostLinear", style = "fade" })
hl.animation({ leaf = "zoomFactor",    enabled = true,  speed = 7,    bezier = "quick" })

hl.config({
    dwindle = {
        preserve_split = true,
    },
})

hl.config({
    master = {
        new_status = "master",
    },
})

hl.config({
    scrolling = {
        fullscreen_on_one_column = true,
    },
})


----------------
----  MISC  ----
----------------

hl.config({
    misc = {
        force_default_wallpaper = -1,
        disable_hyprland_logo   = true, -- awww covers it; it is an 8K picture that slowed every login
    },
})


---------------
---- INPUT ----
---------------

hl.config({
    input = {
        kb_layout  = "us",
        kb_variant = "",
        kb_model   = "",
        kb_options = "",
        kb_rules   = "",
        follow_mouse = 1,
        sensitivity = 0,
        touchpad = {
            natural_scroll = true,
        },
    },
})

hl.gesture({
    fingers = 3,
    direction = "horizontal",
    action = "workspace"
})

-- 3 fingers up / down: next / previous wallpaper, with the ASCII band
-- (pcall: if that file is missing or broken, the rest of this config, keys included, still loads)
local ok, err = pcall(dofile, os.getenv("HOME") .. "/.config/hypr/wallswipe/gesture.lua")
if not ok then hl.notification.create({ text = tostring(err), timeout = 10000 }) end

hl.config({
    gestures = {
        workspace_swipe_distance = 150,  -- default 300; lower = more sensitive
        workspace_swipe_forever  = true, -- one long swipe can pass several workspaces
    },
})

hl.device({
    name        = "epic-mouse-v1",
    sensitivity = -0.5,
})


---------------------
---- KEYBINDINGS ----
---------------------

local mainMod = "SUPER"

hl.bind(mainMod .. " + Q", hl.dsp.exec_cmd(terminal))
hl.bind(mainMod .. " + C", hl.dsp.window.close())
hl.bind(mainMod .. " + Escape", hl.dsp.exec_cmd("wlogout -b 5"))
hl.bind(mainMod .. " + E", hl.dsp.exec_cmd(fileManager))
hl.bind(mainMod .. " + V", hl.dsp.window.float({ action = "toggle" }))
hl.bind(mainMod .. " + R", hl.dsp.exec_cmd(menu))
hl.bind(mainMod .. " + A", hl.dsp.exec_cmd(terminal .. " -e ~/.config/hypr/scripts/claude-term.sh"))
hl.bind(mainMod .. " + P", hl.dsp.window.pseudo())
hl.bind(mainMod .. " + J", hl.dsp.layout("togglesplit"))

hl.bind(mainMod .. " + W", hl.dsp.exec_cmd("~/.config/hypr/wallpaper-picker.sh"))

--Apps
hl.bind(mainMod .. " + Z", hl.dsp.exec_cmd("flatpak run app.zen_browser.zen"))
hl.bind(mainMod .. " + M", hl.dsp.exec_cmd("spotify"))
hl.bind(mainMod .. " + l", hl.dsp.exec_cmd("ghostty -e btop"))
--Notifi
hl.bind(mainMod .. " + N",         hl.dsp.exec_cmd("swaync-client -t -sw"))
hl.bind(mainMod .. " + SHIFT + N", hl.dsp.exec_cmd("swaync-client -d -sw"))

--movement between tabs
hl.bind(mainMod .. " + left",  hl.dsp.focus({ direction = "left" }))
hl.bind(mainMod .. " + right", hl.dsp.focus({ direction = "right" }))
hl.bind(mainMod .. " + up",    hl.dsp.focus({ direction = "up" }))
hl.bind(mainMod .. " + down",  hl.dsp.focus({ direction = "down" }))

--Workspaces
for i = 1, 10 do
    local key = i % 10
    hl.bind(mainMod .. " + " .. key,         hl.dsp.focus({ workspace = i }))
    hl.bind(mainMod .. " + SHIFT + " .. key, hl.dsp.window.move({ workspace = i }))
end

hl.bind(mainMod .. " + S",         hl.dsp.workspace.toggle_special("magic"))
hl.bind(mainMod .. " + SHIFT + S", hl.dsp.window.move({ workspace = "special:magic" }))

hl.bind(mainMod .. " + mouse_down", hl.dsp.focus({ workspace = "e+1" }))
hl.bind(mainMod .. " + mouse_up",   hl.dsp.focus({ workspace = "e-1" }))

hl.bind(mainMod .. " + mouse:272", hl.dsp.window.drag(),   { mouse = true })
hl.bind(mainMod .. " + mouse:273", hl.dsp.window.resize(), { mouse = true })

--Opacity (floor 0.1, ceiling 1.0)
hl.bind(mainMod .. " + period", hl.dsp.exec_cmd("~/.config/hypr/scripts/opacity.sh down"), { repeating = true })
hl.bind(mainMod .. " + comma",  hl.dsp.exec_cmd("~/.config/hypr/scripts/opacity.sh up"),   { repeating = true })
hl.bind(mainMod .. " + SHIFT + period", hl.dsp.exec_cmd("~/.config/hypr/scripts/opacity.sh inactive down"), { repeating = true })
hl.bind(mainMod .. " + SHIFT + comma",  hl.dsp.exec_cmd("~/.config/hypr/scripts/opacity.sh inactive up"),   { repeating = true })

hl.bind("XF86AudioRaiseVolume", hl.dsp.exec_cmd("wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+"), { locked = true, repeating = true })
hl.bind("XF86AudioLowerVolume", hl.dsp.exec_cmd("wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-"),      { locked = true, repeating = true })
hl.bind("XF86AudioMute",        hl.dsp.exec_cmd("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle"),     { locked = true, repeating = true })
hl.bind("XF86AudioMicMute",     hl.dsp.exec_cmd("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle"),   { locked = true, repeating = true })
hl.bind("XF86MonBrightnessUp",  hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%+"),                  { locked = true, repeating = true })
hl.bind("XF86MonBrightnessDown",hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%-"),                  { locked = true, repeating = true })

hl.bind("XF86AudioNext",  hl.dsp.exec_cmd("playerctl next"),       { locked = true })
hl.bind("XF86AudioPause", hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })
hl.bind("XF86AudioPlay",  hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })
hl.bind("XF86AudioPrev",  hl.dsp.exec_cmd("playerctl previous"),   { locked = true })


--------------------------------
---- WINDOWS AND WORKSPACES ----
--------------------------------

local suppressMaximizeRule = hl.window_rule({
    name  = "suppress-maximize-events",
    match = { class = ".*" },
    suppress_event = "maximize",
})

hl.window_rule({
    name  = "fix-xwayland-drags",
    match = {
        class      = "^$",
        title      = "^$",
        xwayland   = true,
        float      = true,
        fullscreen = false,
        pin        = false,
    },
    no_focus = true,
})

hl.window_rule({
    name  = "move-hyprland-run",
    match = { class = "hyprland-run" },
    move  = "20 monitor_h-120",
    float = true,
})

-- Ghostty already draws its own rim, so don't give it a second one
hl.window_rule({ name = "ghostty-own-rim", match = { class = "com.mitchellh.ghostty" }, border_size = 0 })

-- Prism glass is only for the terminal
hl.window_rule({ name = "prism-only-terminal", match = { class = "negative:^com\\.mitchellh\\.ghostty$" }, no_blur = true })

-- Dolphin has its own glass theme; don't fade the whole window, pictures included
hl.window_rule({ name = "dolphin-solid-pictures", match = { class = "org.kde.dolphin" }, opacity = "1.0 override 1.0 override" })

hl.window_rule({
    name    = "dashboard",
    match   = { class = "dev.cristian.dashboard" },
    float   = true,
    size    = "760 424",
    move    = "monitor_w-772 52",  -- under the floating bar: 12px from the right, 8+36+8 from the top
    rounding = 16,
    pin     = true,
})

-- The network menu (click the Wi-Fi icon), in the same place as the dashboard
hl.window_rule({
    name     = "network-menu",
    match    = { class = "dev.cristian.network" },
    float    = true,
    size     = "560 420",
    move     = "monitor_w-572 52",
    rounding = 16,
})

-- Blur whatever is behind Waybar so the bar looks like frosted / liquid glass.
-- ignore_alpha: the see-through rounded corners don't get blurred.
hl.layer_rule({
    name  = "waybar-glass",
    match = { namespace = "^waybar$" },
    blur  = false, -- (it would be the terminal's prism)
    ignore_alpha = 0.1,
})

-- Blur the whole screen behind the power menu (wlogout) so it looks like glass.
hl.layer_rule({
    name  = "wlogout-glass",
    match = { namespace = "^logout_dialog$" },
    blur  = false, -- (it would be the terminal's prism)
})

-- Blur behind the notification center and notification popups (swaync) so they look like glass.
hl.layer_rule({
    name  = "swaync-glass",
    match = { namespace = "^swaync-(control-center|notification-window)$" },
    blur  = false, -- (it would be the terminal's prism)
    ignore_alpha = 0.1,
})

-- Private extras for this computer, if there are any
local extra = os.getenv("HOME") .. "/.config/hypr-local.lua"
local f = io.open(extra)
if f then
    f:close()
    local ok, err = pcall(dofile, extra)
    if not ok then hl.notification.create({ text = tostring(err), timeout = 10000 }) end
end
