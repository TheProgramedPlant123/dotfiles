#!/usr/bin/python3
"""Music bars for the lock screen, drawn like cava in the terminal.

Runs cava while the lock screen is up and keeps the newest frame in a small
file that bars.sh reads: rows of block characters (hyprlock.conf sets the
color and how see-through they are). Stops once hyprlock is gone.
"""
import fcntl
import os
import select
import subprocess
import threading

DIR = os.path.dirname(os.path.realpath(__file__))
RUN = os.environ.get("XDG_RUNTIME_DIR", "/tmp")
OUT = f"{RUN}/lock-cava.txt"
ROWS = 29                # rows of text that fill the screen (line_height closes the gaps)
BLOCKS = " ▁▂▃▄▅▆▇█"     # 8 steps per row (ascii_max_range in cava.conf = ROWS * 8)


def stop_with_hyprlock(cava):
    try:
        pid = subprocess.run(["pgrep", "-ox", "hyprlock"], stdout=subprocess.PIPE, text=True).stdout
        select.select([os.pidfd_open(int(pid))], [], [])     # sleeps until hyprlock is gone
    except (OSError, ValueError):
        pass        # already gone
    cava.terminate()


lock = open(f"{RUN}/lock-cava.lock", "w")
try:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)     # only one copy at a time
except OSError:
    raise SystemExit

cava = subprocess.Popen(["cava", "-p", f"{DIR}/cava.conf"], stdout=subprocess.PIPE, text=True)
threading.Thread(target=stop_with_hyprlock, args=(cava,), daemon=True).start()
last = None
for line in cava.stdout:
    if line == last:
        continue
    last = line
    bars = [int(v) for v in line.strip().split(";") if v]
    rows = []
    for row in reversed(range(ROWS)):
        cells = (BLOCKS[min(max(v - row * 8, 0), 8)] * 2 for v in bars)
        rows.append(" ".join(cells))
    with open(OUT + ".new", "w") as f:
        # no sound: a single space, which tells bars.sh to rest
        f.write("<span line_height='0.96'>" + "\n".join(rows) + "</span>" if any(bars) else " ")
    os.replace(OUT + ".new", OUT)
if os.path.exists(OUT):
    os.remove(OUT)
