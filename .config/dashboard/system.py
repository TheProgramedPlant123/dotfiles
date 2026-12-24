"""System panel: a compact fastfetch with a small Arch logo."""

import json
import subprocess

from rich.table import Table
from rich.text import Text
from textual import work
from textual.widgets import Static

# Catppuccin Mocha
BLUE = "#89b4fa"
MAUVE = "#cba6f7"
TEXT = "#ffc69e"  # brighter peach
RED = "#f38ba8"

LOGO = r"""      /\
     /  \
    /    \
   /      \
  /   ,,   \
 /   |  |   \
/_-''    ''-_\ """

MODULES = "OS:Kernel:Uptime:Packages:Memory"


def read_fastfetch() -> dict:
    """Run fastfetch and return {module name: result}."""
    out = subprocess.run(
        ["fastfetch", "--config", "none", "--format", "json", "-s", MODULES],
        capture_output=True, text=True, timeout=10, check=True,
    ).stdout
    return {m["type"]: m.get("result") or {} for m in json.loads(out)}


def format_uptime(ms: int) -> str:
    minutes = ms // 60_000
    days, minutes = divmod(minutes, 24 * 60)
    hours, minutes = divmod(minutes, 60)
    parts = [f"{days}d"] if days else []
    if hours:
        parts.append(f"{hours}h")
    parts.append(f"{minutes}m")
    return " ".join(parts)


def format_rows(info: dict) -> list[tuple[str, str]]:
    os_ = info.get("OS", {})
    kernel = info.get("Kernel", {})
    pkgs = info.get("Packages", {})
    mem = info.get("Memory", {})

    pkg_text = str(pkgs.get("pacman", "?"))
    flatpak = pkgs.get("flatpakSystem", 0) + pkgs.get("flatpakUser", 0)
    if flatpak:
        pkg_text += f" +{flatpak} flatpak"

    gib = 1024 ** 3
    used, total = mem.get("used", 0), mem.get("total", 0)
    pct = round(used / total * 100) if total else 0

    return [
        ("OS", os_.get("prettyName", "?")),
        ("Kernel", kernel.get("release", "?")),
        ("Uptime", format_uptime(info.get("Uptime", {}).get("uptime", 0))),
        ("Pkgs", pkg_text),
        ("Memory", f"{used / gib:.1f}/{total / gib:.1f}G {pct}%"),
    ]


class SystemInfo(Static):
    """Logo on the left, info on the right. Refreshes every minute."""

    def on_mount(self) -> None:
        self.update(Text("loading…", style=TEXT))
        self.refresh_info()
        self.set_interval(60, self.refresh_info)

    @work(thread=True, exclusive=True)
    def refresh_info(self) -> None:
        # Runs in the background so the window never freezes.
        try:
            rows = format_rows(read_fastfetch())
        except Exception as err:
            self.app.call_from_thread(
                self.update, Text(f"fastfetch failed: {err}", style=RED)
            )
            return

        info = Table.grid(padding=(0, 1))
        info.add_column(style=f"bold {MAUVE}", no_wrap=True)
        info.add_column(style=f"bold {TEXT}", no_wrap=True, overflow="ellipsis")
        for label, value in rows:
            info.add_row(label, value)

        layout = Table.grid(padding=(0, 2))
        layout.add_column(no_wrap=True)
        layout.add_column()
        layout.add_row(Text(LOGO, style=f"bold {BLUE}"), info)
        self.app.call_from_thread(self.update, layout)
