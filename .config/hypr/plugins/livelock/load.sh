#!/bin/bash
# Loads the livelock plug-in (the wallpaper keeps moving on the lock screen).
# Builds it first if it's missing or Hyprland was updated (takes a few seconds).
# Without it the lock screen simply shows the still picture.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
NEW=/usr/include/hyprland/src/version.h SEEN="$HOME/.cache/livelock-version.h"
cmp -s "$NEW" "$SEEN" && AGAIN="" || AGAIN="-B"
make -s $AGAIN >"${XDG_RUNTIME_DIR:-/tmp}/livelock-build.log" 2>&1 || { hyprctl notify 0 6000 0 "livelock didn't build; the lock screen will show a still picture"; exit 1; }
[ -z "$AGAIN" ] || cp "$NEW" "$SEEN"
hyprctl plugin list | grep -q "Plugin livelock " || hyprctl plugin load "$PWD/livelock.so"
