"""Waybar dashboard — a small Textual app shown in a floating ghostty window."""

import json
import subprocess
from pathlib import Path

from textual import events, on, work
from textual.app import App, ComposeResult
from textual.containers import Horizontal, Vertical
from textual.message import Message
from textual.reactive import reactive

from system import SystemInfo
from weather import Weather
from integrals import DailyIntegral
from media import Media

# Remembers which panels you folded away, so they stay that way next time.
STATE = Path(__file__).with_name("state.json")
# How Hyprland finds the dashboard window (same class as in toggle.sh).
WINDOW = "class:dev.cristian.dashboard"


def load_folded() -> set[str]:
    try:
        return set(json.loads(STATE.read_text()))
    except (OSError, ValueError):
        return set()


def hyprctl(*args: str) -> str:
    result = subprocess.run(["hyprctl", *args], capture_output=True, text=True, timeout=3)
    return result.stdout


class Panel(Vertical):
    """A bordered box with a title. Click the title line to fold it away."""

    collapsed = reactive(False, init=False)

    class Toggled(Message):
        """Sent when the panel is folded or unfolded."""

    def __init__(self, label: str, collapsed: bool = False, **kwargs) -> None:
        super().__init__(**kwargs)
        self.label = label
        self.set_reactive(Panel.collapsed, collapsed)

    def on_mount(self) -> None:
        self.show_state()

    def watch_collapsed(self) -> None:
        self.show_state()
        self.post_message(self.Toggled())

    def show_state(self) -> None:
        arrow = "▸" if self.collapsed else "▾"
        self.border_title = f"{arrow} {self.label}"
        self.set_class(self.collapsed, "-collapsed")

    def on_click(self, event: events.Click) -> None:
        # Only the top border, where the title is. (Clicks inside the panel pass
        # through here too, so compare screen rows rather than event.y.)
        if event.screen_y == self.region.y:
            self.collapsed = not self.collapsed


class Dashboard(App):
    CSS = """
    Screen {
        layout: vertical;
        padding: 0 1;
    }
    #top {
        height: auto;
    }
    Panel {
        border: round $primary;
        border-title-color: $accent;
        border-title-style: bold;
        padding: 0 1;
        height: auto;
    }
    Panel.-collapsed > * { display: none; }
    #system  { width: 46; }
    #weather { width: 1fr; }
    #integral { height: auto; }
    """

    AUTO_FOCUS = None  # nothing focused on open, so q closes right away
    BINDINGS = [
        ("q", "quit", "Close"),
        ("escape", "leave_or_quit", "Close"),
        ("1", "fold('system')", "Fold system"),
        ("2", "fold('weather')", "Fold weather"),
        ("3", "fold('integral')", "Fold integral"),
        ("4", "fold('media')", "Fold media"),
    ]

    def action_leave_or_quit(self) -> None:
        # Esc first un-focuses a button; pressed again (or with nothing focused), closes.
        if self.focused is not None:
            self.set_focus(None)
        else:
            self.exit()

    def action_fold(self, panel_id: str) -> None:
        panel = self.query_one(f"#{panel_id}", Panel)
        panel.collapsed = not panel.collapsed

    def on_mount(self) -> None:
        self.theme = "catppuccin-mocha"
        self.fitted_rows = 0
        self.row_pixels = None  # (pixels per text row, extra pixels around them)
        # Panels can change height as their data loads, so keep checking.
        self.set_interval(0.3, self.fit_window)

    def compose(self) -> ComposeResult:
        folded = load_folded()
        with Horizontal(id="top"):
            with Panel(" System", "system" in folded, id="system"):
                yield SystemInfo()
            with Panel("\U000f0595 Weather", "weather" in folded, id="weather"):
                yield Weather()
        with Panel("∫ Daily integral", "integral" in folded, id="integral"):
            yield DailyIntegral()
        with Panel("\U000f075a Media", "media" in folded, id="media"):
            yield Media()

    @on(Panel.Toggled)
    def panel_toggled(self) -> None:
        folded = [panel.id for panel in self.query(Panel) if panel.collapsed]
        try:
            STATE.write_text(json.dumps(folded))
        except OSError:
            pass
        self.call_after_refresh(self.fit_window)

    # --- make the window exactly as tall as the panels -------------------

    def fit_window(self) -> None:
        rows = sum(child.outer_size.height for child in self.screen.children)
        if rows and rows != self.fitted_rows:
            self.fitted_rows = rows
            self.resize_window(rows, self.size.height)

    @work(thread=True, exclusive=True, group="fit")
    def resize_window(self, rows: int, terminal_rows: int) -> None:
        try:
            windows = json.loads(hyprctl("clients", "-j"))
        except (OSError, ValueError, subprocess.TimeoutExpired):
            return  # not running under Hyprland
        window = next((w for w in windows if w["class"] == WINDOW.removeprefix("class:")), None)
        if window is None:
            return
        (x, y), (width, height) = window["at"], window["size"]
        if self.row_pixels is None:
            # Work out the size of one text row from the window's first size.
            row = height // terminal_rows
            self.row_pixels = (row, height - terminal_rows * row)
        row, extra = self.row_pixels
        new_height = rows * row + extra
        if new_height == height:
            return
        # Resizing keeps the window centred, so move it back under the bar afterwards.
        try:
            hyprctl("eval",
                f'hl.dispatch(hl.dsp.window.resize({{x={width}, y={new_height}, window="{WINDOW}"}})) '
                f'hl.dispatch(hl.dsp.window.move({{x={x}, y={y}, window="{WINDOW}"}}))')
        except (OSError, subprocess.TimeoutExpired):
            pass


if __name__ == "__main__":
    Dashboard().run()
