# Waybar dashboard

A small Textual app in a floating ghostty window, opened from a Waybar icon.
Panels: System (fastfetch), Weather (Salt Lake City, Open-Meteo, cached for
offline use), Daily integral (links to dailyintegral.com) and Media
(playerctl controls + a cava visualizer).

Needs: `python`, `fastfetch`, `playerctl`, `cava`, `ghostty`, a Nerd Font.

## Setup

```sh
cd ~/.config/dashboard
python -m venv .venv
.venv/bin/pip install -r requirements.txt
```

`toggle.sh` opens the dashboard, or closes it if it's already open.

## Waybar

Add `"custom/dashboard"` to a modules list, plus:

```jsonc
"custom/dashboard": {
    "format": "󰕮 ",
    "tooltip-format": "Dashboard",
    "on-click": "~/.config/dashboard/toggle.sh",
},
```

## Hyprland (Lua config)

```lua
hl.window_rule({
    name    = "dashboard",
    match   = { class = "dev.cristian.dashboard" },
    float   = true,
    size    = "760 424",
    move    = "monitor_w-760 24",
    rounding = 0,
    pin     = true,
})
```

Press `q` (or `Esc`) inside the dashboard to close it.

Click a panel's title line (or press `1`–`4`) to fold it away; the window
shrinks to fit and remembers which panels were folded.
