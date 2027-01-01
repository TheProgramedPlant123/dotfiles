#!/usr/bin/env bash
# Open the network menu in a small terminal window, or close it if it's open.
# Waybar runs this when you click the Wi-Fi icon.

CLASS="dev.cristian.network"

# pkill succeeds only if it found (and closed) an open menu. The ^ means
# "command starts with", so it only matches the menu's own window.
if pkill -f "^ghostty --class=$CLASS "; then
    exit 0
fi

# See-through and gray instead of nmtui's blue and red
export NEWT_COLORS='
root=white,default
window=white,default
border=gray,default
shadow=black,default
title=white,default
label=white,default
textbox=white,default
acttextbox=black,lightgray
listbox=lightgray,default
actlistbox=white,default
sellistbox=black,lightgray
actsellistbox=black,white
button=black,lightgray
actbutton=black,white
compactbutton=lightgray,default
checkbox=white,default
actcheckbox=black,white
entry=white,default
disentry=gray,default
roottext=lightgray,default
helpline=lightgray,default
'

# The class name is what the Hyprland window rule matches on.
ghostty --class="$CLASS" --title=Network \
    --gtk-single-instance=false \
    -e nmtui >/dev/null 2>&1 &
disown
