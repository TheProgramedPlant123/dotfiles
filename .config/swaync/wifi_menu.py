"""Wi-Fi dropdown for the notification center.

Opened by the arrow next to the Wi-Fi button (see wifi-menu.sh). Lists the
networks around you; click one to connect. Locked networks you haven't joined
before ask for a password. Esc, the arrow again, or closing the notification
center closes it.
"""

import json
import subprocess
import threading

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
gi.require_version("Gtk4LayerShell", "1.0")
from gi.repository import Gdk, GLib, Gtk, Pango  # noqa: E402
from gi.repository import Gtk4LayerShell as LayerShell  # noqa: E402

# Where the dropdown sits: just under the Wi-Fi button.
TOP = 66  # pixels below Waybar
RIGHT = 14  # pixels from the right edge of the screen
WIDTH = 372

SIGNAL_ICONS = ["\U000f091f", "\U000f0922", "\U000f0925", "\U000f0928"]
WIFI, LOCK, CHECK, REFRESH = "\U000f05a9", "\uf023", "\uf00c", "\U000f0450"

# Catppuccin Mocha, like Waybar, the dashboard and the notification center.
CSS = """
window { background: transparent; }
.menu {
    background-color: #1e1e2e;
    border: 1px solid #f5c2e7;
    border-radius: 7px;
    padding: 8px;
}
* { font-family: "JetBrainsMono Nerd Font"; font-size: 13px; color: #cdd6f4; }
.title { font-weight: bold; color: #fab387; margin-left: 6px; }
.status { color: #a6adc8; margin: 2px 6px 4px; }
.status.error { color: #f38ba8; }
list { background: transparent; }
row { border-radius: 5px; padding: 6px 8px; }
row:hover { background-color: #313244; }
row:selected, row:focus { background-color: transparent; outline: none; }
row:selected:hover { background-color: #313244; }
.signal { color: #f5c2e7; font-size: 15px; min-width: 22px; }
.connected .name { color: #fab387; font-weight: bold; }
.badge { color: #6c7086; }
.connected .badge { color: #a6e3a1; }
button {
    background: #313244;
    border: none;
    box-shadow: none;
    border-radius: 5px;
    padding: 2px 10px;
}
button:hover { background: #45475a; }
button.flat { background: transparent; }
button.flat:hover { background: #313244; }
button.connect { background: #f5c2e7; }
button.connect label { color: #1e1e2e; font-weight: bold; }
.password { margin: 6px 4px 2px; }
.password label { color: #a6adc8; }
entry, passwordentry {
    background: #313244;
    border: 1px solid #45475a;
    border-radius: 5px;
    min-height: 26px;
}
passwordentry:focus-within { border-color: #f5c2e7; }
scrollbar slider { background: rgba(108, 112, 134, 0.5); min-width: 4px; border-radius: 100px; }
"""


