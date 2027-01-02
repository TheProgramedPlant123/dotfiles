#!/usr/bin/env bash
# keep.sh NAME COMMAND...: log to the journal, restart after a crash
name=$1; shift; n=0; since=$SECONDS
while :; do
    systemd-cat -t "$name" "$@"; rc=$?
    case $rc in 0|130|143) exit 0 ;; esac   # quit or stopped on purpose
    echo "$name ended with $rc" | systemd-cat -t keep -p warning
    [ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ] || exit 0
    (( SECONDS - since > 60 )) && { n=0; since=$SECONDS; }
    (( ++n > 3 )) && { hyprctl notify 0 8000 0 "$name keeps crashing; not restarted"; exit 1; }
    sleep 2
done
