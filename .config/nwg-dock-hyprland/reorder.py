#!/usr/bin/env python3
"""Glass popup for putting the dock's pinned apps in order.

Opened by right-clicking the dock button on Waybar (right-click again to close).
Drag an app sideways, or use the arrows under it. The dock updates right away.
Esc or "Done" closes it.

The order lives in ~/.cache/nwg-dock-pinned (one app per line, top = left).
"""

import os
import signal
import subprocess
import sys
import warnings
from pathlib import Path

import gi

# GTK 3 calls that newer PyGObject marks as old-fashioned; they still work fine
warnings.filterwarnings("ignore", category=DeprecationWarning)

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GtkLayerShell", "0.1")
from gi.repository import Gdk, Gio, GLib, Gtk, GtkLayerShell  # noqa: E402

PINNED = Path.home() / ".cache/nwg-dock-pinned"
DOCK = Path.home() / ".config/nwg-dock-hyprland/dock.sh"
PIDFILE = Path(os.environ.get("XDG_RUNTIME_DIR", "/tmp")) / "dock-reorder.pid"
ICON_SIZE = 32
# Sits just above the dock: dock height 36 + its 8px gap + 8px space
MARGIN_BOTTOM = 52
DRAG_TARGET = [Gtk.TargetEntry.new("dock-app", Gtk.TargetFlags.SAME_APP, 0)]

CSS = b"""
window {
    background-color: rgba(0, 0, 0, 0.22);
    background-image: linear-gradient(to bottom,
        rgba(0, 0, 0, 0.08),
        rgba(0, 0, 0, 0.00) 30%,
        rgba(0, 0, 0, 0.12));
    border: 1px solid;
    border-color: rgba(255, 255, 255, 0.70) rgba(255, 255, 255, 0.22) rgba(255, 255, 255, 0.42);
    border-radius: 18px;
}
* {
    font-family: "JetBrainsMono Nerd Font";
    font-size: 12px;
    color: #cdd6f4;
}
#hint {
    color: rgba(205, 214, 244, 0.6);
    font-size: 11px;
}
.tile {
    padding: 6px 4px 4px;
    border-radius: 12px;
    border: 1px solid transparent;
}
.tile:hover {
    background-color: rgba(255, 255, 255, 0.10);
    border-color: rgba(255, 255, 255, 0.22);
}
button {
    background: none;
    background-color: rgba(255, 255, 255, 0.06);
    border: 1px solid rgba(255, 255, 255, 0.14);
    border-radius: 8px;
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.15);
    padding: 0 6px;
    min-height: 0;
    min-width: 0;
}
button:hover {
    background-color: rgba(255, 255, 255, 0.16);
}
button:disabled {
    opacity: 0.25;
}
#done {
    padding: 2px 14px;
    color: #94e2d5;
}
"""


def load_pinned() -> list[str]:
    try:
        return [line.strip() for line in PINNED.read_text().splitlines() if line.strip()]
    except OSError:
        return []


def save_pinned(apps: list[str]) -> None:
    PINNED.write_text("".join(app + "\n" for app in apps))


def find_app(name: str):
    """The installed app behind a pinned name (pins are window classes)."""
    for candidate in (name, name.lower()):
        try:
            info = Gio.DesktopAppInfo.new(candidate + ".desktop")
        except TypeError:
            info = None
        if info:
            return info
    for info in Gio.AppInfo.get_all():
        wm_class = info.get_startup_wm_class() if isinstance(info, Gio.DesktopAppInfo) else None
        if wm_class and wm_class.lower() == name.lower():
            return info
    return None


def icon_for(name: str, info) -> Gtk.Image:
    gicon = info.get_icon() if info else None
    if gicon:
        return Gtk.Image.new_from_gicon(gicon, Gtk.IconSize.DIALOG)
    return Gtk.Image.new_from_icon_name("application-x-executable", Gtk.IconSize.DIALOG)


