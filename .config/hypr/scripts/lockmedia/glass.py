#!/usr/bin/python3 -IS
"""Lock-screen "liquid glass" pictures. Prints the path of the picture.

    glass.py clock      the time, in bold digits made of the top bar's glass, on a
                        clear picture as big as the screen. hyprlock uses it as a second background,
                        because it fades smoothly between backgrounds
                        (other pictures just pop). "clock 0935" draws another minute
    glass.py password   the pill behind the password box
    glass.py player     the media player's card, in the top bar's clear glass
    glass.py panel      the password pill and the whole media player on one
                        see-through picture as big as the screen. Prints nothing:
                        panel.sh runs this in the background and picks the picture

Same clear glass as the top bar (~/.config/waybar/liquid.py): no white tint, the
rounded edge bends the wallpaper like a lens, and light catches the rim.
Pictures are kept in ~/.cache/lockmedia and drawn again when the time,
wallpaper or this file changes.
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
# Is a moving wallpaper behind the lock screen (see back.sh)? Then the glass can't
# hold a piece of it, so it's really see-through, and has its own folder.
try:
    LIVE = open(RUN + "/lock-live").read().strip() == os.environ["HYPRLAND_INSTANCE_SIGNATURE"]
except (OSError, KeyError):
    LIVE = False
if LIVE:
    CACHE += "/live"
FONT = "Adwaita Sans Bold"
FONT_PX = 184            # size of the clock digits
CLOCK_SHADOW = 0.18      # strength of the soft shadow around the digits
SOFT = 1.5               # blur inside the glass, just enough to calm grain
COLOR = 1.18             # colors a bit richer through the glass
FRINGE = 0.10            # tiny rainbow at the edge
S = 2                    # drawn 2x bigger, then shrunk, for smooth edges
# the top bar's glass (~/.config/waybar/wsbubble/wsbubble.c): edge width, bend,
# light on the rim, darkening over bright wallpaper, shade inside the rim, blur
BAR_GLASS = (13, 26, 0.85, 0.58)
BAR_SHADE = (0.06, 0.08)
BAR_SOFT = 0.9
TINT = 0.7               # how dark the glass is over a moving wallpaper
# how wide the rounded edge is, how far it bends the picture, how strong the
# light on the rim is, and the brightest the glass may get (white text on it)
LENS = {
    "password": (13, 26, 0.85, 0.50),
    "player": BAR_GLASS,
}

# picture width, height ("size" in hyprlock.conf) and distance above the
# middle of the screen ("position" in hyprlock.conf; the clock's is only here)
PLACES = {
    "clock": (640, 200, 180),
    "password": (310, 82, -20),    # a 270x42 pill + 20 all round for the shadow
    "player": (396, 150, -150),    # a 356x110 card + 20 all round
}


def lens(mask, wall, edge, bend, rim, lightest, shading=(0.10, 0.12), tint=TINT):
    """the wallpaper seen through clear glass shaped like mask (both S times
    bigger, wall with a margin around it)"""
    import numpy as np
    from PIL import Image, ImageFilter

    a = np.asarray(mask).astype(np.float32) / 255
    inside = a > 0.5
    h, w = a.shape
    reach = (edge + 1) * S
    # distance to the edge: first straight up and down, then sideways
    rows = np.arange(h)[:, None]
    above = np.maximum.accumulate(np.where(inside, -10 ** 6, rows), 0)
    below = np.minimum.accumulate(np.where(inside, 10 ** 6, rows)[::-1], 0)[::-1]
    v = np.minimum(np.minimum(rows - above, below - rows), reach).astype(np.float32)
    far = np.pad(v * v, ((0, 0), (reach, reach)))
    d = np.full(a.shape, float(reach * reach), np.float32)
    for k in range(-reach, reach + 1):
        np.minimum(d, far[:, reach + k:reach + k + w] + k * k, out=d)
    d = np.sqrt(d)
    # which way the edge faces (outwards)
    smooth = d
    for axis in (0, 1):      # a small blur, so the directions change softly
        smooth = sum(np.roll(smooth, k, axis) * f for k, f in zip(range(-3, 4), (.03, .11, .22, .28, .22, .11, .03)))
    gy, gx = np.gradient(smooth)
    size = np.maximum(np.hypot(gx, gy), 1e-3)
    nx, ny = -gx / size, -gy / size
    d = np.maximum(d - 0.5, 0) / S

    pic = np.asarray(wall).astype(np.float32) / 255
    m = (pic.shape[1] - w) // 2
    t = np.clip(1 - d / edge, 0, 1)
    push = bend * S * (1 - np.sqrt(np.clip(1 - t * t, 0, 1)))
    ys, xs = np.mgrid[0:h, 0:w]

    def look(channel, amount):
        sx = np.clip(xs + m - nx * push * amount, 0, pic.shape[1] - 1).astype(int)
        sy = np.clip(ys + m - ny * push * amount, 0, pic.shape[0] - 1).astype(int)
        return pic[sy, sx, channel]

    rgb = np.stack([look(0, 1 - FRINGE), look(1, 1), look(2, 1 + FRINGE)], -1)
    gray = (rgb @ np.array([.2126, .7152, .0722], np.float32))[..., None]
    rgb = np.clip(gray + (rgb - gray) * COLOR, 0, 1)
    light = Image.fromarray((gray[..., 0] * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(14 * S))
    light = np.asarray(light).astype(np.float32)[..., None] / 255
    rgb *= np.minimum(1, lightest / np.maximum(light, 1e-3))
    base = np.ones((h, w), np.float32)
    if LIVE:                 # only a dark tint, stronger where white text needs it
        rgb = np.zeros_like(rgb)
        base *= (1 - lightest) * tint

    # shade just inside the rim gives thickness
    shade = np.exp(-((d - 3.5) / 2.5) ** 2) * (shading[0] + shading[1] * np.clip(ny, 0, 1))
    rgb *= (1 - shade)[..., None]
    base = base + (1 - base) * shade
    # light from the upper left; it leaves again at the lower right
    facing = nx * -0.45 + ny * -0.89
    glint = np.clip(facing, 0, 1) ** 1.5 + 0.55 * np.clip(-facing, 0, 1) ** 2.5 + 0.10
    shine = np.clip(np.clip(1.25 - np.abs(d - 0.7) / 0.8, 0, 1) * glint * rim, 0, 1)
    rgb = rgb * (1 - shine)[..., None] + shine[..., None]
    base = base * (1 - shine) + shine

    full = np.concatenate([rgb, base[..., None]], -1) * a[..., None]     # already multiplied by alpha
    full = full.reshape(h // S, S, w // S, S, 4).mean((1, 3))
    return Image.fromarray((np.clip(full, 0, 1) * 255).round().astype(np.uint8), "RGBA")


def draw_clock(out, hhmm):
    """bold digits of clear glass, where the clock sits above the middle"""
    import site
    site.main()
    import cairo
    import gi
    gi.require_version("Pango", "1.0")
    gi.require_version("PangoCairo", "1.0")
    from gi.repository import Pango, PangoCairo
    from PIL import Image, ImageChops, ImageFilter, ImageOps

    W, H, up = PLACES["clock"]
    x0, y0 = (SCREEN[0] - W) // 2, SCREEN[1] // 2 - up - H // 2
    text = cairo.ImageSurface(cairo.FORMAT_A8, W * S, H * S)
    cr = cairo.Context(text)
    cr.scale(S, S)
    layout = PangoCairo.create_layout(cr)
    font = Pango.FontDescription.from_string(FONT)
    font.set_absolute_size(FONT_PX * Pango.SCALE)
    layout.set_font_description(font)
    attrs = Pango.AttrList()    # every digit the same width, so nothing wobbles
    attrs.insert(Pango.attr_font_features_new("tnum=1"))
    layout.set_attributes(attrs)
    layout.set_text(f"{int(hhmm[:2]) % 12 or 12}:{hhmm[2:]}", -1)    # 12-hour, no AM/PM
    ink = layout.get_pixel_extents()[0]
    cr.move_to(W / 2 - ink.x - ink.width / 2, H / 2 - ink.y - ink.height / 2)
    PangoCairo.show_layout(cr, layout)
    text.flush()
    mask = Image.frombuffer("L", (W * S, H * S), bytes(text.get_data()), "raw", "L", text.get_stride(), 1)

    m = 30               # a margin, because the edge bends the picture
    wall = ImageOps.fit(Image.open(WALL).convert("RGB"), SCREEN, Image.LANCZOS)
    wall = wall.crop((x0 - m, y0 - m, x0 + W + m, y0 + H + m)).resize(((W + 2 * m) * S, (H + 2 * m) * S), Image.BICUBIC)
    wall = wall.filter(ImageFilter.GaussianBlur(BAR_SOFT * S))
    glass = lens(mask, wall, *BAR_GLASS, shading=BAR_SHADE, tint=0.1)

    # a soft shadow around the digits, none inside them
    small = mask.resize((W, H), Image.BOX)
    soft = ImageChops.offset(small, 0, 3).filter(ImageFilter.GaussianBlur(10))
    soft = ImageChops.multiply(soft.point(lambda a: round(a * CLOCK_SHADOW * 2)), ImageChops.invert(small))
    digits = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    digits.putalpha(soft)
    r, g, b, a = glass.split()      # lens() gives color already multiplied by alpha
    digits.alpha_composite(Image.merge("RGBa", (r, g, b, a)).convert("RGBA"))
    full = Image.new("RGBA", SCREEN, (0, 0, 0, 0))
    full.paste(digits, (x0, y0))

    tmp = f"{out}.{os.getpid()}"
    full.save(tmp, "PNG", compress_level=1)
    os.replace(tmp, out)     # swap in one go, so hyprlock never sees half a picture


def draw(kind, out):
    import site
    site.main()
    import cairo
    import gi
    gi.require_version("Pango", "1.0")
    gi.require_version("PangoCairo", "1.0")
    from gi.repository import Pango, PangoCairo
    from PIL import Image, ImageChops, ImageFilter, ImageOps

    W, H, up = PLACES[kind]

    def to_cairo(r, g, b, a):
        data = bytearray(Image.merge("RGBA", (b, g, r, a)).tobytes())
        return cairo.ImageSurface.create_for_data(data, cairo.FORMAT_ARGB32, *a.size)

    def box_path(cr):
        x, y, w, h = 20, 20, W - 40, H - 40
        r = 20 if kind == "player" else h / 2
        for cx, cy, a in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0),
                          (x + r, y + h - r, 90), (x + r, y + r, 180)):
            cr.arc(cx, cy, r, a * 3.14159265 / 180, (a + 90) * 3.14159265 / 180)
        cr.close_path()

    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
    cr = cairo.Context(surface)
    box_path(cr)
    shape = cr.copy_path()
    cr.new_path()

    # soft shadow around it
    mask = cairo.ImageSurface(cairo.FORMAT_ARGB32, W * S, H * S)
    mc = cairo.Context(mask)
    mc.scale(S, S)
    mc.append_path(shape)
    mc.fill()
    mask.flush()
    mask = Image.frombuffer("RGBA", (W * S, H * S), bytes(mask.get_data()), "raw", "RGBA", 0, 1).split()[3]
    bar = kind == "player"       # exactly the top bar's glass
    strength = CLOCK_SHADOW * 2 if bar else 0.5
    alpha = mask.resize((W, H), Image.BOX)
    alpha = ImageChops.offset(alpha, 0, 3).filter(ImageFilter.GaussianBlur(6)).point(lambda a: a * strength)
    black = Image.new("L", (W, H))
    cr.set_source_surface(to_cairo(black, black, black, alpha))
    cr.paint()

    x0, y0 = (SCREEN[0] - W) // 2, SCREEN[1] // 2 - up - H // 2
    m = 30               # a margin, because the edge bends the picture
    wall = ImageOps.fit(Image.open(WALL).convert("RGB"), SCREEN, Image.LANCZOS)
    wall = wall.crop((x0 - m, y0 - m, x0 + W + m, y0 + H + m)).resize(((W + 2 * m) * S, (H + 2 * m) * S), Image.BICUBIC)
    wall = wall.filter(ImageFilter.GaussianBlur((BAR_SOFT if bar else SOFT) * S))
    glass = lens(mask, wall, *LENS[kind], **({"shading": BAR_SHADE} if bar else {}))
    # no shadow inside the glass itself
    cr.set_operator(cairo.OPERATOR_DEST_OUT)
    full_mask = mask.resize((W, H), Image.BOX)
    cr.set_source_surface(to_cairo(full_mask, full_mask, full_mask, full_mask))
    cr.paint()
    cr.set_operator(cairo.OPERATOR_ADD)
    cr.set_source_surface(to_cairo(*glass.split()))
    cr.paint()

    tmp = f"{out}.{os.getpid()}"
    surface.write_to_png(tmp)
    os.replace(tmp, out)     # swap in one go, so hyprlock never sees half a picture


def only_one(name):
    """False if another glass.py is already drawing this"""
    import fcntl
    global busy              # stays open, and so locked, until this program ends
    busy = open(f"{RUN}/{name}.busy", "w")
    try:
        fcntl.flock(busy, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return False
    return True


def cached(start):
    return [f"{CACHE}/{f}" for f in os.listdir(CACHE) if f.startswith(start) and f.endswith(".png")]


def picture(kind, hhmm=""):
    """path of the clock, password or player picture, drawn first if needed"""
    now = time.strftime("%H%M")
    hhmm = hhmm or now       # clock.sh also asks for the next minute
    out = f"{CACHE}/clock-{hhmm}.png" if kind == "clock" else f"{CACHE}/glass-{kind}.png"
    newest = max(os.path.getmtime(WALL), os.path.getmtime(__file__))
    if not os.path.exists(out) or os.path.getmtime(out) < newest:
        os.makedirs(CACHE, exist_ok=True)
        try:
            if kind == "clock":
                draw_clock(out, hhmm)
                for old in cached("clock-"):
                    if old not in (out, f"{CACHE}/clock-{now}.png"):
                        os.remove(old)
            else:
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

    glass("player")
    cover = art()
    try:
        rounded(cover, 50, 50, 12, -141, -132)
    except (OSError, ValueError, SyntaxError):      # not a picture, or a broken one
        if cover.startswith(CACHE.removesuffix("/live")):
            os.remove(cover)     # download it again next time
        cover = DIR + "/no-art.png"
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
    import zlib
    os.makedirs(CACHE, exist_ok=True)
    if not only_one("lock-panel"):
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
elif kind == "clock":
    if only_one("lock-clock"):
        print(picture(kind, *sys.argv[2:3]))
elif kind in PLACES:
    print(picture(kind))
else:
    sys.exit("usage: glass.py clock|password|player|panel")
