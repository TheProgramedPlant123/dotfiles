#!/usr/bin/env python3
"""Makes the swipe's list of Wallpaper Engine wallpapers from Steam's folder.

In ~/.cache/wallswipe/live, for each wallpaper that plays:
    list      ID <tab> title, in swiping order
    ID.png    a still, screen size, taken by the player out of sight
    ID.args   its kind (scene/video/web), then what the player needs
    ID.bad    it wouldn't play; tried once more, then when it, the app or the player is updated
    ID.ver    what it was made with
and in ~/.cache/wallswipe/assets the app's effects, repaired (see effects()).
In ~/.cache/wallswipe/small, copies of videos much larger than the screen (see shrink())
and of the scenes in light.txt (see lighten()).
skip.txt, next to this file, names the ones to leave out.
Runs when the swipe starts and when Steam's folder changes, then exits; with
AGAIN if it couldn't finish now, and the swipe tries later.
"""
import argparse, concurrent.futures, fcntl, filecmp, json, os, re, shutil, signal, socket, struct, subprocess, sys, tempfile, threading, time

HOME = os.path.expanduser('~')
CEF = '/opt/linux-wallpaperengine/libcef.so'  # must load first, or web wallpapers crash
FPS = {'scene': 2, 'video': 1, 'web': 1}      # the still is the 5th frame, so 2.5 or 5 seconds in
AT_ONCE = 2
AGAIN = 75
SLIDE = os.path.dirname(os.path.abspath(__file__)) + '/slide.so'
SOFT = {'blur': 1, 'localcontrast': 1, 'shine': 2, 'godrays': 2}  # effects with two steps, from this one, that count in pixels
VERSION = '2'                                 # change it to have every still made again


def project(folder):
    """project.json, or None while Steam is still downloading"""
    try:
        with open(folder + '/project.json', encoding='utf-8-sig', errors='replace') as f:
            p = json.load(f)
        return p if isinstance(p, dict) else None
    except (OSError, ValueError):
        return None


def playable(folder, p):
    kind, name = str(p.get('type')).lower(), p.get('file')
    if kind not in FPS or not isinstance(name, str):
        return False
    return any(os.path.exists(f'{folder}/{n}') for n in ([name, 'scene.pkg'] if kind == 'scene' else [name]))


def describe(shop, id):
    """(title, kind, arguments ending in the folder), or None if it isn't all there"""
    folder = f'{shop}/{id}'
    p = project(folder)
    if p is None:
        return None
    title = ' '.join(str(p.get('title') or id).split())
    if playable(folder, p):
        return title, p['type'].lower(), [folder]
    # a preset: somebody's settings for another wallpaper
    base = str(p.get('dependency') or '')
    q = project(f'{shop}/{base}') if base.isdigit() else None
    if q is None or not playable(f'{shop}/{base}', q) or not isinstance(p.get('preset'), dict):
        return None
    known, args = (q.get('general') or {}).get('properties') or {}, []
    for key, value in p['preset'].items():
        what = known.get(key, {}).get('type')
        if value is None or what in (None, 'group', 'text'):
            continue
        if isinstance(value, bool):
            value = int(value)
        if what == 'scenetexture' and value:
            value = f'{folder}/{value}'
        if '\n' not in f'{key}{value}':
            args += ['--set-property', f'{key}={value}']
    return title, q['type'].lower(), args + [f'{shop}/{base}']


def write(path, text):
    with open(path + '.new', 'w', encoding='utf-8', errors='replace') as f:
        f.write(text)
    os.replace(path + '.new', path)


def blank(png):
    r = subprocess.run(['magick', png, '-format', '%[fx:standard_deviation]', 'info:'], capture_output=True, text=True)
    try:
        return float(r.stdout) < 0.002
    except ValueError:
        return True


