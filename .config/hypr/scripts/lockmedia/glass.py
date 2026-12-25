#!/usr/bin/python3 -IS
"""Lock-screen "liquid glass" pictures. Prints the path of the picture.

    glass.py clock      the time, as glass digits on a see-through picture as big as
                        the screen. hyprlock uses it as a second background,
                        because it fades smoothly between backgrounds
                        (other pictures just pop)
    glass.py password   the pill behind the password box
    glass.py player     the thin rim around the media player (which copies the
                        notification center's player)
    glass.py panel      the password pill and the whole media player on one
                        see-through picture as big as the screen. Prints nothing:
                        panel.sh runs this in the background and picks the picture

Same glass as Waybar's workspace bubble: brighter at the top, a thin bright rim,
a soft shadow, and the wallpaper blurred behind it. Pictures are kept in
~/.cache/lockmedia and drawn again when the time, wallpaper or this file changes.
"""
import os
import sys
import time
# hyprlock stands still while this runs, so everything slow to load (even the
# usual extra Python folders, that's the -S above) is only loaded to draw

WALL = os.path.expanduser("~/Pictures/wallpaper.jpg")
CACHE = os.path.expanduser("~/.cache/lockmedia")
DIR = os.path.dirname(os.path.realpath(__file__))
RUN = os.environ.get("XDG_RUNTIME_DIR", "/tmp")
SCREEN = (1366, 768)     # screen size
FONT = "JetBrainsMono Nerd Font Bold"
FONT_PX = 160            # size of the digits
BLUR = 7                 # how blurred the wallpaper is inside the glass
FILL = (0.45, 0.24)      # how white the glass is: top, bottom

# picture width, height ("size" in hyprlock.conf) and distance above the
# middle of the screen ("position" in hyprlock.conf; the clock's is only here)
PLACES = {
    "clock": (640, 180, 180),
    "password": (310, 82, -20),    # a 270x42 pill + 20 all round for the shadow
    "player": (396, 150, -150),    # a 356x110 card + 20 all round
}


def draw(kind, out):
    import site
    site.main()
    import cairo
    import gi
    gi.require_version("Pango", "1.0")
    gi.require_version("PangoCairo", "1.0")
    from gi.repository import Pango, PangoCairo
    from PIL import Image, ImageFilter, ImageOps

    W, H, up = PLACES[kind]

    def to_cairo(r, g, b, a):
        data = bytearray(Image.merge("RGBA", (b, g, r, a)).tobytes())
        return cairo.ImageSurface.create_for_data(data, cairo.FORMAT_ARGB32, *a.size)

    def text_path(cr):
        layout = PangoCairo.create_layout(cr)
        font = Pango.FontDescription.from_string(FONT)
        font.set_absolute_size(FONT_PX * Pango.SCALE)
        layout.set_font_description(font)
        layout.set_text(time.strftime("%I:%M").lstrip("0"), -1)    # 12-hour, no AM/PM
        ink = layout.get_pixel_extents()[0]
        top = (H - ink.height) / 2
        cr.move_to((W - ink.width) / 2 - ink.x, top - ink.y)
        PangoCairo.layout_path(cr, layout)
        return top, top + ink.height

    def box_path(cr):
        x, y, w, h = 20, 20, W - 40, H - 40
        r = 20 if kind == "player" else h / 2
        for cx, cy, a in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0),
                          (x + r, y + h - r, 90), (x + r, y + r, 180)):
            cr.arc(cx, cy, r, a * 3.14159265 / 180, (a + 90) * 3.14159265 / 180)
        cr.close_path()
        return y, y + h

    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
    cr = cairo.Context(surface)
    top, bottom = text_path(cr) if kind == "clock" else box_path(cr)
    shape = cr.copy_path()
    cr.new_path()

    def light(*stops):
        """white that changes strength from the top of the shape to the bottom"""
        p = cairo.LinearGradient(0, top, 0, bottom)
        for at, alpha in stops:
            p.add_color_stop_rgba(at, 1, 1, 1, alpha)
        return p

    # soft shadow around it
    mask = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
    mc = cairo.Context(mask)
    mc.translate(0, 3)
    mc.append_path(shape)
    mc.fill()
    mask.flush()
    alpha = Image.frombuffer("RGBA", (W, H), bytes(mask.get_data()), "raw", "RGBA", 0, 1).split()[3]
    alpha = alpha.filter(ImageFilter.GaussianBlur(6)).point(lambda a: a * 0.45)
    black = Image.new("L", (W, H))
    cr.set_source_surface(to_cairo(black, black, black, alpha))
    if kind != "player":
        cr.paint()
    cr.append_path(shape)
    cr.set_operator(cairo.OPERATOR_CLEAR)    # no shadow inside the glass itself
    cr.fill_preserve()
    cr.set_operator(cairo.OPERATOR_OVER)

    # the glass (the player has the blurred album cover instead)
    if kind != "player":
        sharp = ImageOps.fit(Image.open(WALL).convert("RGB"), SCREEN)
        x0, y0 = (SCREEN[0] - W) // 2, SCREEN[1] // 2 - up - H // 2
        pad = BLUR * 3       # blur only this piece, plus a margin so its edges are right
        wall = sharp.crop((x0 - pad, y0 - pad, x0 + W + pad, y0 + H + pad))
        wall = wall.filter(ImageFilter.GaussianBlur(BLUR)).crop((pad, pad, pad + W, pad + H))
        cr.set_source_surface(to_cairo(*wall.split(), Image.new("L", (W, H), 255)))
        cr.fill_preserve()
        cr.set_source(light((0, FILL[0]), (1, FILL[1])))
        cr.fill_preserve()

    # rim: bright on top, faint lower down (drawn inside the edge)
    cr.clip_preserve()
    cr.set_line_width(2 if kind == "player" else 3)
    if kind == "player":
        cr.set_source(light((0, 0.45), (0.15, 0.18), (0.85, 0.18), (1, 0.25)))
    else:
        cr.set_source(light((0, 0.75), (0.5, 0.22), (1, 0.38)))
    cr.stroke()

    tmp = f"{out}.{os.getpid()}"
    if kind == "clock":      # put the digits on a see-through screen
        full = cairo.ImageSurface(cairo.FORMAT_ARGB32, *SCREEN)
        cr = cairo.Context(full)
        cr.set_source_surface(surface, x0, y0)
        cr.paint()
        full.write_to_png(tmp)
    else:
        surface.write_to_png(tmp)
    os.replace(tmp, out)     # swap in one go, so hyprlock never sees half a picture


