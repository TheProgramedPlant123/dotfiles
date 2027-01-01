#!/bin/bash
# Turns the terminal's prism glass on or off, and remembers it: prism.sh [on|off]
FILE="$HOME/.cache/hypr_prism"
case "$1" in
    on) NEW=1 ;;
    off) NEW=0 ;;
    *) [ "$(cat "$FILE" 2>/dev/null)" = 0 ] && NEW=1 || NEW=0 ;;
esac
echo $NEW >"$FILE"
[ $NEW = 1 ] && ON=true || ON=false
hyprctl eval "hl.config({ decoration = { blur = { enabled = $ON } } })"
