#!/bin/bash
# Lock-screen password pill + media player: prints which picture to show.
# hyprlock stands still while this runs, so it never waits for anything:
# glass.py asks for the song and draws in the background, and until it's done
# the previous picture stays. Shows an empty picture while
# $XDG_RUNTIME_DIR/lock-activity says "hidden" (no such file = shown).
DIR="$HOME/.config/hypr/scripts/lockmedia"
CACHE="$HOME/.cache/lockmedia"
read -r live 2>/dev/null < "${XDG_RUNTIME_DIR:-/tmp}/lock-live"
[ -n "$live" ] && [ "$live" = "$HYPRLAND_INSTANCE_SIGNATURE" ] && CACHE+="/live"    # moving wallpaper: other glass
RUN="${XDG_RUNTIME_DIR:-/tmp}"

draw() {
    # Close the files hyprlock handed us, or it would wait for the drawing
    for fd in /proc/$BASHPID/fd/*; do
        n=${fd##*/}
        [ "$n" -gt 2 ] && eval "exec $n>&-" 2>/dev/null
    done
    exec setsid "$DIR/glass.py" panel </dev/null >/dev/null 2>&1
}

now=${EPOCHREALTIME/[.,]/}      # in millionths of a second
last="" at=0 activity="" want=""
{ read -r last; read -r at; } 2>/dev/null < "$RUN/lock-panel"

# A new picture is ignored while the last one is still fading (0.8 s), so keep
# the same answer for 0.95 s. (After a wrong password hyprlock asks more often.)
if [ -e "$last" ] && (( now - at >= 0 && now - at < 950000 )); then
    echo "$last"; exit
fi

read -r activity 2>/dev/null < "$RUN/lock-activity"
# While hidden, only look for a new song every 5 seconds
if [ "$activity" != hidden ] || (( now / 1000000 % 5 == 0 )); then draw & fi
if [ "$activity" = hidden ]; then want="$CACHE/panel-hidden"
else read -r want 2>/dev/null < "$CACHE/panel-now"; fi
[ -e "$want-a.png" ] || { echo "$DIR/no-clock.png"; exit; }     # nothing drawn yet

# Every picture has two names. First answer -a, after that -b: should hyprlock
# have ignored the first one, the second name makes it look again.
case "$last" in
    "$want"-[ab].png) want="$want-b.png" ;;
    *) want="$want-a.png" ;;
esac
[ "$want" = "$last" ] || printf '%s\n%s\n' "$want" "$now" > "$RUN/lock-panel"
echo "$want"
