#!/bin/bash
WALLPAPER_DIR="$HOME/Pictures/Wallpapers/Wallpapers"

SELECTED_DISPLAY=$(
    for img in "$WALLPAPER_DIR"/*; do
        name=$(basename "$img")
        display_name="${name%.*}"
        echo -en "$display_name\x00icon\x1f$img\n"
    done | rofi -dmenu -show-icons -p "Wallpaper"
)

if [ -n "$SELECTED_DISPLAY" ]; then
    SELECTED=$(ls "$WALLPAPER_DIR" | grep -m1 "^${SELECTED_DISPLAY}\.")

    RES=$(hyprctl monitors -j | grep -m1 '"width"' | grep -o '[0-9]*')
    HEIGHT=$(hyprctl monitors -j | grep -m1 '"height"' | grep -o '[0-9]*')
    RAND_X=$((RANDOM % RES))
    RAND_Y=$((RANDOM % HEIGHT))

    # Paint the top bar's glass into the wallpaper, so the animation below sweeps
    # through the bar too. While "changing" exists the bar itself is see-through.
    GLASS="$HOME/.cache/liquid"
    IMG="$WALLPAPER_DIR/$SELECTED"
    if ~/.config/waybar/liquid.py bar "$IMG"; then
        IMG="$GLASS/wallpaper.png"
        echo $$ > "$GLASS/changing"
        sleep 0.2      # the bar's bubble lets go of the old picture
    fi

    awww img "$IMG" \
        --transition-type grow \
        --transition-pos "$RAND_X,$RAND_Y" \
        --transition-duration 3 \
        --transition-fps 60

    cp "$WALLPAPER_DIR/$SELECTED" "$HOME/Pictures/wallpaper.jpg"

    # When the animation is over, the bar takes its new glass
    # (unless another wallpaper was picked in the meantime)
    (
        sleep 3.3
        if [ "$(cat "$GLASS/changing" 2>/dev/null)" = "$$" ]; then
            mv "$GLASS/bar-next.png" "$GLASS/bar.png"
            rm "$GLASS/changing"
        fi
    ) &

    # Extract dominant color and update hyprlock colors
    HEX=$(convert "$HOME/Pictures/wallpaper.jpg" -resize 1x1 txt:- | grep -oE '#[0-9A-Fa-f]{6}' | head -1)
    HEX=${HEX#\#}  # strip the leading #

    # Convert hex to "rgb(RRGGBB)" format hyprlock uses
    sed -i "s/color = rgb([0-9A-Fa-f]\{6\})/color = rgb($HEX)/g" ~/.config/hypr/hyprlock.conf
fi