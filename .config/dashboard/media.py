"""Media panel: what's playing (Spotify first), controls, progress, Spotify volume and a small cava."""

import ctypes
import signal
import subprocess
import time
from pathlib import Path

from rich.text import Text
from textual import events, on, work
from textual.app import ComposeResult
from textual.message import Message
from textual.reactive import reactive
from textual.containers import Horizontal, Vertical
from textual.widgets import Button, Static

# Catppuccin Mocha
PEACH = "#ffc69e"  # brighter peach
SUBTEXT = "#a6adc8"
OVERLAY = "#6c7086"
SURFACE = "#45475a"
PINK = "#f5c2e7"
MAUVE = "#cba6f7"
ROSEWATER = "#f5e0dc"

# Spotify if it's running, otherwise any other player (browser, mpv, …)
PLAYERS = "spotify,%any"
FIELDS = "{{status}}\t{{playerName}}\t{{artist}}\t{{title}}\t{{position}}\t{{mpris:length}}\t{{volume}}"

# Same gradient as your ~/.config/cava/config
GRADIENT = ["#94e2d5", "#89dceb", "#74c7ec", "#89b4fa", "#cba6f7", "#f5c2e7", "#eba0ac", "#f38ba8"]
BLOCKS = " ▁▂▃▄▅▆▇█"
BARS = 22  # each bar is 2 characters wide with a 1-character gap, like terminal cava
ROWS = 3  # how many text rows tall the visualizer is
LEVELS = ROWS * (len(BLOCKS) - 1)  # 8 steps per row
CAVA_CONF = Path(__file__).with_name("cava.conf")

# Nerd Font icons (Material Design set)
PREV, PLAY, PAUSE, NEXT = "\U000f04ae", "\U000f040a", "\U000f03e4", "\U000f04ad"
VOLUME_OFF, VOLUME_LOW, VOLUME_MID, VOLUME_HIGH = "\U000f0581", "\U000f057f", "\U000f0580", "\U000f057e"


def playerctl(*args: str, players: str = PLAYERS) -> str:
    result = subprocess.run(
        ["playerctl", "-p", players, *args], capture_output=True, text=True, timeout=3
    )
    # Only the line ending: a live stream's line ends in an empty length, tab included.
    return result.stdout.rstrip("\n") if result.returncode == 0 else ""


