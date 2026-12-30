#!/usr/bin/env python3
"""A little raccoon in a trash can, in the top right corner of your terminal.

Every terminal has its own: it stays with that terminal when you switch away.

Click the arrow to bring it out or put it away. Click the raccoon to pet it.
Start:  python3 ~/.config/raccoon/raccoon.py &
Stop:   pkill -f raccoon/raccoon.py
"""

import fcntl
import json
import os
import socket
import sys
import time

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GtkLayerShell", "0.1")
from gi.repository import Gdk, GLib, Gtk, GtkLayerShell  # noqa: E402

import brain  # noqa: E402

CSS = b"""
window { background: transparent; }
#arrow, #can {
    background: rgba(11, 11, 16, 0.94);
    border: 1px solid;
    border-color: rgba(255,255,255,0.55) rgba(255,255,255,0.18)
                  rgba(255,255,255,0.32) rgba(255,255,255,0.28);
    border-radius: 12px;
    color: rgba(255,255,255,0.92);
    font-family: "JetBrainsMono Nerd Font Mono";
    font-size: 13px;
    font-weight: bold;
}
/* the arrow can't be seen until the mouse is on it (it can still be clicked) */
#arrow { padding: 1px 9px; opacity: 0; transition: opacity 0.2s ease; }
#arrow.near { opacity: 1; }
#arrow.hover { opacity: 1; background: rgba(70, 70, 84, 0.94); }
#can { padding: 6px 10px; }
"""


def hyprland_socket(name):
    return os.path.join(os.environ["XDG_RUNTIME_DIR"], "hypr",
                        os.environ["HYPRLAND_INSTANCE_SIGNATURE"], name)


def ask_hyprland(what):
    with socket.socket(socket.AF_UNIX) as s:
        s.settimeout(0.5)
        s.connect(hyprland_socket(".socket.sock"))
        s.sendall(("j/" + what).encode())
        data = b""
        while chunk := s.recv(8192):
            data += chunk
    return json.loads(data)


def clickable(label, name, on_click, on_hover=None):
    """A label that can be clicked, with a hand pointer over it."""
    box = Gtk.EventBox()
    box.set_visible_window(False)
    label.set_name(name)
    box.add(label)

    def pointer(widget, _event, inside):
        window = widget.get_window()
        if window:
            cursor = Gdk.Cursor.new_from_name(widget.get_display(), "pointer") if inside else None
            window.set_cursor(cursor)
        context = label.get_style_context()
        context.add_class("hover") if inside else context.remove_class("hover")
        if on_hover:
            on_hover(inside)

    box.add_events(Gdk.EventMask.ENTER_NOTIFY_MASK | Gdk.EventMask.LEAVE_NOTIFY_MASK)
    box.connect("enter-notify-event", pointer, True)
    box.connect("leave-notify-event", pointer, False)
    box.connect("button-press-event", lambda *_: (on_click(), True)[1])
    return box


