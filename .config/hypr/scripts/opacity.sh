#!/usr/bin/env bash
# Usage: opacity.sh [inactive] up|down|apply
#   opacity.sh up            focused window more solid (and notifications with it)
#   opacity.sh inactive down unfocused windows more see-through
# "apply" re-applies the saved value without changing it.

if [ "$1" = "inactive" ]; then
    TARGET="inactive"
    STATE_FILE="$HOME/.cache/hypr_inactive_opacity"
    DEFAULT="0.5"
    shift
else
    TARGET="active"
    STATE_FILE="$HOME/.cache/hypr_opacity"
    DEFAULT="1.0"
fi
STEP="0.1"
MIN="0.1"
MAX="1.0"

# Load current value, or the default if there's no saved one yet
current="$(cat "$STATE_FILE" 2>/dev/null || echo "$DEFAULT")"

if [ "$1" = "down" ]; then
    new=$(awk -v c="$current" -v s="$STEP" -v m="$MIN" \
        'BEGIN { v = c - s; if (v < m) v = m; printf "%.2f", v }')
elif [ "$1" = "up" ]; then
    new=$(awk -v c="$current" -v s="$STEP" -v m="$MAX" \
        'BEGIN { v = c + s; if (v > m) v = m; printf "%.2f", v }')
else
    new="$current"
fi

echo "$new" > "$STATE_FILE"
hyprctl eval "hl.config({ decoration = { ${TARGET}_opacity = $new } })"

# Only the focused window's opacity is shared with swaync below.
[ "$TARGET" = "active" ] || exit 0

# Background matches a ghostty window at this opacity.
ghostty=$(awk -F= '/^background-opacity/ { gsub(/ /, "", $2); print $2; exit }' \
    "$HOME/.config/ghostty/config" 2>/dev/null)
alpha=$(awk -v w="$new" -v g="${ghostty:-1}" 'BEGIN { printf "%.2f", w * g }')

# swaync (notification popups and the notification center) gets the same background.
cat > "$HOME/.config/swaync/opacity.css" <<CSS
/* Written by ~/.config/hypr/scripts/opacity.sh — changes with your opacity keys */
.control-center,
.notification-row .notification-background .notification,
.widget-mpris .widget-mpris-player {
    background-color: rgba(30, 30, 46, $alpha);
}
CSS
swaync-client --reload-css >/dev/null 2>&1 &
