"""Weather panel: Salt Lake City from Open-Meteo, cached for offline use."""

import json
import threading
import urllib.request
from datetime import datetime
from pathlib import Path

from rich.table import Table
from rich.text import Text
from textual.widgets import Static

# Catppuccin Mocha
BLUE = "#89b4fa"
SAPPHIRE = "#74c7ec"
PEACH = "#ffc69e"  # brighter peach
YELLOW = "#f9e2af"
TEXT = "#ffc69e"  # brighter peach
SUBTEXT = "#a6adc8"
RED = "#f38ba8"

URL = (
    "https://api.open-meteo.com/v1/forecast"
    "?latitude=40.7608&longitude=-111.8910"
    "&current=temperature_2m,weather_code,is_day"
    "&daily=temperature_2m_max,temperature_2m_min"
    "&temperature_unit=fahrenheit&timezone=America%2FDenver&forecast_days=1"
)
CACHE = Path.home() / ".cache" / "dashboard" / "weather.json"
REFRESH_SECONDS = 15 * 60

# Nerd Font weather icons (Material Design set)
SUN, MOON, PARTLY, CLOUD, FOG = "\U000f0599", "\U000f0594", "\U000f0595", "\U000f0590", "\U000f0591"
RAIN, POUR, SNOW, STORM = "\U000f0597", "\U000f0596", "\U000f0598", "\U000f0593"

# WMO weather codes -> (description, icon)
CODES = {
    0: ("Clear", SUN), 1: ("Mostly clear", SUN), 2: ("Partly cloudy", PARTLY),
    3: ("Overcast", CLOUD), 45: ("Fog", FOG), 48: ("Freezing fog", FOG),
    51: ("Light drizzle", RAIN), 53: ("Drizzle", RAIN), 55: ("Heavy drizzle", RAIN),
    56: ("Freezing drizzle", RAIN), 57: ("Freezing drizzle", RAIN),
    61: ("Light rain", RAIN), 63: ("Rain", RAIN), 65: ("Heavy rain", POUR),
    66: ("Freezing rain", RAIN), 67: ("Freezing rain", POUR),
    71: ("Light snow", SNOW), 73: ("Snow", SNOW), 75: ("Heavy snow", SNOW),
    77: ("Snow grains", SNOW), 80: ("Rain showers", RAIN), 81: ("Rain showers", RAIN),
    82: ("Heavy showers", POUR), 85: ("Snow showers", SNOW), 86: ("Snow showers", SNOW),
    95: ("Thunderstorm", STORM), 96: ("Thunderstorm", STORM), 99: ("Thunderstorm", STORM),
}


def fetch() -> dict:
    """Download the current reading and save it to the cache file."""
    with urllib.request.urlopen(URL, timeout=8) as resp:
        data = json.load(resp)
    reading = {
        "temp": data["current"]["temperature_2m"],
        "code": data["current"]["weather_code"],
        "is_day": data["current"]["is_day"],
        "high": data["daily"]["temperature_2m_max"][0],
        "low": data["daily"]["temperature_2m_min"][0],
        "fetched": datetime.now().isoformat(timespec="minutes"),
    }
    CACHE.parent.mkdir(parents=True, exist_ok=True)
    CACHE.write_text(json.dumps(reading))
    return reading


def load_cache() -> dict | None:
    try:
        return json.loads(CACHE.read_text())
    except (OSError, ValueError):
        return None


def describe_age(fetched: str) -> str:
    when = datetime.fromisoformat(fetched)
    if when.date() == datetime.now().date():
        return f"{when:%-I:%M %p}"
    return f"{when:%b %-d %-I:%M %p}"


def render(reading: dict, offline: bool) -> Table:
    desc, icon = CODES.get(reading["code"], ("Unknown", CLOUD))
    if icon == SUN and not reading["is_day"]:
        icon = MOON

    temp = Text.assemble(
        (f"{icon}  ", f"bold {YELLOW}"),
        (f"{reading['temp']:.0f}°F", f"bold {PEACH}"),
    )
    grid = Table.grid()
    grid.add_column(no_wrap=True, overflow="ellipsis")
    grid.add_row(temp)
    grid.add_row(Text(desc, style=f"bold {TEXT}"))
    grid.add_row(Text.assemble(
        ("H ", SUBTEXT), (f"{reading['high']:.0f}°", f"bold {RED}"),
        ("  L ", SUBTEXT), (f"{reading['low']:.0f}°", f"bold {SAPPHIRE}"),
    ))
    grid.add_row(Text("Salt Lake City", style=SUBTEXT))
    if offline:
        grid.add_row(Text("offline", style=f"italic {RED}"))
        grid.add_row(Text(f"saved {describe_age(reading['fetched'])}", style=SUBTEXT))
    else:
        grid.add_row(Text(f"updated {describe_age(reading['fetched'])}", style=SUBTEXT))
    return grid


class Weather(Static):
    """Shows live weather, or the last saved reading when offline."""

    def on_mount(self) -> None:
        cached = load_cache()
        # Show the saved reading straight away; the live one replaces it.
        self.update(render(cached, offline=True) if cached else Text("loading…", style=TEXT))
        self.refresh_weather()
        self.set_interval(REFRESH_SECONDS, self.refresh_weather)

    def refresh_weather(self) -> None:
        # A daemon thread, so closing never waits for a slow network.
        threading.Thread(target=self.load, args=(self.app,), daemon=True).start()

    def load(self, app) -> None:
        try:
            content = render(fetch(), offline=False)
        except Exception:
            cached = load_cache()
            content = (
                render(cached, offline=True) if cached
                else Text("offline — no saved\nreading yet", style=SUBTEXT)
            )
        try:
            app.call_from_thread(self.update, content)
        except RuntimeError:
            pass  # the dashboard closed in the meantime
