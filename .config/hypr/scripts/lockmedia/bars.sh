#!/usr/bin/env bash
# Lock-screen label: prints the newest music bars (starts bars-daemon.py the first time).
DIR="$HOME/.config/hypr/scripts/lockmedia"
OUT="${XDG_RUNTIME_DIR:-/tmp}/lock-cava.txt"

start_bars() {
    # Close every file the lock screen handed to this script first.
    # The lock screen waits for those to close before it shows the label's
    # text, so if the bars kept them open the lock screen would hang.
    for fd in /proc/$BASHPID/fd/*; do
        n=${fd##*/}
        [ "$n" -gt 2 ] && eval "exec $n>&-" 2>/dev/null
    done
    exec setsid "$DIR/bars-daemon.py" </dev/null >/dev/null 2>&1
}

if [ -s "$OUT" ]; then
    echo "$(<"$OUT")"
else
    start_bars &
    echo " "
fi
