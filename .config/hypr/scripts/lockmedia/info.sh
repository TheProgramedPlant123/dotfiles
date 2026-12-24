#!/usr/bin/env bash
# Lock-screen labels: song title, artist, or the play/pause icon.
# Usage: info.sh title|artist|playpause

# The lock screen reads < > & as formatting, so swap them for safe versions
escape() { sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g'; }
# Cut long names so they fit in the card
cut_to() { awk -v n="$1" '{ if (length($0) > n) print substr($0, 1, n - 1) "…"; else print }'; }

case "$1" in
    title)
        t=$(playerctl metadata --format '{{title}}' 2>/dev/null)
        [ -n "$t" ] || t="Nothing playing"
        echo "$t" | cut_to 30 | escape ;;
    artist)
        playerctl metadata --format '{{artist}}' 2>/dev/null | cut_to 34 | escape ;;
    playpause)
        if [ "$(playerctl status 2>/dev/null)" = "Playing" ]; then echo "󰏤"; else echo "󰐊"; fi ;;
esac
