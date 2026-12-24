# dotfiles

My Arch Linux + Hyprland setup, built around an Apple-style "liquid glass" look:
frosted, blurred panels with a bright rim on top, white icons, and color only
where it means something (battery warnings, toggles).

Started from [ViegPhunt's Dotfiles](https://github.com/ViegPhunt/Dotfiles) (MIT)
and changed a lot from there.

## What's in here

| Part | Program | Folder |
| --- | --- | --- |
| Window manager | Hyprland (Lua config) | `.config/hypr/` |
| Top bar | Waybar | `.config/waybar/` |
| Dashboard popup | Textual (Python) app | `.config/dashboard/` |
| Notifications + control center | swaync | `.config/swaync/` |
| Lock screen | hyprlock | `.config/hypr/hyprlock.conf` |
| Bottom dock | nwg-dock-hyprland | `.config/nwg-dock-hyprland/` |
| Logout menu | wlogout | `.config/wlogout/` |
| Terminal | ghostty | `.config/ghostty/` |
| Audio visualizer | cava | `.config/cava/` |
| Launcher | rofi | `.config/rofi/` |
| Shell / prompt | zsh + oh-my-posh | `.zshrc`, `.config/ohmyposh/` |
| Editor | neovim | `.config/nvim/` |

### Highlights

- **Waybar**: one floating glass bar with five workspace pills that cross-fade
  smoothly, plus buttons for the power menu, the dock and the dashboard.
- **Dashboard**: click the icon on the far right of the bar. It has panels for
  system info, the weather, daily integral links and media (playerctl controls,
  Spotify volume, a seek bar and cava bars). Click a panel's title or press
  `1`–`4` to fold it. Details are in [`.config/dashboard/README.md`](.config/dashboard/README.md).
- **Lock screen**: the normal clock and wallpaper, with a glass password pill
  and a music card behind it. The card's background is the blurred album
  cover, and it has live cava bars and clickable play/pause/skip.
- **Notifications**: a glass control center with a built-in Wi-Fi menu
  (`wifi_menu.py`) that asks for the password when a network is locked.
- **Dock**: turn it on and off from the Waybar dock button. Right-click that
  button to drag your pinned apps into a new order.
- **Opacity keys**: change how see-through windows are, live, and keep the
  setting after a reload.

## Keybindings

`Super` is the Windows key.

| Keys | Action |
| --- | --- |
| `Super + Q` | Terminal (ghostty) |
| `Super + R` | App launcher (rofi) |
| `Super + E` | File manager |
| `Super + C` | Close window |
| `Super + V` | Toggle floating |
| `Super + Escape` | Logout menu (lock / suspend / shutdown / reboot / logout) |
| `Super + N` / `Super + Shift + N` | Notification center / Do Not Disturb |
| `Super + W` | Wallpaper picker |
| `Super + 1`–`0` | Go to workspace |
| `Super + Shift + 1`–`0` | Move window to workspace |
| `Super + S` / `Super + Shift + S` | Scratchpad / send window to it |
| `Super + .` / `Super + ,` | Windows more / less see-through |
| `Super + Shift + .` / `Super + Shift + ,` | Same, for unfocused windows only |
| `Super + arrows` | Move focus |
| `Super + drag` (left / right mouse) | Move / resize window |

## Install

> These are my personal configs. They have my paths (`/home/cristian/...`),
> my monitor and my apps in them, so read them before you copy them.

1. Install the packages. On Arch:

   ```sh
   sudo pacman -S hyprland hyprlock hypridle waybar swaync rofi ghostty cava \
       playerctl brightnessctl fastfetch python stow ttf-jetbrains-mono-nerd
   yay -S wlogout nwg-dock-hyprland awww
   ```

   For the full app list I started from, see `.config/viegphunt/install_archpkg.sh`.

2. Clone the repo and link the configs into place with
   [GNU Stow](https://www.gnu.org/software/stow/). **Move your existing
   `~/.config/<app>` folders out of the way first**, because Stow won't
   overwrite them.

   ```sh
   git clone https://github.com/TheProgramedPlant123/dotfiles ~/Dotfiles
   cd ~/Dotfiles
   stow .
   ```

3. Set up the dashboard's Python environment:

   ```sh
   cd ~/.config/dashboard
   python -m venv .venv
   .venv/bin/pip install -r requirements.txt
   ```

4. Log out and back in to Hyprland.

## License

MIT. See [LICENSE](LICENSE). The original copyright belongs to ViegPhunt.
