#!/usr/bin/env bash
# Open the dashboard, or close it if it's already open.
# Waybar runs this when you click the dashboard icon.

DIR="$HOME/.config/dashboard"
APP="$DIR/app.py"
PYTHON="$DIR/.venv/bin/python"
CLASS="dev.cristian.dashboard"

# pkill succeeds only if it found (and closed) a running dashboard.
# The ^ means "command starts with", so it only matches the dashboard's own
# ghostty window or Python — never an editor or shell that mentions app.py.
# Matching the ghostty window too means a second click closes it even while
# it's still starting up.
if pkill -f "^ghostty --class=$CLASS " || pkill -f "^$PYTHON $APP"; then
    exit 0
fi

# Otherwise start a new ghostty window running the app.
# The class name is what the Hyprland window rule matches on.
ghostty --class="$CLASS" --title=Dashboard \
    --gtk-single-instance=false \
    -e "$PYTHON" "$APP" >/dev/null 2>&1 &
disown
