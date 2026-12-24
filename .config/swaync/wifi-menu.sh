#!/usr/bin/env bash
# Open the Wi-Fi dropdown, or close it if it's already open.
# The arrow next to the Wi-Fi button in the notification center runs this.

DIR="$(dirname "$(readlink -f "$0")")"
APP="$DIR/wifi_menu.py"

# pkill succeeds only if it found (and closed) an open dropdown.
if pkill -f "^python3 $APP"; then
    exit 0
fi

# gtk4-layer-shell has to load before GTK does, so it can float the window
# on top of the notification center.
LD_PRELOAD=/usr/lib/libgtk4-layer-shell.so setsid -f python3 "$APP" >/dev/null 2>&1