def effects(engine, mine):
    """The app's December 2026 update includes a file inside an #if that the player
    ignores, so rain, snow and sparks fail to compile (its issue 761). Give it a
    copy of the effects with a guard in that file. Returns what the copy is of."""
    assets, name = engine + '/assets', 'shaders/common_softblending.h'
    try:
        stamp = f'{VERSION} {os.stat(assets).st_mtime_ns} {os.stat(f"{assets}/{name}").st_mtime_ns}'
    except OSError:
        shutil.rmtree(mine, ignore_errors=True)
        return ''
    try:
        with open(mine + '/made-from') as f:
            if f.read() == stamp:
                return stamp
    except OSError:
        pass

    def take(a, b):  # links cost no space; what gets edited is a real copy
        try:
            if '/shaders/' in a:
                raise OSError
            os.link(a, b)
        except OSError:
            shutil.copy2(a, b)

    shutil.rmtree(mine + '.new', ignore_errors=True)
    shutil.copytree(assets, mine + '.new', copy_function=take)
    with open(f'{mine}.new/{name}', encoding='utf-8', errors='surrogateescape') as f:
        head, func, body = f.read().partition('float ComputeSoftBlend')
    if func and '#ifdef SOFTBLEND_DEPTH_SAMPLER' not in head:
        write(f'{mine}.new/{name}', f'{head}#ifdef SOFTBLEND_DEPTH_SAMPLER\n{func}{body.rstrip()}\n#endif\n')
    write(mine + '.new/made-from', stamp)
    shutil.rmtree(mine, ignore_errors=True)
    os.rename(mine + '.new', mine)
    return stamp


one_film = threading.Lock()


def shrink(o, id, folder):
    """A 4K video on a small screen costs several times the work for the same picture:
    play a copy that just fills the screen. Returns the folder to play; Steam's own if
    it's small already or can't be copied."""
    small, (w, h) = f'{o.small}/{id}', o.size
    p = project(folder)
    film = f"{folder}/{p['file']}"
    r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height',
                        '-of', 'csv=p=0:s=x', film], capture_output=True, text=True)
    m = re.match(r'(\d+)x(\d+)', r.stdout)
    if not m or not w:
        return folder
    times = max(w / int(m[1]), h / int(m[2]))  # cover the screen
    if times > 1 / 1.5:
        return folder
    to = [2 * max(1, round(int(n) * times / 2)) for n in m.groups()]
    new = small + '.new'
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    start = ['ffmpeg', '-nostdin', '-v', 'error', '-y']
    middle = ['-i', film, '-map', '0:v:0', '-an', '-fps_mode', 'passthrough', '-vf']
    ways = [  # on the graphics chip, or else slowly
        [*start, '-hwaccel', 'vaapi', '-hwaccel_output_format', 'vaapi', *middle,
         f'scale_vaapi=w={to[0]}:h={to[1]}:format=nv12:mode=hq', '-c:v', 'h264_vaapi', '-rc_mode', 'CQP', '-qp', '18'],
        [*start, *middle, f'scale={to[0]}:{to[1]}:flags=lanczos', '-pix_fmt', 'yuv420p', '-c:v', 'libx264',
         '-preset', 'fast', '-crf', '17', '-threads', '2']]
    try:
        with one_film:
            for way in ways:
                if subprocess.run([*way, new + '/video.mp4'], stderr=subprocess.DEVNULL, timeout=1800).returncode == 0:
                    write(new + '/project.json', json.dumps({**p, 'file': 'video.mp4'}))
                    shutil.rmtree(small, ignore_errors=True)  # only now: the old one may be on screen
                    os.rename(new, small)
                    return small
    except (OSError, subprocess.TimeoutExpired):
        pass
    shutil.rmtree(new, ignore_errors=True)
    return folder


