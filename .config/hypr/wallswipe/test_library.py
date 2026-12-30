import json, os, shutil, struct, subprocess, sys, tempfile, textwrap, time, unittest
HERE = os.path.dirname(os.path.abspath(__file__))

# plays "folder": copies its look.png to --screenshot, or misbehaves on request
FAKE = '''#!/usr/bin/env python3
import os, shutil, sys, time
a = sys.argv[1:]; bg = a[a.index("--bg") + 1]; shot = a[a.index("--screenshot") + 1]
open(os.environ["FAKE_LOG"], "a").write(repr(a) + "\\n")
how = open(bg + "/how").read() if os.path.exists(bg + "/how") else "ok"
if how == "exit": sys.exit(1)
if how == "texture": print("Cannot resolve user texture background for pass", flush=True)
look = bg + "/look.png"
if not os.path.exists(look): look = os.path.dirname(os.environ["FAKE_LOG"]) + "/look.png"
if how != "hang": shutil.copy(look, shot)
time.sleep(60)
'''

class Library(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory(); t = self.t.name
        self.shop, self.out = t + '/shop', t + '/out'
        os.mkdir(self.shop); os.mkdir(t + '/bin'); self.player = t + '/bin/player'; self.log = t + '/log'
        open(self.player, 'w').write(FAKE); os.chmod(self.player, 0o755)
        subprocess.run(['magick', '-size', '64x36', 'plasma:red-blue', t + '/look.png'], check=True)
        subprocess.run(['magick', '-size', '64x36', 'xc:black', t + '/black.png'], check=True)
        self.screen('1')
    def screen(self, on):
        open(self.t.name + '/bin/hyprctl', 'w').write(f'#!/bin/sh\necho "Monitor T (ID 0):"; echo "dpmsStatus: {on}"\n')
        os.chmod(self.t.name + '/bin/hyprctl', 0o755)
    def tearDown(self): self.t.cleanup()
    def add(self, id, title, how='ok', look='look', **more):
        d = f'{self.shop}/{id}'; os.makedirs(d, exist_ok=True)
        p = {'title': title, 'type': 'scene', 'file': 'scene.json', **more}
        json.dump({k: v for k, v in p.items() if v is not None}, open(d + '/project.json', 'w'))
        open(d + '/scene.pkg', 'w').close(); open(d + '/how', 'w').write(how)
        os.path.exists(d + '/look.png') or os.symlink(f'{self.t.name}/{look}.png', d + '/look.png')
        return d
    def run_it(self, code=0):
        r = subprocess.run([sys.executable, HERE + '/library.py', '--workshop', self.shop, '--out', self.out,
                            '--player', self.player, '--engine', self.t.name + '/engine', '--skip', self.t.name + '/skip', '--light', self.t.name + '/light',
                            '--wall', self.t.name + '/wall.jpg', '--wait', '2', '--screen', 'TEST', '--size', '64x36'],
                           env={**os.environ, 'FAKE_LOG': self.log, 'PATH': self.t.name + '/bin:' + os.environ['PATH']}, capture_output=True, text=True, timeout=50)
        self.assertEqual(r.returncode, code, r.stderr)
        return [l.split('\t') for l in open(self.out + '/list').read().splitlines()]
    def has(self, name): return os.path.exists(f'{self.out}/{name}')
    def runs(self): return len(open(self.log).read().splitlines()) if os.path.exists(self.log) else 0

    def test_order_and_odd_titles(self):
        self.add('1', 'telephone'); self.add('2', 'SCORN'); self.add('4', 'red\tsun\n🌅'); self.add('3', 'scorn')
        self.assertEqual(self.run_it(), [['4', 'red sun 🌅'], ['2', 'SCORN'], ['3', 'scorn'], ['1', 'telephone']])
        self.assertTrue(self.has('1.png'))
        self.assertEqual(open(self.out + '/1.args').read().splitlines(), ['scene', self.shop + '/1'])
        n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n)  # nothing is made twice

    def test_bad_ones_dont_stop_the_rest(self):
        self.add('1', 'a', how='exit'); self.add('2', 'b', how='hang'); self.add('3', 'c', look='black')
        self.add('5', 'e'); self.add('6', 'f', how='texture',
                 general={'properties': {'pic': {'type': 'scenetexture'}, 'sep': {'type': 'textinput'}}})
        self.add('7', 'g', type=None, file=None, dependency='6', preset={'sep': '/'})
        self.add('4', 'd', type=None, file=None, dependency='6', preset={'pic': 'files/x.png'})
        self.assertEqual(self.run_it(), [['5', 'e'], ['6', 'f'], ['7', 'g']])
        for i in '1234': self.assertTrue(self.has(i + '.bad'), i); self.assertFalse(self.has(i + '.png'))
        n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n + 4)  # it may have been bad luck: once more
        n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n)
        self.add('1', 'a'); os.utime(self.shop + '/1/project.json', (2e9, 2e9))  # updated: another chance
        self.assertEqual(self.run_it(), [['1', 'a'], ['5', 'e'], ['6', 'f'], ['7', 'g']])

    def test_screen_off_is_no_verdict(self):
        self.add('1', 'a', how='hang'); self.screen('0')
        self.assertEqual(self.run_it(code=75), [])  # 75: try again later
        self.assertFalse(self.has('1.bad'))
        self.add('1', 'a'); self.assertEqual(self.run_it(), [['1', 'a']])  # screen still off, but it draws

    def test_half_downloaded_waits(self):
        os.mkdir(self.shop + '/1'); d = self.add('2', 'b'); os.remove(d + '/scene.pkg')
        self.add('3', 'v', type='video', file='v.mp4')
        os.mkdir(self.shop + '/4'); open(self.shop + '/4/project.json', 'w').write('{"tit')
        self.assertEqual(self.run_it(), [])
        for i in '1234': self.assertFalse(self.has(i + '.bad'), i)
        self.assertEqual(self.runs(), 0)

    def test_preset_plays_its_base(self):
        base = self.add('9', 'base', general={'properties': {'on': {'type': 'bool'}, 'speed': {'type': 'slider'},
                        'pic': {'type': 'scenetexture'}, 'none': {'type': 'slider'}, 'text': {'type': 'textinput'}}})
        self.add('8', 'mine', type=None, file=None, dependency='9',
                 preset={'on': True, 'speed': 0.5, 'pic': 'files/x.png', 'none': None, 'gone': 1, 'text': 'a\nb'})
        self.add('7', 'orphan', type=None, file=None, dependency='123', preset={})
        self.assertEqual(self.run_it(), [['9', 'base'], ['8', 'mine']])
        self.assertEqual(open(self.out + '/8.args').read().splitlines(),
                         ['scene', '--set-property', 'on=1', '--set-property', 'speed=0.5',
                          '--set-property', f'pic={self.shop}/8/files/x.png', base])
        self.assertFalse(self.has('7.bad'))

    def test_unsubscribed_goes_away(self):
        self.add('1', 'a'); self.add('2', 'b'); self.run_it()
        os.rename(self.shop + '/1', self.t.name + '/gone')
        self.assertEqual(self.run_it(), [['2', 'b']])
        self.assertFalse(self.has('1.png') or self.has('1.args'))

    def test_skip(self):
        self.add('1', 'a'); self.add('2', 'b')
        open(self.t.name + '/skip', 'w').write('# broken ones\n1  a comment\n\n')
        self.assertEqual(self.run_it(), [['2', 'b']])
        open(self.t.name + '/skip', 'w').close()
        self.assertEqual(self.run_it(), [['1', 'a'], ['2', 'b']])

    def test_repaired_effects(self):
        e = self.t.name + '/engine'; os.makedirs(e + '/assets/shaders'); os.mkdir(e + '/assets/fonts')
        broken = 'float g;\nfloat ComputeSoftBlend(vec4 c)\n{ return SOFTBLEND_DEPTH_SAMPLER; }\n'
        head = e + '/assets/shaders/common_softblending.h'
        open(head, 'w').write(broken); open(e + '/assets/fonts/f', 'w').write('font')
        self.add('1', 'a'); self.add('2', 'b', how='exit'); self.run_it()
        mine = self.out + '/../assets/shaders/common_softblending.h'
        self.assertEqual(open(mine).read(), broken.replace('float Comp', '#ifdef SOFTBLEND_DEPTH_SAMPLER\nfloat Comp') + '#endif\n')
        self.assertEqual(open(head).read(), broken)  # Steam's stays as it was
        self.assertTrue(os.path.exists(self.out + '/../assets/fonts/f'))
        self.assertIn('--assets-dir', open(self.log).read()); self.run_it(); n = self.runs()
        self.run_it(); self.assertEqual(self.runs(), n)
        os.remove(head); open(head, 'w').write('new\n'); os.utime(head, (2e9, 2e9))  # Steam updated the app
        self.run_it()
        self.assertEqual(open(mine).read(), 'new\n')
        self.assertEqual(self.runs(), n + 1)  # only the one that didn't play gets another chance

    def test_new_way_of_making_them_keeps_the_old_until_done(self):
        self.add('1', 'a'); self.run_it(); open(self.out + '/1.ver', 'w').write('old')
        open(self.shop + '/1/how', 'w').write('hang')
        # the list must name it while its still is being remade
        p = subprocess.Popen([sys.executable, HERE + '/library.py', '--size', '64x36', '--workshop', self.shop, '--out', self.out, '--player',
                              self.player, '--engine', self.t.name + '/engine', '--skip', '/none', '--wall', '/none', '--wait', '2', '--screen', 'T'],
                             env={**os.environ, 'FAKE_LOG': self.log})
        import time; time.sleep(1)
        self.assertIn('1\ta', open(self.out + '/list').read()); self.assertTrue(self.has('1.png')); p.wait()

    def test_current_wallpaper_follows_its_new_still(self):
        d = self.add('1', 'a'); self.run_it(); wall = self.t.name + '/wall.jpg'
        import filecmp, shutil
        shutil.copy(self.out + '/1.png', wall); os.remove(d + '/look.png')
        subprocess.run(['magick', '-size', '64x36', 'plasma:green-white', d + '/look.png'], check=True)
        os.utime(d + '/project.json', (2e9, 2e9)); self.run_it()
        self.assertTrue(filecmp.cmp(wall, self.out + '/1.png', shallow=False))
        self.assertTrue(filecmp.cmp(wall, d + '/look.png', shallow=False))
        open(wall, 'w').write('another'); os.utime(d + '/project.json', (2.1e9, 2.1e9)); self.run_it()
        self.assertEqual(open(wall).read(), 'another')

    def video(self, id, size, codec='libx264'):
        d = self.add(id, 'v' + id, type='video', file='a film.mp4')
        subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-y', '-f', 'lavfi', '-i', f'testsrc=s={size}:r=10:d=1', '-c:v', codec, d + '/a film.mp4'], check=True)
        return d
    def test_big_videos_get_a_small_copy(self):
        big = self.video('1', '256x144'); ok = self.video('2', '80x46')
        self.add('3', 'v3', type='video', file='x.mp4'); open(self.shop + '/3/x.mp4', 'w').write('no video')
        self.assertEqual([i for i, _ in self.run_it()], ['1', '2', '3'])
        small = os.path.realpath(self.out + '/..') + '/small/1'
        last = lambda i: os.path.realpath(open(f'{self.out}/{i}.args').read().splitlines()[-1])
        self.assertEqual(last(1), small); self.assertEqual(last(2), os.path.realpath(ok)); self.assertEqual(last(3), os.path.realpath(self.shop + '/3'))
        name = json.load(open(small + '/project.json'))['file']
        probe = lambda f: subprocess.run(['ffprobe', '-v', 'error', '-count_frames', '-show_entries', 'stream=width,height,nb_read_frames',
                                          '-of', 'csv=p=0', f], capture_output=True, text=True).stdout.strip()
        self.assertEqual(probe(small + '/' + name), '64,36,10')  # no frame lost, or it wouldn't loop smoothly
        self.assertEqual(sorted(os.listdir(big)), ['a film.mp4', 'how', 'look.png', 'project.json', 'scene.pkg'])  # Steam's stays as it was
        n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n)
        open(self.t.name + '/skip', 'w').write('1 not wanted\n'); self.run_it()
        self.assertFalse(os.path.exists(small))
        open(self.t.name + '/skip', 'w').close()
        self.assertIn(['1', 'v1'], self.run_it()); self.assertEqual(last(1), small); self.assertTrue(os.path.exists(small + '/' + name))

    def test_old_small_copy_stays_until_the_new_one_is_ready(self):
        big = self.video('1', '256x144'); self.run_it()
        small = os.path.realpath(self.out + '/..') + '/small/1'
        real, seen = shutil.which('ffmpeg'), self.t.name + '/seen'
        fake = self.t.name + '/bin/ffmpeg'
        os.makedirs(os.path.dirname(fake), exist_ok=True)
        with open(fake, 'w') as f: f.write(f'#!/bin/sh\n[ -s "{small}/video.mp4" ] && echo there >> "{seen}" || echo gone >> "{seen}"\nexec "{real}" "$@"\n')
        os.chmod(fake, 0o755)
        t = time.time() + 5; os.utime(big + '/project.json', (t, t))  # Steam updated it
        self.run_it()
        self.assertEqual(set(open(seen).read().split()), {'there'})
        self.assertEqual(sorted(os.listdir(small)), ['project.json', 'video.mp4'])
        self.video('1', '64x36'); os.utime(big + '/project.json', (t + 5, t + 5))  # now it is small itself
        self.run_it(); self.run_it()
        self.assertEqual(os.path.realpath(open(self.out + '/1.args').read().splitlines()[-1]), os.path.realpath(big))
        self.assertFalse(os.path.exists(small))

    def scene(self, id, w, h, more=()):
        d = self.add(id, 's' + id)
        s = {'general': {'orthogonalprojection': {'width': w, 'height': h}}, 'objects': [
            {'image': 'models/a.json', 'origin': '100.0 50.0 0.0', 'size': f'{w}.0 {h}.0', 'scale': '1.0 1.0 1.0'},
            {'particle': 'particles/b.json', 'origin': '10.0 20.0 4.0', 'scale': '2.0 3.0 1.0'},
            {'image': 'models/util/fullscreenlayer.json', 'size': '8.0 8.0'}, *more]}
        files = [(b'a.tex', b'picture'), (b'scene.json', json.dumps(s).encode()), (b'b.tex', b'more')]
        b, at = struct.pack('<I', 8) + b'PKGV0013' + struct.pack('<I', len(files)), 0
        for n, x in files: b += struct.pack('<I', len(n)) + n + struct.pack('<II', at, len(x)); at += len(x)
        open(d + '/scene.pkg', 'wb').write(b + b''.join(x for _, x in files))
        return d
    def unpack(self, f):
        b = open(f, 'rb').read(); n = struct.unpack_from('<I', b, 12)[0]; p, e = 16, []
        for _ in range(n):
            l = struct.unpack_from('<I', b, p)[0]; name = b[p + 4:p + 4 + l]; at, size = struct.unpack_from('<II', b, p + 4 + l)
            e.append((name.decode(), at, size)); p += 12 + l
        return {name: b[p + at:p + at + size] for name, at, size in e}
    def test_named_scenes_get_a_light_copy(self):
        big = self.scene('1', 256, 144); self.scene('2', 256, 144); self.scene('3', 68, 38); self.add('4', 's4')
        before = open(big + '/scene.pkg', 'rb').read()
        last = lambda i: os.path.realpath(open(f'{self.out}/{i}.args').read().splitlines()[-1])
        steams = lambda i: os.path.realpath(f'{self.shop}/{i}')
        small = os.path.realpath(self.out + '/..') + '/small/1'
        self.run_it(); self.assertEqual(last(1), steams(1)); n = self.runs()
        open(self.t.name + '/light', 'w').write('# heavy\n1 a\n3 small already\n4 an empty file\n')
        self.assertEqual([i for i, _ in self.run_it()], ['1', '2', '3', '4'])
        self.assertEqual([last(i) for i in (1, 2, 3, 4)], [small, steams(2), steams(3), steams(4)])
        self.assertEqual(self.runs(), n + 3)  # the one that isn't named was left alone
        f = self.unpack(small + '/scene.pkg'); s = json.loads(f['scene.json']); o = s['objects']
        self.assertEqual((f['a.tex'], f['b.tex']), (b'picture', b'more'))
        self.assertEqual(s['general']['orthogonalprojection'], {'width': 64, 'height': 36})  # just covers the screen
        num = lambda t: [float(x) for x in t.split()]
        self.assertEqual((num(o[0]['origin']), num(o[0]['size']), num(o[0]['scale'])), ([25, 12.5, 0], [64, 36], [1, 1, 1]))
        self.assertEqual((num(o[1]['origin']), num(o[1]['scale'])), ([2.5, 5, 1], [.5, .75, .25]))
        self.assertEqual(o[2], {'image': 'models/util/fullscreenlayer.json', 'size': '8.0 8.0'})
        self.assertEqual(open(big + '/scene.pkg', 'rb').read(), before)  # Steam's stays as it was
        n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n)
        open(self.t.name + '/light', 'w').close(); self.run_it(); self.run_it()
        self.assertEqual(last(1), steams(1)); self.assertFalse(os.path.exists(small))

    def test_light_copy_of_a_not_so_large_scene(self):  # under twice the screen, with a blur, and sparks of the usual size
        blur = lambda name: {'file': f'effects/{name}/effect.json', 'passes': [{'id': 1}, {'constantshadervalues': {'scale': '1 2', 'other': '4'}}]}
        self.scene('1', 120, 68, [{'particle': 'p.json', 'origin': '0 0 0'},
                                  {'image': 'models/c.json', 'effects': [blur('blur'), blur('localcontrast'), blur('waterwaves'),
                                      {'file': 'effects/shine/effect.json', 'passes': [{'id': n} for n in range(5)]}]}])
        open(self.t.name + '/light', 'w').write('1\n'); self.run_it()
        s = json.loads(self.unpack(os.path.realpath(self.out + '/..') + '/small/1/scene.pkg')['scene.json'])
        canvas, by = s['general']['orthogonalprojection'], 64 / 120
        self.assertEqual(canvas, {'width': 64, 'height': 36})
        near = lambda text, want: [self.assertAlmostEqual(float(a), b, 4) for a, b in zip(text.split(), want, strict=True)]
        near(s['objects'][3]['scale'], [by] * 3)
        a, b, c = [e['passes'][1]['constantshadervalues'] for e in s['objects'][4]['effects'][:3]]
        near(a['scale'], [by, 2 * by]); near(b['scale'], [by, 2 * by]); self.assertEqual((c['scale'], a['other']), ('1 2', '4'))
        glow = [p.get('constantshadervalues') for p in s['objects'][4]['effects'][3]['passes']]  # nothing set: it was 1 1
        self.assertEqual((glow[:2], glow[4]), ([None, None], None)); near(glow[2]['blurscale'], [by, by]); near(glow[3]['blurscale'], [by, by])

    def test_light_copy_of_a_full_hd_scene(self):
        self.scene('1', 90, 51); open(self.t.name + '/light', 'w').write('1\n'); self.run_it()
        s = json.loads(self.unpack(os.path.realpath(self.out + '/..') + '/small/1/scene.pkg')['scene.json'])
        self.assertEqual(s['general']['orthogonalprojection'], {'width': 64, 'height': 36})

    def test_odd_project_doesnt_stop_the_rest(self):
        self.add('1', 'a'); self.add('9', 'base', general={'properties': {'x': None, 'y': {'type': 'color'}}})
        self.add('7', 'c', type=None, file=None, dependency='9', preset={'x': 1})
        self.add('8', 'd', type=None, file=None, dependency='9', preset={'y': 'a\0b'})
        self.assertEqual(self.run_it(), [['1', 'a'], ['9', 'base']])

    def test_update_that_leaves_project_json(self):
        d = self.add('1', 'a'); self.run_it(); n = self.runs(); self.run_it(); self.assertEqual(self.runs(), n)
        open(d + '/scene.pkg', 'w').write('new'); self.run_it(); self.assertEqual(self.runs(), n + 1)
        self.run_it(); self.assertEqual(self.runs(), n + 1)

    def test_updated_one_stays_in_the_list_until_done(self):
        d = self.add('1', 'a'); self.run_it(); os.utime(d + '/project.json', (1.9e9, 1.9e9))
        open(d + '/how', 'w').write('hang'); self.screen('0')
        self.assertEqual(self.run_it(code=75), [['1', 'a']]); self.assertTrue(self.has('1.png'))

    def test_shop_missing_keeps_the_list(self):
        self.add('1', 'a'); self.run_it(); os.rename(self.shop, self.shop + 'x')
        self.assertEqual(self.run_it(), [['1', 'a']])

if __name__ == '__main__': unittest.main()
