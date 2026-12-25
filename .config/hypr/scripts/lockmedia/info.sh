#!/usr/bin/env bash
# Lock-screen labels: song title, "artist - album", or a button icon.
# Usage: info.sh title|artist|playpause|shuffle|repeat
#        info.sh next-repeat   switch repeat: off -> all -> one song -> off

# The lock screen reads < > & as formatting, so swap them for safe versions
escape() { sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g'; }
# Cut long names so they fit in the card
cut_to() { awk -v n="$1" '{ if (length($0) > n) print substr($0, 1, n - 1) "…"; else print }'; }

case "$1" in
    title)
        t=$(playerctl metadata --format '{{title}}' 2>/dev/null)
        [ -n "$t" ] || t="Nothing playing"
        echo "$t" | cut_to 28 | escape ;;
    artist)
        playerctl metadata --format '{{artist}} - {{album}}' 2>/dev/null |
            sed -e 's/^ - //' -e 's/ - $//' | cut_to 32 | escape ;;
    playpause)
        if [ "$(playerctl status 2>/dev/null)" = "Playing" ]; then echo ""; else echo ""; fi ;;
    shuffle)    # faded when off, like in the notification center
        if [ "$(playerctl shuffle 2>/dev/null)" = "On" ]; then echo ""; else echo "<span alpha='50%'></span>"; fi ;;
    repeat)
        case "$(playerctl loop 2>/dev/null)" in
            Playlist) echo "" ;;
            Track) echo " 1" ;;
            *) echo "<span alpha='50%'></span>" ;;
        esac ;;
    next-repeat)
        case "$(playerctl loop 2>/dev/null)" in
            None) playerctl loop Playlist ;;
            Playlist) playerctl loop Track ;;
            *) playerctl loop None ;;
        esac ;;
esac