def cached(start):
    return [f"{CACHE}/{f}" for f in os.listdir(CACHE) if f.startswith(start) and f.endswith(".png")]


def picture(kind):
    """path of the clock, password or player picture, drawn first if needed"""
    name = f"clock-{time.strftime('%H%M')}" if kind == "clock" else f"glass-{kind}"
    out = f"{CACHE}/{name}.png"
    newest = max(os.path.getmtime(WALL), os.path.getmtime(__file__))
    if not os.path.exists(out) or os.path.getmtime(out) < newest:
        os.makedirs(CACHE, exist_ok=True)
        if kind == "clock":
            for old in cached("clock-"):
                os.remove(old)
        try:
            draw(kind, out)
        except Exception as err:
            print(err, file=sys.stderr)
            if kind == "clock":
                out = DIR + "/no-clock.png"
    return out


# ---- the panel: password pill + media player ----

def cut(text, n):
    return text if len(text) <= n else text[:n - 1] + "…"


def song():
    """what's playing, as a list of texts (asked in one go, because it's quick)"""
    fields = ("status", "shuffle", "loop", "title", "artist", "album", "mpris:artUrl")
    ask = "\x1f".join("{{%s}}" % f for f in fields)
    out, into = os.pipe()
    try:
        os.posix_spawnp("timeout", ["timeout", "1", "playerctl", "metadata", "--format", ask], os.environ,
                        file_actions=[(os.POSIX_SPAWN_DUP2, into, 1),
                                      (os.POSIX_SPAWN_OPEN, 2, "/dev/null", os.O_WRONLY, 0)])
        os.close(into)
        with open(out, encoding="utf-8", errors="replace") as pipe:
            got = pipe.read()
        os.wait()
    except OSError:
        got = ""
    got = got.replace("\n", " ").strip(" ").split("\x1f")
    return got if len(got) == len(fields) else [""] * len(fields)


