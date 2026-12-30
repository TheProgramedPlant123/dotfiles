#!/usr/bin/env bash
# Loads the swipesync plug-in (lets the Waybar bubble follow a swipe).
# Builds it first if it's missing or Hyprland was updated (takes a few seconds).
cd "$(dirname "$(readlink -f "$0")")" || exit 1
# Packages carry the date they were made, not installed, so "make" alone can miss
# a new Hyprland: also build when its version file isn't the one from last time.
NEW=/usr/include/hyprland/src/version.h SEEN="$HOME/.cache/swipesync-version.h"
cmp -s "$NEW" "$SEEN" && AGAIN="" || AGAIN="-B"
make -s $AGAIN >"${XDG_RUNTIME_DIR:-/tmp}/swipesync-build.log" 2>&1 || { hyprctl notify 0 6000 0 "swipesync didn't build; the bubble will slide after a swipe instead"; exit 1; }
[ -z "$AGAIN" ] || cp "$NEW" "$SEEN"
hyprctl plugin list | grep -q "Plugin swipesync " || hyprctl plugin load "$PWD/swipesync.so"
