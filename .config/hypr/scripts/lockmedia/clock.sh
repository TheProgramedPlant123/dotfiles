#!/bin/bash
# Lock-screen clock: prints which picture to show.
# hyprlock stands still while this runs (typing too), and drawing a clock takes
# 1-2 seconds, so glass.py draws in the background: the next minute's picture is
# made during the last 15 seconds of this one. Until a picture is ready the old
# one stays.
DIR="$HOME/.config/hypr/scripts/lockmedia"
CACHE="$HOME/.cache/lockmedia"
read -r live 2>/dev/null < "${XDG_RUNTIME_DIR:-/tmp}/lock-live"
[ -n "$live" ] && [ "$live" = "$HYPRLAND_INSTANCE_SIGNATURE" ] && CACHE+="/live"    # moving wallpaper: other glass
WALL="$HOME/Pictures/wallpaper.jpg"
SHOWN="${XDG_RUNTIME_DIR:-/tmp}/lock-clock"

draw() {
    # Close the files hyprlock handed us, or it would wait for the drawing
    for fd in /proc/$BASHPID/fd/*; do
        n=${fd##*/}
        [ "$n" -gt 2 ] && eval "exec $n>&-" 2>/dev/null
    done
    exec setsid "$DIR/glass.py" clock "$1" </dev/null >/dev/null 2>&1
}

# is there a picture for this minute, newer than the wallpaper and glass.py?
ready() { [ "$CACHE/clock-$1.png" -nt "$WALL" ] && [ "$CACHE/clock-$1.png" -nt "$DIR/glass.py" ]; }

lock="" pic=""
{ read -r lock; read -r pic; } 2>/dev/null < "$SHOWN"
[ "$lock" = "$PPID" ] && [ -e "$pic" ] || pic="$DIR/no-clock.png"    # nothing shown yet

printf -v now '%(%H%M %-S)T' -1
if ready "${now% *}"; then
    new="$CACHE/clock-${now% *}.png"
    [ "$new" = "$pic" ] || printf '%s\n%s\n' "$PPID" "$new" > "$SHOWN"
    pic="$new"
    if (( ${now#* } >= 45 )); then
        printf -v next '%(%H%M)T' $((EPOCHSECONDS + 60))
        ready "$next" || draw "$next" &
    fi
else
    draw "${now% *}" &
fi
echo "$pic"
