#!/usr/bin/env bash
# Starts (or restarts) the 3-finger wallpaper swipe; builds it first if needed.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
make -s wallswipe >"${XDG_RUNTIME_DIR:-/tmp}/wallswipe-build.log" 2>&1 ||
    { hyprctl notify 0 6000 0 "wallswipe didn't build; the wallpaper swipe is off"; exit 1; }
pkill -u "$UID" -x wallswipe && sleep 0.2
exec ./wallswipe
