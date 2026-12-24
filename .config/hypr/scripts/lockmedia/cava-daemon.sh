#!/usr/bin/env bash
# Runs cava while the lock screen is up and keeps the newest frame,
# turned into bar characters, in a small file that bars.sh reads.
# Stops by itself once hyprlock is gone.

DIR="$HOME/.config/hypr/scripts/lockmedia"
RUN="${XDG_RUNTIME_DIR:-/tmp}"
OUT="$RUN/lock-cava.txt"

# Only one copy at a time
exec 9>"$RUN/lock-cava.lock"
flock -n 9 || exit 0

cava -p "$DIR/cava.conf" | awk -v out="$OUT" '
    BEGIN { split("▁ ▂ ▃ ▄ ▅ ▆ ▇ █", bar, " ") }
    {
        n = split($0, v, ";"); s = ""
        for (i = 1; i <= n; i++) if (v[i] != "") s = s bar[v[i] + 1]
        print s > out; close(out)
    }' &

while pgrep -x hyprlock >/dev/null; do sleep 1; done

pkill -f "cava -p $DIR/cava.conf"
rm -f "$OUT"
