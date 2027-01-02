# dotfiles

My Arch Linux + Hyprland setup, built around an Apple-style "liquid glass" look:
frosted, blurred panels with a bright rim on top, white icons, and color only
where it means something (battery warnings, toggles).

This setup is built on top of
**[ViegPhunt's Dotfiles](https://github.com/ViegPhunt/Dotfiles)** by Viet Phung.
Big thanks to them for the starting point. See [Credits](#credits) below.

## What's in here

| Part | Program | Folder |
| --- | --- | --- |
| Window manager | Hyprland (Lua config) | `.config/hypr/` |
| Top bar | Waybar | `.config/waybar/` |
| Dashboard popup | Textual (Python) app | `.config/dashboard/` |
| Notifications + control center | swaync | `.config/swaync/` |
| Lock screen | hyprlock | `.config/hypr/hyprlock.conf` |
| Logout menu | wlogout | `.config/wlogout/` |
| Terminal | ghostty | `.config/ghostty/` |
| Audio visualizer | cava | `.config/cava/` |
| Launcher | rofi | `.config/rofi/` |
| File manager look | Dolphin + Kvantum | `.config/Kvantum/` |
| Shell / prompt | zsh + oh-my-posh | `.zshrc`, `.config/ohmyposh/` |
| Editor | neovim | `.config/nvim/` |

### Highlights

- **Waybar**: one floating glass bar with five workspace pills that cross-fade
  smoothly, plus a power button, a Wi-Fi icon that opens a network
  menu, and three dots that stretch the glass down when many apps are open.
- **Dashboard**: click the icon on the far right of the bar. It has panels for
  system info, the weather, daily integral links and media (playerctl controls,
  Spotify volume, a seek bar and cava bars). Click a panel's title or press
  `1`–`4` to fold it. Details are in [`.config/dashboard/README.md`](.config/dashboard/README.md).
- **Lock screen**: the normal clock and wallpaper, with a glass password pill
  and a music card behind it. The card's background is the blurred album
  cover, and it has live cava bars and clickable play/pause/skip.
- **Notifications**: a glass control center with a built-in Wi-Fi menu
  (`wifi_menu.py`) that asks for the password when a network is locked.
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
These are my personal configs (my paths, `/home/cristian/...`, monitor and apps). Read them first. Start from Arch with sudo and internet.

```sh
# 1. Packages
sudo pacman -S --needed hyprland hyprlock hypridle waybar swaync rofi ghostty cava awww \
  playerctl brightnessctl fastfetch stow ttf-jetbrains-mono-nerd \
  zsh fzf zoxide eza git curl base-devel wayland-protocols gtk-layer-shell gtk4-layer-shell \
  python python-gobject python-cairo python-pillow python-numpy imagemagick ffmpeg \
  dolphin kvantum hyprpolkitagent batsignal power-profiles-daemon btop pavucontrol networkmanager bluez bluez-utils blueman pipewire-pulse wireplumber
sudo systemctl enable --now NetworkManager bluetooth power-profiles-daemon
systemctl --user enable hypridle hyprpolkitagent

# 2. AUR (installs yay first)
git clone https://aur.archlinux.org/yay.git ~/yay && (cd ~/yay && makepkg -si)
yay -S oh-my-posh-bin wlogout

# 3. Link the configs; existing ones move to ~/old-config
git clone https://github.com/TheProgramedPlant123/dotfiles ~/Dotfiles
cd ~/Dotfiles
mkdir -p ~/.config ~/old-config
for f in .config/* .zshrc .tmux.conf; do [ -e ~/$f ] && [ ! -L ~/$f ] && mv ~/$f ~/old-config/; done
stow .

# 4. Build the parts that don't build themselves
make -C ~/.config/waybar/wsbubble
cd ~/.config/hypr/scripts/lockmedia
make -C lock-activity-src && cp lock-activity-src/lock-activity . && make -C lock-activity-src clean

# 5. Dashboard
cd ~/.config/dashboard
python -m venv .venv && .venv/bin/pip install -r requirements.txt

# 6. Shell and wallpaper
chsh -s /usr/bin/zsh
mkdir -p ~/Pictures   # then save a picture as ~/Pictures/wallpaper.jpg
```
Then log out and into Hyprland.

Optional: `bat neovim tmux` (shell previews, editor), `spotify` (AUR, Super+M), `linux-wallpaperengine-git` (AUR, live wallpapers), Zen Browser from Flatpak (Super+Z), Claude Code (Super+A).

## Credits

- **[ViegPhunt](https://github.com/ViegPhunt) (Viet Phung)**: the original
  [Dotfiles](https://github.com/ViegPhunt/Dotfiles) this repo is forked from.
  The base Hyprland, rofi, ghostty, neovim, zsh / oh-my-posh, tmux and color
  setup, the scripts in `.config/viegphunt/` and the original wlogout icons
  are theirs. Their full commit history is kept in this repo.
- **[cava](https://github.com/karlstav/cava)** by Karl Stavestrand: the shaders
  and themes in `.config/cava/` ship with cava. The Orion shaders are by
  rezky_nightky (credited inside each file). License:
  [`.config/cava/LICENSE-cava`](.config/cava/LICENSE-cava).
- **[Waybar](https://github.com/Alexays/Waybar)**: `waybar_cffi_module.h` in
  `.config/waybar/wsbubble/` is Waybar's plug-in header. License:
  [`.config/waybar/wsbubble/LICENSE-waybar`](.config/waybar/wsbubble/LICENSE-waybar).
- **[Kvantum](https://github.com/tsujan/Kvantum)** by Tsu Jan (Pedram
  Pourang): the Dolphin theme in `.config/Kvantum/ClearGlass/` is a modified
  version of its KvFlat theme. License: GPL-3.0-or-later, in
  [`.config/Kvantum/ClearGlass/LICENSE-kvantum`](.config/Kvantum/ClearGlass/LICENSE-kvantum).

## License

MIT. See [LICENSE](LICENSE). The original work is © 2025 ViegPhunt and my
changes are © 2026 Cristian saputo. Both are under the same MIT license.
Parts copied from other projects keep their own licenses, listed in
[Credits](#credits).
