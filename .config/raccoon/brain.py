"""What the raccoon does and where it goes. No drawing here, so it can be tested."""

WIDTH = 15
TERMINALS = {"com.mitchellh.ghostty"}
STEP = 0.25       # seconds for each step of popping up or ducking down
HAPPY = 2.5       # how long petting keeps it happy
SLEEPY = 45.0     # left alone this long, it dozes off
GAP = 8           # space between the arrow and the terminal's edges

EARS = "    /\\___/\\"
RIM = " __\"\"_____\"\"__"
BODY = ["[_____________]", " |  |  |  |  |", " |  |  |  |  |", " '-----------'"]
LID = " _____________"
PEEK = "[____o___o____]"

HAPPY_FACE = "(=^=.=^=)"
FACE = "(=o=.=o=)"
BLINK = "(=-=.=-=)"
LEFT = "(o==.o==)"
RIGHT = "(==o.==o)"


def _picture(*top):
    """Four lines above the body, all padded to the same width."""
    return [line.ljust(WIDTH) for line in (*top, *BODY[1:])]


def _closed():
    return _picture("", "", "", LID, BODY[0])


def _peek():
    return _picture("", "", "", LID, PEEK)


def _ears():
    return _picture("", "", EARS, RIM, BODY[0])


def _up(face, effect=""):
    return _picture(effect, EARS, "   " + face, RIM, BODY[0])


class Raccoon:
    def __init__(self):
        self.out = False
        self.since = None     # when the arrow was last clicked
        self.petted = None
        self.touched = 0.0    # last time anyone paid attention

    def toggle(self, now):
        self.out = not self.out
        self.since = now
        self.petted = None
        self.touched = now

    def showing(self, now):
        if self.out:
            return True
        return self.since is not None and now - self.since < 3 * STEP

    def pet(self, now):
        if self.out:
            self.petted = self.touched = now

    def frame(self, now):
        age = now - self.since if self.since is not None else 0.0
        step = int(age / STEP)
        if not self.out:
            return [_ears, _peek, _closed][min(step, 2)]()
        if self.petted is not None and now - self.petted < HAPPY:
            heart = "      <3" if int((now - self.petted) * 3) % 2 == 0 else "        <3"
            return _up(HAPPY_FACE, heart)
        if step < 3:
            return [_closed, _peek, _ears][step]()
        if now - self.touched >= SLEEPY:
            snore = ["          z", "          z Z", "          z Z z"][int(now) % 3]
            return _up(BLINK, snore)
        t = (now - self.touched) % 14.0
        if 3.0 <= t < 3.2 or 3.4 <= t < 3.6:
            return _up(BLINK)
        if 6.0 <= t < 7.0:
            return _up(LEFT)
        if 7.0 <= t < 8.0:
            return _up(RIGHT)
        if 11.0 <= t < 11.25 or 12.75 <= t < 13.0:
            return _ears()
        if 11.25 <= t < 12.75:
            return _peek()
        return _up(FACE)


ARROW_W, ARROW_H = 30, 22


def spots(clients, screens):
    """Which terminals get an arrow right now, and where.

    Returns {window address: (top, right, screen x, screen y)}.
    """
    by_id = {screen["id"]: screen for screen in screens}

    def shown(window):
        screen = by_id.get(window["monitor"])
        if not screen or not window["mapped"] or window["hidden"]:
            return False
        special = screen["specialWorkspace"].get("id", 0)
        workspace = special or screen["activeWorkspace"]["id"]
        return window["workspace"]["id"] == workspace or window["pinned"]

    visible = [window for window in clients if shown(window)]
    fullscreen = [window for window in visible if window["fullscreen"]]
    found = {}
    for window in visible:
        if window["class"] not in TERMINALS or (fullscreen and window not in fullscreen):
            continue
        if any(_covers(other, window) for other in visible if other is not window):
            continue
        screen = by_id[window["monitor"]]
        x, y = window["at"]
        screen_width = round(screen["width"] / screen.get("scale", 1))
        top = y - screen["y"] + GAP
        right = screen["x"] + screen_width - (x + window["size"][0]) + GAP
        found[window["address"]] = (max(top, 0), max(right, 0), screen["x"], screen["y"])
    return found


def _covers(other, window):
    """Is another window lying over the corner where this one's arrow goes?"""
    if not other["floating"] or other["monitor"] != window["monitor"]:
        return False
    if window["floating"] and other["focusHistoryID"] > window["focusHistoryID"]:
        return False  # both float, and this one was used more recently
    left = window["at"][0] + window["size"][0] - GAP - ARROW_W
    top = window["at"][1] + GAP
    (x, y), (width, height) = other["at"], other["size"]
    return x < left + ARROW_W and x + width > left and y < top + ARROW_H and y + height > top
