#!/usr/bin/env bash
# The bottom app dock.
#   dock.sh start    start it at login, if it's turned on
#   dock.sh toggle   turn it on/off (the Waybar dock button runs this)
#   dock.sh status   what the Waybar button shows
# On/off is remembered in ~/.cache/dock_enabled.

STATE="$HOME/.cache/dock_enabled"
DIR="$HOME/.config/nwg-dock-hyprland"

enabled() { [ "$(cat "$STATE" 2>/dev/null || echo on)" = "on" ]; }
running() { pgrep -x nwg-dock-hyprla >/dev/null; }   # process names are cut to 15 letters

launch() {
    # -r stay open  -x windows make room for it  -nolauncher no app-grid button
    # -i icon size  -mb gap above the bottom of the screen
    # (its style is ~/.config/nwg-dock-hyprland/style.css, found automatically)
    # gray.so turns the app icons gray (rebuild it with: make)
    setsid env LD_PRELOAD="$DIR/gray.so" nwg-dock-hyprland -r -x -nolauncher -i 22 -mb 8 \
        >/dev/null 2>&1 &
}

case "$1" in
    start)
        enabled && ! running && launch ;;
    toggle)
        if running; then
            pkill -x nwg-dock-hyprla
            echo off > "$STATE"
        else
            echo on > "$STATE"
            launch
        fi
        pkill -RTMIN+9 waybar   # refresh the Waybar button
        ;;
    status)
        if enabled; then
            echo '{"text": "󱂩", "class": "on", "tooltip": "Dock: on (click to hide, right-click to reorder)"}'
        else
            echo '{"text": "󱂩", "class": "off", "tooltip": "Dock: off (click to show, right-click to reorder)"}'
        fi ;;
esac