class Reorder(Gtk.Window):
    def __init__(self):
        super().__init__()
        self.apps = load_pinned()
        self.restart_timer = 0

        # A layer surface just above the dock, so it floats like the dock does
        GtkLayerShell.init_for_window(self)
        GtkLayerShell.set_namespace(self, "dockorder")
        GtkLayerShell.set_layer(self, GtkLayerShell.Layer.OVERLAY)
        GtkLayerShell.set_anchor(self, GtkLayerShell.Edge.BOTTOM, True)
        GtkLayerShell.set_margin(self, GtkLayerShell.Edge.BOTTOM, MARGIN_BOTTOM)
        GtkLayerShell.set_keyboard_mode(self, GtkLayerShell.KeyboardMode.ON_DEMAND)

        # See-through background
        visual = self.get_screen().get_rgba_visual()
        if visual:
            self.set_visual(visual)

        style = Gtk.CssProvider()
        style.load_from_data(CSS)
        Gtk.StyleContext.add_provider_for_screen(
            Gdk.Screen.get_default(), style, Gtk.STYLE_PROVIDER_PRIORITY_USER
        )

        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        outer.set_margin_top(10)
        outer.set_margin_bottom(10)
        outer.set_margin_start(14)
        outer.set_margin_end(14)
        self.add(outer)

        hint = Gtk.Label(label="Drag apps or use the arrows to reorder the dock")
        hint.set_name("hint")
        outer.pack_start(hint, False, False, 0)

        self.row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        self.row.set_halign(Gtk.Align.CENTER)
        outer.pack_start(self.row, False, False, 0)

        done = Gtk.Button(label="Done")
        done.set_name("done")
        done.set_halign(Gtk.Align.CENTER)
        done.connect("clicked", lambda *_: self.close_popup())
        outer.pack_start(done, False, False, 0)

        self.connect("key-press-event", self.on_key)
        self.connect("destroy", lambda *_: self.quit())
        self.build_row()

    # ---- the row of apps ----

    def build_row(self):
        for child in self.row.get_children():
            self.row.remove(child)

        if not self.apps:
            self.row.pack_start(Gtk.Label(label="No pinned apps yet — right-click an app in the dock to pin it"), False, False, 0)

        last = len(self.apps) - 1
        for index, name in enumerate(self.apps):
            info = find_app(name)
            label = info.get_display_name() if info else name

            tile = Gtk.EventBox()
            tile.get_style_context().add_class("tile")
            tile.set_tooltip_text(label)
            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
            tile.add(box)

            image = icon_for(name, info)
            image.set_pixel_size(ICON_SIZE)
            box.pack_start(image, False, False, 0)

            arrows = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=3)
            left = Gtk.Button(label="◀")
            right = Gtk.Button(label="▶")
            left.set_sensitive(index > 0)
            right.set_sensitive(index < last)
            left.connect("clicked", lambda _b, i=index: self.move(i, i - 1))
            right.connect("clicked", lambda _b, i=index: self.move(i, i + 1))
            arrows.pack_start(left, False, False, 0)
            arrows.pack_start(right, False, False, 0)
            box.pack_start(arrows, False, False, 0)

            # Drag and drop: drag a tile onto another tile to put it there
            tile.drag_source_set(Gdk.ModifierType.BUTTON1_MASK, DRAG_TARGET, Gdk.DragAction.MOVE)
            if info and info.get_icon():
                tile.drag_source_set_icon_gicon(info.get_icon())
            tile.connect("drag-data-get", self.on_drag_get, index)
            tile.drag_dest_set(Gtk.DestDefaults.ALL, DRAG_TARGET, Gdk.DragAction.MOVE)
            tile.connect("drag-data-received", self.on_drop, index)

            self.row.pack_start(tile, False, False, 0)

        self.row.show_all()

    def on_drag_get(self, _widget, _context, data, _info, _time, index):
        data.set_text(str(index), -1)

    def on_drop(self, _widget, _context, _x, _y, data, _info, _time, index):
        try:
            source = int(data.get_text())
        except (TypeError, ValueError):
            return
        self.move(source, index)

    def move(self, source: int, target: int):
        if source == target or not (0 <= target < len(self.apps)):
            return
        app = self.apps.pop(source)
        self.apps.insert(target, app)
        save_pinned(self.apps)
        self.build_row()
        self.restart_dock_soon()

    # ---- keeping the dock in sync ----

    def restart_dock_soon(self):
        # Wait until you stop clicking for a moment, then reload the dock once
        if self.restart_timer:
            GLib.source_remove(self.restart_timer)
        self.restart_timer = GLib.timeout_add(500, self.restart_dock)

    def restart_dock(self):
        self.restart_timer = 0
        running = subprocess.run(["pgrep", "-x", "nwg-dock-hyprla"], capture_output=True).returncode == 0
        if running:
            subprocess.run(["pkill", "-x", "nwg-dock-hyprla"])
            # Wait for the old dock to go (2 s at most), then start the new one. A separate
            # process does this, so the dock comes back even if this popup closes right now.
            wait = 'for i in $(seq 40); do pgrep -x nwg-dock-hyprla >/dev/null || break; sleep 0.05; done; "$0" start'
            subprocess.Popen(["sh", "-c", wait, str(DOCK)], start_new_session=True)
        return False

    # ---- closing ----

    def on_key(self, _widget, event):
        if event.keyval == Gdk.KEY_Escape:
            self.close_popup()

    def close_popup(self):
        if self.restart_timer:  # don't lose a pending dock reload
            GLib.source_remove(self.restart_timer)
            self.restart_dock()
        self.destroy()

    def quit(self):
        PIDFILE.unlink(missing_ok=True)
        Gtk.main_quit()


def already_open() -> bool:
    """If the popup is already open, close it instead (so the button toggles it)."""
    try:
        pid = int(PIDFILE.read_text())
        # Only if that process really is this popup (not some reused process id)
        if b"reorder.py" not in Path(f"/proc/{pid}/cmdline").read_bytes():
            return False
        os.kill(pid, signal.SIGTERM)
        return True
    except (OSError, ValueError):
        return False


def main():
    if already_open():
        PIDFILE.unlink(missing_ok=True)
        return
    PIDFILE.write_text(str(os.getpid()))
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, lambda: window.close_popup() or False)
    window = Reorder()
    window.show_all()
    try:
        Gtk.main()
    finally:
        PIDFILE.unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