def lighten(o, id, folder):
    """A 4K scene runs every effect on a 4K picture, whatever the screen: play a copy
    laid out at a half, a quarter... of the size, as long as it covers the screen;
    one under twice the screen is made to just cover it.
    Returns the folder to play; Steam's own if it can't be done."""
    def scaled(text, by):  # "x y z"
        return ' '.join(f'{float(n) * by:.5f}' for n in text.split())

    small, (w, h) = f'{o.small}/{id}', o.size
    try:
        with open(folder + '/scene.pkg', 'rb') as f:
            b = f.read()
        at, files = 0, []

        def number():
            nonlocal at
            at += 4
            return struct.unpack_from('<I', b, at - 4)[0]

        def name():
            nonlocal at
            n = number()
            at += n
            return b[at - n:at]

        kind = name()
        for _ in range(number()):
            files.append((name(), number(), number()))
        files = [(n, b[at + start:at + start + size]) for n, start, size in files]
        s = json.loads(dict(files)[b'scene.json'])
        canvas, by = s['general']['orthogonalprojection'], 1
        while canvas['width'] * by / 2 >= w and canvas['height'] * by / 2 >= h:
            by /= 2
        if by == 1:
            by = max(w / canvas['width'], h / canvas['height'])
        if by > 0.9 or not w:
            return folder
        for side in ('width', 'height'):
            canvas[side] = round(canvas[side] * by)
        for thing in s['objects']:
            if str(thing.get('image')).startswith('models/util/'):  # always as large as the canvas
                continue
            if thing.get('particle'):
                thing.setdefault('scale', '1 1 1')
            for effect in thing.get('effects') or []:
                first = SOFT.get(effect['file'].split('/')[-2])
                for step in effect['passes'][first:first + 2] if first else []:
                    values = step['constantshadervalues'] = step.get('constantshadervalues') or {}
                    for key in ('scale', 'blurscale'):  # its name depends on the effect's age
                        values[key] = scaled(values.get(key) or '1 1', by)
            for key in ('origin', 'size' if thing.get('image') else 'scale'):
                if key in thing:
                    thing[key] = scaled(thing[key], by)
    except (OSError, struct.error, ValueError, LookupError, TypeError, AttributeError, ZeroDivisionError) as e:
        print(id, 'stays heavy:', repr(e), file=sys.stderr)
        return folder
    files = [(n, json.dumps(s).encode() if n == b'scene.json' else data) for n, data in files]
    head, start = struct.pack('<I', len(kind)) + kind + struct.pack('<I', len(files)), 0
    for n, data in files:
        head += struct.pack('<I', len(n)) + n + struct.pack('<II', start, len(data))
        start += len(data)
    new = small + '.new'
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    with open(new + '/scene.pkg', 'wb') as f:
        f.write(head + b''.join(data for _, data in files))
    shutil.copyfile(folder + '/project.json', new + '/project.json')
    shutil.rmtree(small, ignore_errors=True)
    os.rename(new, small)
    return small


def screen_off():
    if subprocess.run(['pgrep', '-x', 'hyprlock'], stdout=subprocess.DEVNULL).returncode == 0:
        return True
    r = subprocess.run(['hyprctl', 'monitors'], capture_output=True, text=True)
    return 'dpmsStatus: 0' in r.stdout


class Asleep(Exception):
    """the screen is off or locked, that may be why it failed: try another time"""


