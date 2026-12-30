#!/bin/bash
# Lock-screen wallpaper: prints the picture, or an empty one while a moving
# wallpaper shows through from behind (plugins/livelock says when it does).
read -r live 2>/dev/null < "${XDG_RUNTIME_DIR:-/tmp}/lock-live"
if [ -n "$live" ] && [ "$live" = "$HYPRLAND_INSTANCE_SIGNATURE" ]; then
    echo "$HOME/.config/hypr/scripts/lockmedia/no-clock.png"
else
    echo "$HOME/Pictures/wallpaper.jpg"
fi
