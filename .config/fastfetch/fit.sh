#!/bin/sh
# Runs fastfetch with a layout that fits the window.
#   fit.sh CONFIG [COLUMNS LINES]
config=$1
cols=${2:-$(tput cols)}
rows=${3:-$(tput lines)}
short=title:separator:os:kernel:uptime:packages:shell:wm:cpu:memory:disk:battery

if [ "$cols" -ge 96 ] && [ "$rows" -ge 26 ]; then      # everything, big logo
    exec fastfetch --config "$config"
elif [ "$cols" -ge 72 ] && [ "$rows" -ge 26 ]; then     # everything, small logo
    exec fastfetch --config "$config" --logo-type builtin --logo arch_small
elif [ "$cols" -ge 67 ] && [ "$rows" -ge 15 ]; then     # main things, small logo
    exec fastfetch --config "$config" --logo-type builtin --logo arch_small --structure "$short"
elif [ "$rows" -ge 15 ]; then                           # main things, no logo
    exec fastfetch --config "$config" --logo none --structure "$short"
else                                                    # very small window
    exec fastfetch --config "$config" --logo none --structure title:os:memory:battery
fi