def draw_panel(now, out):
    """returns False if the album cover couldn't be loaded"""
    import site
    import subprocess
    site.main()
    import cairo
    import gi
    gi.require_version("Pango", "1.0")
    gi.require_version("PangoCairo", "1.0")
    from gi.repository import Pango, PangoCairo
    from PIL import Image, ImageOps

    status, shuffle, loop, title, artist, album, url = now
    full = cairo.ImageSurface(cairo.FORMAT_ARGB32, *SCREEN)
    cr = cairo.Context(full)
    middle_x, middle_y = SCREEN[0] / 2, SCREEN[1] / 2

    def art(*args):
        return subprocess.run([DIR + "/art.sh", *args], stdout=subprocess.PIPE, text=True).stdout.strip()

    def glass(kind):
        pic = cairo.ImageSurface.create_from_png(picture(kind))
        W, H, up = PLACES[kind]
        cr.set_source_surface(pic, middle_x - W // 2, middle_y - up - H // 2)
        cr.paint()

    def rounded(path, w, h, radius, x, up):
        pic = ImageOps.fit(Image.open(path).convert("RGBA"), (w, h))
        r, g, b, a = pic.convert("RGBa").split()
        data = bytearray(Image.merge("RGBA", (b, g, r, a)).tobytes())
        pic = cairo.ImageSurface.create_for_data(data, cairo.FORMAT_ARGB32, w, h)
        left, top = middle_x + x - w / 2, middle_y - up - h / 2
        for cx, cy, turn in ((left + w - radius, top + radius, -1), (left + w - radius, top + h - radius, 0),
                             (left + radius, top + h - radius, 1), (left + radius, top + radius, 2)):
            cr.arc(cx, cy, radius, turn * 1.57079633, (turn + 1) * 1.57079633)
        cr.close_path()
        cr.set_source_surface(pic, left, top)
        cr.fill()

    def write(text, size, font, alpha, x, up, centered=True):
        layout = PangoCairo.create_layout(cr)
        layout.set_font_description(Pango.FontDescription.from_string(f"{font} {size}"))
        layout.set_text(text, -1)
        w, h = layout.get_pixel_size()
        cr.move_to(int(middle_x + x - w / 2 + 0.5) if centered else x, int(middle_y - up - h / 2 + 0.5))
        cr.set_source_rgba(1, 1, 1, alpha)
        PangoCairo.show_layout(cr, layout)

    glass("password")
    # a small lock instead of the word "Password": hyprlock draws the dots on top,
    # always centered, and they never reach this far left
    write("\uf023", 10, "JetBrainsMono Nerd Font Propo", 0.80, -119, -20)

    rounded(art("bg"), 356, 110, 20, 0, -150)
    glass("player")
    cover = art()
    rounded(cover, 50, 50, 12, -141, -132)
    write(cut(title or "Nothing playing", 28), 11, "JetBrainsMono Nerd Font Bold", 1.0, 588, -118, False)
    write(cut(" - ".join(t for t in (artist, album) if t), 32), 10, "JetBrainsMono Nerd Font", 0.72, 580, -146, False)
    on, off = 0.92, 0.46     # shuffle and repeat are faded when off
    for x, icon, alpha in (
            (-81, "\uf074", on if shuffle == "true" or shuffle == "On" else off),
            (-41, "\uf04a", on),
            (-1, "\uf04c" if status == "Playing" else "\uf04b", on),
            (39, "\uf04e", on),
            (79, "\uf079 1" if loop == "Track" else "\uf079", on if loop in ("Track", "Playlist") else off)):
        write(icon, 11, "JetBrainsMono Nerd Font Propo", alpha, x, -174)

    full.write_to_png(out)
    return not url or not cover.endswith("/no-art.png")


def panel():
    """draws the panel if anything changed, and notes the newest one in panel-now"""
    import fcntl
    import zlib
    os.makedirs(CACHE, exist_ok=True)
    busy = open(f"{RUN}/lock-panel.busy", "w")
    try:
        fcntl.flock(busy, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return       # already being drawn

    def two_names(tmp, name):       # panel.sh explains why
        for end in "ab":
            os.link(tmp, f"{tmp}.{end}")
            os.replace(f"{tmp}.{end}", f"{name}-{end}.png")
        os.remove(tmp)

    empty = f"{CACHE}/panel-hidden"
    if not os.path.exists(empty + "-b.png"):
        import site
        site.main()
        import cairo
        cairo.ImageSurface(cairo.FORMAT_ARGB32, *SCREEN).write_to_png(empty + ".tmp")
        two_names(empty + ".tmp", empty)

    now = song()
    about = repr([now, os.path.getmtime(WALL), os.path.getmtime(__file__)]).encode()
    name = f"{CACHE}/panel-{zlib.crc32(about):08x}{zlib.adler32(about):08x}"
    if not os.path.exists(name + "-b.png"):
        retry = f"{name}-{int(time.time() / 15)}"     # no cover yet: try again every 15 seconds
        if not os.path.exists(retry + "-b.png"):
            tmp = name + ".tmp"
            two_names(tmp, name if draw_panel(now, tmp) else retry)
        if not os.path.exists(name + "-b.png"):
            name = retry
    note = f"{CACHE}/panel-now"
    try:
        old = open(note).read().strip()
    except OSError:
        old = ""
    if old != name:
        os.utime(name + "-a.png", ns=(time.time_ns(), os.stat(name + "-a.png").st_mtime_ns))
        with open(note + ".tmp", "w") as f:
            f.write(name + "\n")
        os.replace(note + ".tmp", note)
        pics = [p for p in cached("panel-") if "/panel-hidden" not in p]
        for p in sorted(pics, key=lambda p: os.stat(p).st_atime)[:-12]:      # keep the last 6
            os.remove(p)


kind = sys.argv[1] if len(sys.argv) > 1 else ""
if kind == "panel":
    panel()
elif kind in PLACES:
    print(picture(kind))
else:
    sys.exit("usage: glass.py clock|password|player|panel")
