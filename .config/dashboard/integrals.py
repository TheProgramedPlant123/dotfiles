"""Daily integral panel: buttons that open dailyintegral.com in your browser."""

import subprocess

from textual import on
from textual.app import ComposeResult
from textual.containers import Horizontal
from textual.widgets import Button, Static

# dailyintegral.com levels — each button opens that day's puzzle in your browser.
WEBSITE_LEVELS = ("beginner", "easy", "medium", "hard")
WEBSITE_URL = "https://dailyintegral.com/play/{}"


class DailyIntegral(Horizontal):
    DEFAULT_CSS = """
    DailyIntegral { height: auto; }
    DailyIntegral Static { width: auto; margin-right: 1; color: $text-muted; }
    DailyIntegral Button { margin-right: 1; min-width: 10; }
    """

    def compose(self) -> ComposeResult:
        yield Static("dailyintegral.com ↗")
        for level in WEBSITE_LEVELS:
            yield Button(level.title(), id=f"web-{level}", variant="primary", compact=True)

    @on(Button.Pressed)
    def open_website(self, event: Button.Pressed) -> None:
        url = WEBSITE_URL.format(event.button.id.removeprefix("web-"))
        subprocess.Popen(
            ["xdg-open", url], start_new_session=True,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        self.notify(f"Opened {url}", timeout=3)
