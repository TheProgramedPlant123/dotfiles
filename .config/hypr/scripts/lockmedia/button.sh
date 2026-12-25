#!/bin/bash
# Runs a media player button on the lock screen: button.sh shuffle|previous|play-pause|next|repeat
# Does nothing while the player is hidden or has only just come back (1 second),
# so the click that wakes the screen can't also skip your song.
STATE="${XDG_RUNTIME_DIR:-/tmp}/lock-activity"
if [ -e "$STATE" ]; then
    [ "$(<"$STATE")" = shown ] || exit 0
    since=$(stat -c %.6Y "$STATE")
    (( ${EPOCHREALTIME/[.,]/} - ${since/[.,]/} > 1000000 )) || exit 0
fi
case "$1" in
    shuffle) playerctl shuffle Toggle ;;
    repeat) "$HOME/.config/hypr/scripts/lockmedia/info.sh" next-repeat ;;
    previous|play-pause|next) playerctl "$1" ;;
esac