class Pet(Gtk.Window):
    """The arrow and raccoon belonging to one terminal."""

    def __init__(self):
        super().__init__()
        self.raccoon = brain.Raccoon()
        self.spot = None
        self.drawing = None

        GtkLayerShell.init_for_window(self)
        GtkLayerShell.set_namespace(self, "raccoon")
        GtkLayerShell.set_layer(self, GtkLayerShell.Layer.TOP)
        GtkLayerShell.set_anchor(self, GtkLayerShell.Edge.TOP, True)
        GtkLayerShell.set_anchor(self, GtkLayerShell.Edge.RIGHT, True)
        GtkLayerShell.set_exclusive_zone(self, -1)  # measure from the screen's corner
        GtkLayerShell.set_keyboard_mode(self, GtkLayerShell.KeyboardMode.NONE)  # never steals typing

        visual = self.get_screen().get_rgba_visual()
        if visual:
            self.set_visual(visual)
        self.set_app_paintable(True)
        column = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.arrow = Gtk.Label(label="<")
        arrow = clickable(self.arrow, "arrow", self.toggle)
        arrow.set_halign(Gtk.Align.END)
        self.art = Gtk.Label(xalign=0)
        # pointing at the raccoon shows the arrow too, so you can find it
        self.can = clickable(self.art, "can", lambda: self.raccoon.pet(time.monotonic()),
                             self.point_out_arrow)
        self.can.set_no_show_all(True)
        self.art.show()
        column.pack_start(arrow, False, False, 0)
        column.pack_start(self.can, False, False, 0)
        self.add(column)

    def point_out_arrow(self, near):
        context = self.arrow.get_style_context()
        context.add_class("near") if near else context.remove_class("near")

    def toggle(self):
        self.raccoon.toggle(time.monotonic())
        self.arrow.set_text(">" if self.raccoon.out else "<")
        self.animate()

    def animate(self):
        now = time.monotonic()
        if self.raccoon.showing(now):
            # ligatures off, or the font melts "=.=" into one odd symbol
            drawing = GLib.markup_escape_text("\n".join(self.raccoon.frame(now)))
            if drawing != self.drawing:  # it sits still most of the time
                self.drawing = drawing
                self.art.set_markup(f'<span font_features="calt=0,liga=0">{drawing}</span>')
            self.can.show()
        elif self.can.get_visible():
            self.can.hide()
            self.resize(1, 1)  # shrink back to just the arrow

    def place(self, spot):
        if spot != self.spot:
            top, right, screen_x, screen_y = spot
            GtkLayerShell.set_margin(self, GtkLayerShell.Edge.TOP, top)
            GtkLayerShell.set_margin(self, GtkLayerShell.Edge.RIGHT, right)
            monitor = Gdk.Display.get_default().get_monitor_at_point(screen_x, screen_y)
            if monitor:
                GtkLayerShell.set_monitor(self, monitor)
            self.spot = spot
        if not self.get_visible():
            # the mouse may have left while we were away
            self.point_out_arrow(False)
            self.arrow.get_style_context().remove_class("hover")
            self.show_all()


# Hyprland news that can change which terminals are on screen, or where.
NEWS = ("workspace", "focusedmon", "activespecial", "openwindow", "closewindow",
        "movewindow", "fullscreen", "changefloatingmode")


class Keeper:
    """Gives every terminal its own Pet and shows the ones on screen."""

    def __init__(self):
        self.pets = {}          # window address -> Pet
        self.swiping = False
        self.unread = b""

        style = Gtk.CssProvider()
        style.load_from_data(CSS)
        Gtk.StyleContext.add_provider_for_screen(
            Gdk.Screen.get_default(), style, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)

        self.events = socket.socket(socket.AF_UNIX)
        self.events.connect(hyprland_socket(".socket2.sock"))
        GLib.io_add_watch(self.events.fileno(), GLib.IO_IN, self.hear)
        GLib.timeout_add(100, self.animate)
        self.ticks = 0
        GLib.timeout_add(150, self.check)  # catches resizing, which sends no news
        self.follow()

    def hear(self, *_):
        """React at once, so a raccoon never lingers on the next workspace."""
        data = self.events.recv(8192)
        if not data:
            return False
        *lines, self.unread = (self.unread + data).split(b"\n")
        changed = False
        for line in lines:
            name, _, rest = line.decode(errors="replace").partition(">>")
            if name == "wsswipe":  # three-finger swipe: step aside until it lands
                self.swiping = rest != "end"
                changed = True
            elif name.startswith(NEWS):
                changed = True
        if changed:
            self.follow()
        return True

    def check(self):
        """Keep up closely with a raccoon that's out. A lone arrow can't be seen, so it can lag."""
        self.ticks += 1
        if self.ticks % 4 == 0 or any(pet.raccoon.out for pet in self.pets.values()):
            self.follow()
        return True

    def follow(self):
        try:
            clients = ask_hyprland("clients")
            spots = brain.spots(clients, ask_hyprland("monitors"))
        except (OSError, ValueError, KeyError):
            return True  # Hyprland is busy; try again shortly
        for address in set(self.pets) - {window["address"] for window in clients}:
            self.pets.pop(address).destroy()  # that terminal was closed
        if self.swiping:
            spots = {}
        for address, pet in self.pets.items():
            if address not in spots:
                pet.hide()
        for address, spot in spots.items():
            if address not in self.pets:
                self.pets[address] = Pet()
            self.pets[address].place(spot)
        return True

    def animate(self):
        for pet in self.pets.values():
            if pet.get_visible():
                pet.animate()
        return True


def main():
    lock = open(os.path.join(os.environ["XDG_RUNTIME_DIR"], "raccoon.lock"), "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        sys.exit("The raccoon is already running.")
    Keeper()  # kept alive by the callbacks it registers
    Gtk.main()


if __name__ == "__main__":
    main()
