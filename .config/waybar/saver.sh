#!/usr/bin/env bash
# The leaf in the bar: shows whether power saver mode is on. "saver.sh toggle" switches it.
name=org.freedesktop.UPower.PowerProfiles path=/org/freedesktop/UPower/PowerProfiles
if [ "$1" = toggle ]; then
    [ "$(powerprofilesctl get)" = power-saver ] && exec powerprofilesctl set balanced
    exec powerprofilesctl set power-saver
fi
show() {
    if [ "$(powerprofilesctl get 2>/dev/null)" = power-saver ]; then
        echo '{"text": "󰌪", "class": "on", "tooltip": "Power saver is on"}'
    else
        echo '{"text": "󰌪", "class": "off", "tooltip": "Power saver is off"}'
    fi
}
show
# it waits here without using the processor, until the mode changes
gdbus monitor --system --dest $name --object-path $path | while read -r line; do
    case $line in *ActiveProfile*) show ;; esac
done