def clock(microseconds: int) -> str:
    seconds = max(0, microseconds // 1_000_000)
    return f"{seconds // 60}:{seconds % 60:02d}"


def height_colour(level: int) -> str:
    """Colour by height, bottom to top, like the gradient in terminal cava."""
    return GRADIENT[min(len(GRADIENT) - 1, (level - 1) * len(GRADIENT) // LEVELS)]


def die_with_parent() -> None:
    # Ask Linux to stop cava when the dashboard closes, however it closes.
    ctypes.CDLL("libc.so.6").prctl(1, signal.SIGTERM)  # 1 = PR_SET_PDEATHSIG


class Slider(Static, can_focus=True):
    """A bar with a dot. Click or drag it, scroll on it, or use ←/→ once clicked.

    Subclasses draw the labels on either side and decide what a step is.
    """

    DEFAULT_CSS = """
    Slider { height: 1; width: 1fr; pointer: pointer; }
    """
    ALLOW_SELECT = False  # dragging moves the dot instead of highlighting text
    BINDINGS = [("left", "nudge(-1)", "Back"), ("right", "nudge(1)", "Forward")]
    LIVE = True  # send changes while dragging; False = only when you let go

    value: reactive[float | None] = reactive(None)  # 0 to 1; None = nothing to control

    class Changed(Message):
        def __init__(self, slider: "Slider", value: float) -> None:
            super().__init__()
            self.slider = slider
            self.value = value

        @property
        def control(self) -> "Slider":
            return self.slider

    def __init__(self, **kwargs) -> None:
        super().__init__(**kwargs)
        self.dragging = False
        self.touched = 0.0  # when you last moved it
        self.bar_start, self.bar_cells = 0, 1  # where the bar was last drawn

    # --- for subclasses --------------------------------------------------

    def labels(self) -> tuple[Text, Text]:
        """The text before and after the bar."""
        return Text(), Text()

    def empty(self) -> Text:
        """What to show when there's nothing to control."""
        return Text()

    def step(self) -> float:
        """How far one scroll or arrow press moves it."""
        return 0.05

    # --- drawing ---------------------------------------------------------

    def render(self) -> Text:
        if self.value is None:
            return self.empty()
        left, right = self.labels()
        self.bar_start = left.cell_len
        self.bar_cells = max(5, self.size.width - left.cell_len - right.cell_len)
        width = self.bar_cells - 1  # one cell is the dot
        done = round(width * self.value)
        return Text.assemble(
            left,
            ("━" * done, PINK),
            ("●", f"bold {ROSEWATER}"),
            ("─" * (width - done), SURFACE),
            right,
            no_wrap=True,
        )

    def show_value(self, value: float | None) -> None:
        """Update from the player, unless you're in the middle of moving it."""
        if not self.dragging and time.monotonic() - self.touched > 1.5:
            self.value = value

    # --- moving it -------------------------------------------------------

    def change(self, value: float, send: bool = True) -> None:
        if self.value is None:
            return
        self.value = max(0.0, min(1.0, value))
        self.touched = time.monotonic()
        if send:
            self.post_message(self.Changed(self, self.value))

    def change_at(self, x: int, send: bool = True) -> None:
        self.change((x - self.bar_start) / (self.bar_cells - 1), send)

    def action_nudge(self, direction: int) -> None:
        if self.value is not None:
            self.change(self.value + direction * self.step())

    def on_mouse_down(self, event: events.MouseDown) -> None:
        if self.value is not None:
            self.dragging = True
            self.capture_mouse()
            # Keep the hand cursor even if the mouse wanders off the bar mid-drag.
            self.screen.styles.pointer = "pointer"
            self.change_at(event.x, send=self.LIVE)

    def on_mouse_move(self, event: events.MouseMove) -> None:
        if self.dragging:
            self.change_at(event.x, send=self.LIVE)

    def on_mouse_up(self, event: events.MouseUp) -> None:
        if self.dragging:
            self.dragging = False
            self.release_mouse()
            self.screen.styles.pointer = "default"
            if not self.LIVE:
                self.change_at(event.x)

    def on_mouse_scroll_up(self, event: events.MouseScrollUp) -> None:
        event.stop()
        self.action_nudge(1)

    def on_mouse_scroll_down(self, event: events.MouseScrollDown) -> None:
        event.stop()
        self.action_nudge(-1)


class VolumeSlider(Slider):
    """Spotify's volume, 5% per scroll or arrow press."""

    def percent(self) -> int:
        return round((self.value or 0) * 100)

    def labels(self) -> tuple[Text, Text]:
        percent = self.percent()
        icon = (VOLUME_OFF if percent == 0 else VOLUME_LOW if percent < 34
                else VOLUME_MID if percent < 67 else VOLUME_HIGH)
        return Text(icon + " ", style=PEACH), Text(f" {percent:>3}%", style=MAUVE)

    def empty(self) -> Text:
        return Text(f"{VOLUME_OFF} Spotify isn't open", style=OVERLAY)


class SeekSlider(Slider):
    """Where you are in the song. Jumps there when you let go; 5 s per scroll or arrow press."""

    LIVE = False  # seeking on every mouse move would make the audio stutter

    def __init__(self, **kwargs) -> None:
        super().__init__(**kwargs)
        self.length = 0  # song length in microseconds
        self.position = 0  # for songs with no known length

    def labels(self) -> tuple[Text, Text]:
        position = round((self.value or 0) * self.length)
        return (Text(clock(position) + " ", style=SUBTEXT),
                Text(f" -{clock(self.length - position)} left", style=MAUVE))

    def empty(self) -> Text:
        # A live stream has no length, so just show how long it's been playing.
        return Text(clock(self.position), style=SUBTEXT) if self.position else Text()

    def step(self) -> float:
        return 5_000_000 / self.length if self.length else 0.0

    def show_time(self, position: int, length: int) -> None:
        self.position, self.length = position, length
        self.show_value(min(1.0, position / length) if length else None)
        self.refresh()  # the labels change even when the dot doesn't move


class Media(Vertical):
    DEFAULT_CSS = """
    Media { height: auto; }
    Media Horizontal { height: auto; }
    #now-playing { height: 1; }
    #progress { margin-left: 1; }
    Media Button { margin-right: 1; min-width: 5; }
    #cava { height: 3; }
    """

    def compose(self) -> ComposeResult:
        yield Static(id="now-playing")
        with Horizontal():
            yield Button(PREV, id="previous", compact=True)
            yield Button(PLAY, id="play-pause", variant="primary", compact=True)
            yield Button(NEXT, id="next", compact=True)
            yield SeekSlider(id="progress")
        yield VolumeSlider()
        yield Static(id="cava")

    def on_mount(self) -> None:
        self.show_bars([0] * BARS)
        self.poll()
        self.set_interval(1, self.poll)
        self.run_cava()

    # --- now playing -----------------------------------------------------

    @work(thread=True, exclusive=True, group="poll")
    def poll(self) -> None:
        try:
            info = playerctl("metadata", "--format", FIELDS)
            info, _, volume = info.rpartition("\t")
            if "\tspotify\t" not in info:  # another player's volume, so ask Spotify itself
                volume = playerctl("volume", players="spotify")
        except (OSError, subprocess.TimeoutExpired):
            info = volume = ""
        try:
            level = float(volume)
        except ValueError:
            level = None  # Spotify isn't open
        self.app.call_from_thread(self.show_info, info)
        self.app.call_from_thread(self.query_one(VolumeSlider).show_value, level)

    def show_info(self, info: str) -> None:
        parts = info.split("\t")
        if len(parts) != 6 or parts[0] not in ("Playing", "Paused"):
            self.query_one("#now-playing", Static).update(Text("Nothing playing", style=SUBTEXT))
            self.query_one(SeekSlider).show_time(0, 0)
            self.query_one("#play-pause", Button).label = PLAY
            return

        status, player, artist, title, position, length = parts
        position = int(position or 0)
        length = int(float(length)) if length else 0

        line = Text(no_wrap=True, overflow="ellipsis")
        line.append(title or "Unknown title", style=f"bold {PEACH}")
        if artist:
            line.append(f" · {artist}", style=SUBTEXT)
        if status == "Paused":
            line.append("  (paused)", style=OVERLAY)
        self.query_one("#now-playing", Static).update(line)
        self.query_one("#play-pause", Button).label = PAUSE if status == "Playing" else PLAY
        self.query_one(SeekSlider).show_time(position, length)

    # --- buttons ---------------------------------------------------------

    @on(Button.Pressed)
    def control(self, event: Button.Pressed) -> None:
        self.send(event.button.id)

    @work(thread=True, group="control")
    def send(self, command: str) -> None:
        try:
            playerctl(command)
        except (OSError, subprocess.TimeoutExpired):
            return
        self.app.call_from_thread(self.set_timer, 0.3, self.poll)  # show the change quickly

    @on(Slider.Changed, "VolumeSlider")
    def volume_changed(self, event: Slider.Changed) -> None:
        self.set_volume(event.slider.percent())

    @on(Slider.Changed, "SeekSlider")
    def seek_changed(self, event: Slider.Changed) -> None:
        self.seek(event.value * event.slider.length / 1_000_000)

    @work(thread=True, exclusive=True, group="seek")
    def seek(self, seconds: float) -> None:
        try:
            playerctl("position", f"{seconds:.1f}")
        except (OSError, subprocess.TimeoutExpired):
            return
        self.app.call_from_thread(self.set_timer, 0.3, self.poll)  # show the new time quickly

    @work(thread=True, exclusive=True, group="volume")
    def set_volume(self, percent: int) -> None:
        try:
            playerctl("volume", f"{percent / 100:.2f}", players="spotify")
        except (OSError, subprocess.TimeoutExpired):
            pass

    # --- cava ------------------------------------------------------------

    @work(thread=True, group="cava")
    def run_cava(self) -> None:
        CAVA_CONF.write_text(
            "[general]\n"
            f"bars = {BARS}\nframerate = 30\n"
            "[output]\n"
            "method = raw\nraw_target = /dev/stdout\ndata_format = ascii\n"
            f"ascii_max_range = {LEVELS}\nbar_delimiter = 59\nframe_delimiter = 10\n"
        )
        try:
            self.cava = subprocess.Popen(
                ["cava", "-p", str(CAVA_CONF)], stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL, text=True, preexec_fn=die_with_parent,
            )
        except OSError:
            return  # cava not installed: just no visualizer
        last = None
        for line in self.cava.stdout:
            if line == last or not self.display:
                continue  # silence sends the same bars over and over; folded away shows none
            last = line
            values = [int(v) for v in line.strip().strip(";").split(";") if v.isdigit()]
            if len(values) == BARS:
                try:
                    self.app.call_from_thread(self.show_bars, values)
                except Exception:
                    break  # the dashboard is closing

    def show_bars(self, values: list[int]) -> None:
        # Draw top row first. Each row holds 8 steps of a bar's height.
        step = len(BLOCKS) - 1
        bars = Text(no_wrap=True)
        for row in reversed(range(ROWS)):
            run, style = "", ""  # neighbours of one colour are added together, which draws faster
            for value in values:
                fill = max(0, min(step, value - row * step))
                if fill:
                    cell, colour = BLOCKS[fill] * 2, height_colour(row * step + fill)
                elif row == 0:
                    cell, colour = "▁▁", SURFACE  # quiet: a faint baseline
                else:
                    cell, colour = "  ", style  # blank, so any colour will do
                if colour != style:
                    bars.append(run, style=style)
                    run, style = "", colour
                run += cell + " "
            bars.append(run, style=style)
            if row:
                bars.append("\n")
        # The size never changes, so skip the slow whole-window layout step.
        self.query_one("#cava", Static).update(bars, layout=False)

    def on_unmount(self) -> None:
        cava = getattr(self, "cava", None)
        if cava and cava.poll() is None:
            cava.terminate()
