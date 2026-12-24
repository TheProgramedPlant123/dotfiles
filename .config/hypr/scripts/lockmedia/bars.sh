#!/usr/bin/env bash
# Lock-screen label: prints the visualizer bars (starts cava the first time).
DIR="$HOME/.config/hypr/scripts/lockmedia"
OUT="${XDG_RUNTIME_DIR:-/tmp}/lock-cava.txt"

start_cava() {
    # Close every file the lock screen handed to this script first.
    # The lock screen waits for those to close before it shows the label's
    # text, so if cava kept them open the bars (and the lock screen) would hang.
    for fd in /proc/$BASHPID/fd/*; do
        n=${fd##*/}
        [ "$n" -gt 2 ] && eval "exec $n>&-" 2>/dev/null
    done
    exec setsid "$DIR/cava-daemon.sh" </dev/null >/dev/null 2>&1
}

if ! pgrep -f "lockmedia/cava-daemon.sh" >/dev/null; then
    start_cava &
fi
cat "$OUT" 2>/dev/null