def still(o, id, kind, args, stamp):
    """play it hidden, keep its picture; True if it works"""
    out = f'{o.out}/{id}'
    if kind == 'video':
        args = [*args[:-1], shrink(o, id, args[-1])]
    elif kind == 'scene' and id in o.light:
        args = [*args[:-1], lighten(o, id, args[-1])]
    with tempfile.TemporaryDirectory(dir=o.out, prefix='tmp-', ignore_cleanup_errors=True) as tmp:
        shot, env = tmp + '/shot.png', {**os.environ, 'TMPDIR': tmp}
        load = [f for f in ([CEF] if kind == 'web' else []) + [SLIDE] if os.path.exists(f)]
        env['LD_PRELOAD'] = ':'.join(load)
        # slide.c draws below the screen: also when that's off, or a fullscreen app covers it
        mine, theirs = socket.socketpair()
        env['LIVE_FD'], env['LIVE_HEIGHT'] = str(theirs.fileno()), '9000'
        with open(tmp + '/log', 'w') as log:
            p = subprocess.Popen(
                [o.player, '--silent', '--no-audio-processing', '--fps', str(FPS[kind]), '--layer', 'background',
                 '--disable-mouse', '--no-fullscreen-pause', '--scaling', 'fill', *o.assets, *args[:-1], '--screenshot', shot,
                 '--screen-root', o.screen, '--bg', args[-1]],
                stdin=subprocess.DEVNULL, stdout=log, stderr=log, env=env, start_new_session=True,
                pass_fds=[theirs.fileno()])
            try:
                end = time.monotonic() + o.wait
                while time.monotonic() < end and p.poll() is None and not os.path.exists(shot):
                    time.sleep(0.1)
                time.sleep(0.3)  # let it finish writing
            finally:
                try:
                    os.killpg(p.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                p.wait()
                mine.close()
                theirs.close()
        with open(tmp + '/log', errors='replace') as f:
            # harmless in most, but a preset with its own pictures is nothing without them
            missing = 'Cannot resolve user texture' in f.read() and any(f'={o.workshop}/' in a for a in args)
        good = os.path.exists(shot) and not missing and not blank(shot)
        if not good and screen_off():
            raise Asleep
        again = not good and not os.path.exists(out + '.bad')
        for end in ('.bad',) if good else ('.png', '.args'):
            if os.path.exists(out + end):
                os.remove(out + end)
        write(out + '.ver', version(o, id, kind) if good else 'once' if again else o.tools)
        if good:
            write(out + '.args', '\n'.join([kind, *args]) + '\n')
            try:  # the swipe knows the current wallpaper by its bytes
                current = filecmp.cmp(out + '.png', o.wall, shallow=False)
            except OSError:
                current = False
            os.replace(shot, out + '.png')
            if current:
                shutil.copyfile(out + '.png', o.wall + '.new')
                os.replace(o.wall + '.new', o.wall)
        else:
            write(out + '.bad', '')
        done = out + ('.args' if good else '.bad')
        os.utime(done, (stamp, stamp))
        return good


def played(o, id, d):
    """the folder it plays from, as ID.args has it"""
    try:
        with open(f'{o.out}/{id}.args') as f:
            return f.read().splitlines()[-1]
    except (OSError, IndexError):
        return d[2][-1]


def version(o, id, kind):  # another screen size: other small copies
    small = kind == 'video' or kind == 'scene' and id in o.light
    return VERSION + (f' {o.size[0]}x{o.size[1]}' if small else '')


def named(path):
    """the IDs in skip.txt or light.txt"""
    try:
        with open(path) as f:
            return {line.split()[0] for line in f if line.strip()}
    except OSError:
        return set()


def made(out, id, stamp):
    """('args' or 'bad', made with), or (None, None); both carry the time of their project.json"""
    try:
        with open(f'{out}/{id}.ver') as f:
            ver = f.read()
    except OSError:
        ver = ''
    for end in ('args', 'bad'):
        try:
            if abs(os.stat(f'{out}/{id}.{end}').st_mtime - stamp) < 1:
                return (end, ver) if end == 'bad' or os.path.exists(f'{out}/{id}.png') else (None, None)
        except OSError:
            pass
    return None, None


def touched(folder, ver):
    """has Steam changed it since? An update may leave project.json as it was"""
    try:
        made = os.stat(ver).st_mtime
        return any(made < f.stat().st_mtime < time.time() for f in os.scandir(folder))
    except OSError:
        return False


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--workshop', default=HOME + '/.local/share/Steam/steamapps/workshop/content/431960')
    a.add_argument('--out', default=HOME + '/.cache/wallswipe/live')
    a.add_argument('--player', default='linux-wallpaperengine')
    a.add_argument('--engine', default=HOME + '/.local/share/Steam/steamapps/common/wallpaper_engine')
    a.add_argument('--skip', default=os.path.dirname(os.path.abspath(__file__)) + '/skip.txt')
    a.add_argument('--light', default=os.path.dirname(os.path.abspath(__file__)) + '/light.txt')
    a.add_argument('--wall', default=HOME + '/Pictures/wallpaper.jpg')
    a.add_argument('--screen')
    a.add_argument('--size', help='of the screen, like 1366x768')
    a.add_argument('--wait', type=float, default=30, help='seconds before giving up on one')
    o = a.parse_args()
    if not os.path.isdir(o.workshop) or not shutil.which(o.player):
        return
    os.makedirs(o.out, exist_ok=True)
    lock = open(o.out + '/lock', 'w')
    fcntl.flock(lock, fcntl.LOCK_EX)  # a second run waits, then sees what changed since
    os.nice(10)
    for name in os.listdir(o.out):  # left by a run that was killed
        if name.startswith('tmp-'):
            shutil.rmtree(f'{o.out}/{name}', ignore_errors=True)
    if not o.screen or not o.size:
        m = re.search(r'^Monitor (\S+).*\n\s*(\d+x\d+)@', subprocess.run(['hyprctl', 'monitors'], capture_output=True, text=True).stdout, re.M)
        if not m:
            sys.exit(AGAIN)
        o.screen, o.size = o.screen or m[1], o.size or m[2]
    o.size = [int(n) for n in o.size.split('x')]
    o.small = os.path.dirname(os.path.abspath(o.out)) + '/small'

    mine = os.path.dirname(os.path.abspath(o.out)) + '/assets'
    o.tools = f'{effects(o.engine, mine)} {os.stat(os.path.realpath(shutil.which(o.player))).st_mtime_ns}'
    o.assets = ['--assets-dir', mine] if os.path.isdir(mine) else []
    skip, o.light = named(o.skip), named(o.light)

    ids = sorted((i for i in os.listdir(o.workshop) if i.isdigit()), key=int)
    for name in os.listdir(o.out):
        id, _, end = name.partition('.')
        if id.isdigit() and id not in ids:
            os.remove(f'{o.out}/{name}')
    for name in os.listdir(o.small) if os.path.isdir(o.small) else []:
        if name not in ids or name in skip:
            shutil.rmtree(f'{o.small}/{name}', ignore_errors=True)

    titles, todo = {}, []
    for id in ids:
        try:
            d = describe(o.workshop, id)
        except (AttributeError, TypeError, ValueError) as e:  # an odd project.json shouldn't stop the others
            print(id, repr(e), file=sys.stderr)
            continue
        if not d or id in skip:
            continue
        if played(o, id, d) != f'{o.small}/{id}':  # not used any more
            shutil.rmtree(f'{o.small}/{id}', ignore_errors=True)
        stamp = os.stat(f'{o.workshop}/{id}/project.json').st_mtime
        state, ver = made(o.out, id, stamp)
        if touched(d[2][-1], f'{o.out}/{id}.ver'):
            state = None
        # an updated one stays in the list with its old still until the new one is there
        if state != 'bad' and all(os.path.exists(f'{o.out}/{id}.{end}') for end in ('args', 'png')):
            titles[id] = d[0]
        if state is None or ver != (version(o, id, d[1]) if state == 'args' else o.tools) or not os.path.exists(played(o, id, d)):
            todo.append((id, d, stamp))

    def write_list():
        order = sorted(titles, key=lambda i: (titles[i].casefold(), int(i)))
        write(o.out + '/list', ''.join(f'{i}\t{titles[i]}\n' for i in order))

    write_list()
    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        jobs = {pool.submit(still, o, id, d[1], d[2], stamp): (id, d[0]) for id, d, stamp in todo}
        try:
            for job in concurrent.futures.as_completed(jobs):
                id, title = jobs[job]
                if job.exception() and not isinstance(job.exception(), Asleep):
                    print(id, repr(job.exception()), file=sys.stderr)
                elif job.result():
                    titles[id] = title
                else:
                    titles.pop(id, None)
                write_list()
        except Asleep:
            pool.shutdown(cancel_futures=True)
            sys.exit(AGAIN)


if __name__ == '__main__':
    main()
