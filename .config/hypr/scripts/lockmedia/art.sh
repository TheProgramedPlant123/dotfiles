#!/usr/bin/env bash
# Lock-screen images. Prints the path of an image for the current song.
#   art.sh      the cover art
#   art.sh bg   the cover cut to the card's shape, blurred and darkened (card background)
# Covers from the internet (e.g. Spotify) are downloaded once and kept in ~/.cache/lockmedia.
DIR="$HOME/.config/hypr/scripts/lockmedia"
CACHE="$HOME/.cache/lockmedia"; mkdir -p "$CACHE"
BLUR=10   # how blurred the card background is (higher = blurrier)

url=$(playerctl metadata mpris:artUrl 2>/dev/null)
cover=""
case "$url" in
    file://*) cover="${url#file://}"
              [ -e "$cover" ] || printf -v cover '%b' "${cover//%/\\x}" ;;     # %20 means a space
    http*)
        cover="$CACHE/$(printf '%s' "$url" | md5sum | cut -c1-16).jpg"
        # A new song: drop covers, and what was made from them, older than a month
        [ -s "$cover" ] || find "$CACHE" -maxdepth 1 -type f -mtime +30 -regextype posix-extended \
            -regex '.*/[0-9a-f]{16}(\.jpg|-(nc|bg)[0-9]+\.png)' -delete 2>/dev/null
        # Downloaded under another name first, so half a cover is never kept
        [ -s "$cover" ] || { curl -sfL --max-time 2 -o "$cover.$$" "$url" && mv "$cover.$$" "$cover"; } ||
            { rm -f "$cover.$$"; cover=""; } ;;
esac
[ -n "$cover" ] && [ -s "$cover" ] || cover=""

if [ "$1" = "bg" ]; then
    [ -n "$cover" ] || { echo "$DIR/no-art-bg.png"; exit 0; }
    bg="$CACHE/$(printf '%s' "$cover" | md5sum | cut -c1-16)-nc$BLUR.png"
    # Made once per song: fill 356x110 (cropping the middle), blur, and darken
    # with the same color as the notification center's player
    [ -s "$bg" ] || magick "$cover" -resize 356x110^ -gravity center -extent 356x110 \
        -blur 0x$BLUR -fill 'rgb(22,22,26)' -colorize 50% "$bg" 2>/dev/null
    if [ -s "$bg" ]; then echo "$bg"; else echo "$DIR/no-art-bg.png"; fi
else
    if [ -n "$cover" ]; then echo "$cover"; else echo "$DIR/no-art.png"; fi
fi
