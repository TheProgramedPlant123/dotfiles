#!/bin/bash
WALLPAPER_DIR="$HOME/Pictures/Wallpapers/Wallpapers"

images=("$WALLPAPER_DIR"/*)
ROW=$(
    for img in "${images[@]}"; do
        name="${img##*/}"
        printf '%s\0icon\x1fthumbnail://%s\n' "${name%.*}" "$img"
    done | rofi -dmenu -show-icons -format i -p "Wallpaper"
)

# ROW is empty after Escape, and -1 for typed text that isn't in the list
if [ "${ROW:--1}" -ge 0 ]; then
    IMG="${images[ROW]}"

    RES=$(hyprctl monitors -j | grep -m1 '"width"' | grep -o '[0-9]*')
    HEIGHT=$(hyprctl monitors -j | grep -m1 '"height"' | grep -o '[0-9]*')
    RAND_X=$((RANDOM % RES))
    RAND_Y=$((RANDOM % HEIGHT))

    # While "changing" exists the top bar keeps its old glass; the "grow" file
    # below tells it to spread the new wallpaper in the same growing circle.
    GLASS="$HOME/.cache/liquid"
    mkdir -p "$GLASS"
    echo $$ > "$GLASS/changing"

    awww img "$IMG" \
        --transition-type grow \
        --transition-pos "$RAND_X,$RAND_Y" \
        --transition-duration 3 \
        --transition-fps 60

    # in one go, so nothing ever reads half a picture
    NEW="$HOME/Pictures/wallpaper.jpg.$$"
    cp "$IMG" "$NEW" && mv "$NEW" "$HOME/Pictures/wallpaper.jpg" || rm -f "$NEW"
    echo "$RAND_X $RAND_Y 3" > "$GLASS/grow"   # circle centre and seconds

    # When the animation is over, the bar draws its new glass
    # (unless another wallpaper was picked in the meantime)
    (
        sleep 3.3
        if [ "$(cat "$GLASS/changing" 2>/dev/null)" = "$$" ]; then
            rm "$GLASS/changing"
        fi
    ) &

    # The rest is only for a hyprlock.conf that uses "color = rgb(...)" somewhere
    grep -q 'color = rgb([0-9A-Fa-f]\{6\})' ~/.config/hypr/hyprlock.conf || exit 0

    # Extract dominant color and update hyprlock colors
    HEX=$(convert "$HOME/Pictures/wallpaper.jpg" -resize 1x1 -depth 8 txt:- | grep -oE '#[0-9A-Fa-f]{6}' | head -1)
    HEX=${HEX#\#}  # strip the leading #

    # Convert hex to "rgb(RRGGBB)" format hyprlock uses
    sed -i "s/color = rgb([0-9A-Fa-f]\{6\})/color = rgb($HEX)/g" ~/.config/hypr/hyprlock.conf
fi