def nmcli(*args: str, timeout: int = 45) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(["nmcli", *args], capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:  # report it as a failure, or the menu stays on "Connecting…"
        return subprocess.CompletedProcess(args, 1, "", "Error: It took too long, try again")


def fields(line: str) -> list[str]:
    """Split one line of `nmcli -t` output (it writes ':' inside values as '\\:')."""
    parts, current, escaped = [], "", False
    for char in line:
        if escaped:
            current += char
            escaped = False
        elif char == "\\":
            escaped = True
        elif char == ":":
            parts.append(current)
            current = ""
        else:
            current += char
    return parts + [current]


def scan(rescan: bool) -> tuple[bool, list[dict]]:
    """Whether Wi-Fi is on, and the networks around, connected first then strongest."""
    if nmcli("radio", "wifi", timeout=5).stdout.strip() != "enabled":
        return False, []
    result = nmcli("-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list",
                   "--rescan", "yes" if rescan else "no")
    networks: dict[str, dict] = {}
    for line in result.stdout.splitlines():
        in_use, ssid, signal, security = (fields(line) + ["", "", "", ""])[:4]
        if not ssid:
            continue  # hidden network
        # The same network often shows up once per access point; keep one.
        network = networks.setdefault(
            ssid, {"ssid": ssid, "signal": 0, "security": security, "connected": False})
        network["signal"] = max(network["signal"], int(signal or 0))
        network["connected"] |= in_use == "*"
    return True, sorted(networks.values(), key=lambda n: (not n["connected"], -n["signal"]))


def saved_profile(ssid: str) -> str | None:
    """The id of a saved connection for this network, if you've joined it before."""
    for line in nmcli("-t", "-f", "UUID,TYPE", "connection", "show", timeout=5).stdout.splitlines():
        uuid, kind = (fields(line) + [""])[:2]
        if kind == "802-11-wireless":
            name = nmcli("-g", "802-11-wireless.ssid", "connection", "show", uuid, timeout=5)
            if name.stdout.strip() == ssid:
                return uuid
    return None


def connect(ssid: str, password: str | None) -> tuple[bool, str]:
    """Try to join a network. Returns (worked, message)."""
    profile = saved_profile(ssid)
    if profile and password:
        nmcli("connection", "modify", profile, "wifi-sec.key-mgmt", "wpa-psk",
              "wifi-sec.psk", password, timeout=10)
    if profile:
        result = nmcli("connection", "up", profile)
    else:
        args = ["device", "wifi", "connect", ssid] + (["password", password] if password else [])
        result = nmcli(*args)
    if result.returncode == 0:
        return True, f"Connected to {ssid}"
    if not profile:
        # Don't leave a half-made profile behind (e.g. after a wrong password).
        new = saved_profile(ssid)
        if new:
            nmcli("connection", "delete", new, timeout=10)
    error = (result.stderr.strip().splitlines() or ["Couldn't connect"])[-1]
    return False, error.removeprefix("Error: ")


class WifiMenu(Gtk.ApplicationWindow):
    def __init__(self, app: Gtk.Application) -> None:
        super().__init__(application=app, title="Wi-Fi")
        LayerShell.init_for_window(self)
        LayerShell.set_namespace(self, "wifi-menu")
        LayerShell.set_layer(self, LayerShell.Layer.OVERLAY)  # above the notification center
        LayerShell.set_anchor(self, LayerShell.Edge.TOP, True)
        LayerShell.set_anchor(self, LayerShell.Edge.RIGHT, True)
        LayerShell.set_margin(self, LayerShell.Edge.TOP, TOP)
        LayerShell.set_margin(self, LayerShell.Edge.RIGHT, RIGHT)
        LayerShell.set_keyboard_mode(self, LayerShell.KeyboardMode.ON_DEMAND)
        self.set_default_size(WIDTH, -1)

        self.busy = False
        self.asking = None  # the locked network we're asking a password for

        menu = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, css_classes=["menu"])
        menu.set_size_request(WIDTH, -1)
        self.set_child(menu)

        header = Gtk.Box(spacing=6)
        header.append(Gtk.Label(label=f"{WIFI}  Wi-Fi", css_classes=["title"], hexpand=True, xalign=0))
        refresh = Gtk.Button(label=REFRESH, css_classes=["flat"], tooltip_text="Scan again")
        refresh.connect("clicked", lambda _: self.load(rescan=True))
        header.append(refresh)
        menu.append(header)

        self.status = Gtk.Label(css_classes=["status"], xalign=0, wrap=True)
        menu.append(self.status)

        # Password box, shown above the list for locked networks.
        self.password_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6,
                                    css_classes=["password"], visible=False)
        self.password_label = Gtk.Label(xalign=0, ellipsize=Pango.EllipsizeMode.END)
        self.password_box.append(self.password_label)
        row = Gtk.Box(spacing=6)
        self.password = Gtk.PasswordEntry(show_peek_icon=True, hexpand=True)
        self.password.connect("activate", lambda _: self.join_with_password())
        row.append(self.password)
        join = Gtk.Button(label="Connect", css_classes=["connect"])
        join.connect("clicked", lambda _: self.join_with_password())
        row.append(join)
        self.password_box.append(row)
        menu.append(self.password_box)

        self.list = Gtk.ListBox(selection_mode=Gtk.SelectionMode.NONE, activate_on_single_click=True)
        self.list.connect("row-activated", self.on_row)
        scroller = Gtk.ScrolledWindow(hscrollbar_policy=Gtk.PolicyType.NEVER,
                                      propagate_natural_height=True, max_content_height=320)
        scroller.set_child(self.list)
        menu.append(scroller)


        keys = Gtk.EventControllerKey()
        keys.connect("key-pressed", self.on_key)
        self.add_controller(keys)

        self.load(rescan=False)  # the last scan shows up instantly…
        GLib.timeout_add(300, lambda: self.load(rescan=True) and False)  # …then a fresh one
        threading.Thread(target=self.close_with_notification_center, daemon=True).start()

    # --- the list --------------------------------------------------------

    def load(self, rescan: bool) -> None:
        if not rescan:
            self.show_networks(*scan(False))
            return
        if not self.busy:
            self.set_status("Scanning…")
        threading.Thread(target=lambda: GLib.idle_add(self.show_networks, *scan(True)),
                         daemon=True).start()

    def show_networks(self, enabled: bool, networks: list[dict]) -> None:
        self.list.remove_all()
        if not self.busy:
            self.set_status("" if enabled and networks else
                            "Wi-Fi is off" if not enabled else "No networks found")
        for network in networks:
            self.list.append(self.make_row(network))

    def make_row(self, network: dict) -> Gtk.ListBoxRow:
        level = min(len(SIGNAL_ICONS) - 1, network["signal"] * len(SIGNAL_ICONS) // 101)
        box = Gtk.Box(spacing=8)
        box.append(Gtk.Label(label=SIGNAL_ICONS[level], css_classes=["signal"]))
        box.append(Gtk.Label(label=network["ssid"], css_classes=["name"], hexpand=True, xalign=0,
                             ellipsize=Pango.EllipsizeMode.END))
        badge = CHECK if network["connected"] else LOCK if network["security"] else ""
        box.append(Gtk.Label(label=badge, css_classes=["badge"]))
        row = Gtk.ListBoxRow(child=box, css_classes=["connected"] if network["connected"] else [])
        row.network = network
        row.set_cursor_from_name("pointer")
        return row

    def set_status(self, text: str, error: bool = False) -> None:
        self.status.set_label(text)
        self.status.set_visible(bool(text))
        if error:
            self.status.add_css_class("error")
        else:
            self.status.remove_css_class("error")

    # --- connecting ------------------------------------------------------

    def on_row(self, _list: Gtk.ListBox, row: Gtk.ListBoxRow) -> None:
        network = row.network
        if self.busy or network["connected"]:
            return
        if "802.1X" in network["security"]:
            self.set_status(f"{network['ssid']} needs a username too — set it up with nmtui", error=True)
            return
        self.password_box.set_visible(False)
        self.busy = True
        self.set_status(f"Connecting to {network['ssid']}…")
        threading.Thread(target=self.try_join, args=(network,), daemon=True).start()

    def try_join(self, network: dict) -> None:
        # Saved and open networks connect straight away; for a new locked one, ask first.
        if network["security"] and not saved_profile(network["ssid"]):
            GLib.idle_add(self.ask_password, network)
            return
        worked, message = connect(network["ssid"], None)
        GLib.idle_add(self.joined, network, worked, message)

    def ask_password(self, network: dict, message: str = "") -> None:
        self.busy = False
        self.asking = network
        self.set_status(message, error=bool(message))
        self.password_label.set_label(f"Password for {network['ssid']}")
        self.password.set_text("")
        self.password_box.set_visible(True)
        self.password.grab_focus()

    def join_with_password(self) -> None:
        network, password = self.asking, self.password.get_text()
        if self.busy or network is None or not password:
            return
        self.busy = True
        self.set_status(f"Connecting to {network['ssid']}…")
        threading.Thread(
            target=lambda: GLib.idle_add(self.joined, network, *connect(network["ssid"], password)),
            daemon=True,
        ).start()

    def joined(self, network: dict, worked: bool, message: str) -> None:
        self.busy = False
        if worked:
            self.password_box.set_visible(False)
            self.set_status(message)
            GLib.timeout_add(1200, lambda: self.close() or False)
        elif network["security"] and ("secret" in message.lower() or "password" in message.lower()):
            self.ask_password(network, "Wrong password — try again")
        else:
            self.set_status(message, error=True)

    # --- closing ---------------------------------------------------------

    def on_key(self, _controller, keyval: int, _code: int, _state) -> bool:
        if keyval == Gdk.KEY_Escape:
            if self.password_box.get_visible():
                self.password_box.set_visible(False)
                self.asking = None
            else:
                self.close()
            return True
        return False

    def close_with_notification_center(self) -> None:
        try:
            events = subprocess.Popen(["swaync-client", "--subscribe"],
                                      stdout=subprocess.PIPE, text=True)
        except OSError:
            return
        seen_open = False
        for line in events.stdout:
            try:
                visible = json.loads(line).get("visible")
            except ValueError:
                continue
            if visible:
                seen_open = True
            elif seen_open or visible is False:
                GLib.idle_add(self.close)
                break
        events.terminate()


def main() -> None:
    app = Gtk.Application(application_id="dev.cristian.wifimenu")

    def activate(app: Gtk.Application) -> None:
        provider = Gtk.CssProvider()
        provider.load_from_string(CSS)
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(), provider, Gtk.STYLE_PROVIDER_PRIORITY_USER)
        WifiMenu(app).present()

    app.connect("activate", activate)
    app.run()


if __name__ == "__main__":
    main()
