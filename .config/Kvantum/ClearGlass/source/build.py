"""Build ClearGlass from Kvantum's KvFlat (by Tsu Jan, GPL-3)."""
import re, sys, xml.etree.ElementTree as ET
src, out = sys.argv[1], sys.argv[2]
NS = 'http://www.w3.org/2000/svg'
ET.register_namespace('', NS); ET.register_namespace('xlink', 'http://www.w3.org/1999/xlink')
tree = ET.parse(f'{src}/KvFlat.svg'); root = tree.getroot()
# parts redrawn as glass
MINE = 'button tbutton itemview menuitem menubaritem lineedit menu tooltip dialog window common group tabframe toolbar header scrollbarslider scrollbargroove ss tab splitter progress'.split()
SFX = r'(-(normal|focused|pressed|toggled|disabled|default)(-inactive)?)?(-(top|bottom|left|right|topleft|topright|bottomleft|bottomright))?$'
pat = re.compile('^(' + '|'.join(MINE) + ')' + SFX); pat2 = re.compile('^progress-pattern' + SFX)
DROP = re.compile('^(floating-tab|tabframe-.*junct)')   # KvFlat leftovers that clash with the glass tabs
KEEP = re.compile('-(handle|separator|grip|down|up|tick|check|radio|tearoff|arrow)')
for parent in list(root.iter()):
    for ch in list(parent):
        i = ch.get('id') or ''
        if DROP.match(i) or (pat.match(i) or pat2.match(i)) and not KEEP.search(i): parent.remove(ch)
g = ET.SubElement(root, f'{{{NS}}}g')
y = [2000]
root.set('height', '9000')
def path(i, d_parts, bbox):
    """bbox: invisible square, so the piece keeps its full size when drawn"""
    e = ET.SubElement(g, f'{{{NS}}}g', id=i)
    x, yy, w, h = bbox
    ET.SubElement(e, f'{{{NS}}}rect', x=f'{x}', y=f'{yy}', width=f'{w}', height=f'{h}', style='fill:#000;fill-opacity:0')
    for d, col, a in d_parts:
        if a > 0: ET.SubElement(e, f'{{{NS}}}path', d=d, style=f'fill:{col};fill-opacity:{a};stroke:none')
def rect(x, yy, w, h): return f'M{x},{yy}h{w}v{h}h{-w}z'
def pill(name, state, r, fill, a, rim=0, rimlow=None):
    """nine pieces of a rounded shape: corner radius r, 1px rim"""
    rimlow = rim if rimlow is None else rimlow
    L, M = r, 20; X0, Y0 = 20, y[0]; y[0] += 2*L + M + 12
    n = f'{name}-{state}'; W = '#ffffff'
    x1, x2, x3 = X0, X0+L+2, X0+L+2+M+2; y1, y2, y3 = Y0, Y0+L+2, Y0+L+2+M+2
    path(n, [(rect(x2, y2, M, M), fill, a)], (x2, y2, M, M))
    path(n+'-top', [(rect(x2, y1, M, L), fill, a), (rect(x2, y1, M, 1), W, rim)], (x2, y1, M, L))
    path(n+'-bottom', [(rect(x2, y3, M, L), fill, a), (rect(x2, y3+L-1, M, 1), W, rimlow)], (x2, y3, M, L))
    path(n+'-left', [(rect(x1, y2, L, M), fill, a), (rect(x1, y2, 1, M), W, (rim+rimlow)/2)], (x1, y2, L, M))
    path(n+'-right', [(rect(x3, y2, L, M), fill, a), (rect(x3+L-1, y2, 1, M), W, (rim+rimlow)/2)], (x3, y2, L, M))
    def corner(sfx, bx, by, cx, cy, p, q, sweep):
        # p, q: unit vectors from the centre to the two ends of the arc
        def pt(v, k): return f'{cx+v[0]*k},{cy+v[1]*k}'
        full = f'M{cx},{cy}L{pt(p,L)}A{L},{L} 0 0 {sweep} {pt(q,L)}z'
        ring = f'M{pt(p,L)}A{L},{L} 0 0 {sweep} {pt(q,L)}L{pt(q,L-1)}A{L-1},{L-1} 0 0 {1-sweep} {pt(p,L-1)}z'
        path(n+sfx, [(full, fill, a), (ring, W, rim if 'top' in sfx else rimlow)], (bx, by, L, L))
    corner('-topleft', x1, y1, x1+L, y1+L, (-1,0), (0,-1), 1)
    corner('-topright', x3, y1, x3, y1+L, (0,-1), (1,0), 1)
    corner('-bottomright', x3, y3, x3, y3, (1,0), (0,1), 1)
    corner('-bottomleft', x1, y3, x1+L, y3, (0,1), (-1,0), 1)
W, D = '#ffffff', '#0c0c10'
def states(name, r, normal, hover, on):
    for st, v in (('normal', normal), ('focused', hover), ('pressed', on), ('toggled', on)):
        pill(name, st, r, *v); pill(name, st+'-inactive', r, *v)
off, hov, sel = (W, 0), (W, .14, .22), (W, .22, .35)          # waybar's values
states('itemview', 8, off, hov, sel); states('menuitem', 6, off, hov, sel); states('menubaritem', 6, off, hov, sel)
states('tbutton', 8, off, hov, sel); states('button', 8, (W, .08, .22), hov, sel)
states('lineedit', 8, (W, 0, .30, .22), (D, .55, .60, .45), (D, .55, .60, .45))
states('tab', 8, off, hov, sel)
states('scrollbarslider', 4, (W, .30), (W, .45), (W, .55)); states('scrollbargroove', 4, off, off, off)
states('ss', 4, (W, .30), (W, .45), (W, .55))
states('splitter', 1, off, (W, .14), (W, .22)); states('toolbar', 2, off, off, off); states('header', 2, off, off, off)
states('common', 2, off, off, off); states('group', 8, (W, 0, .16), (W, 0, .16), (W, 0, .16)); states('tabframe', 8, (W, 0, .16), (W, 0, .16), (W, 0, .16))
states('progress', 3, (W, .15), (W, .15), (W, .15)); states('progress-pattern', 3, *[('#3daee9', 1)]*3)
pill('menu', 'normal', 12, D, .80, .38, .25); pill('tooltip', 'normal', 8, D, .80, .38, .25)
pill('dialog', 'normal', 1, D, .80); pill('window', 'normal', 1, W, 0)
pill('dialog', 'normal-inactive', 1, D, .80); pill('window', 'normal-inactive', 1, W, 0)
for i, n in enumerate(('itemview','menuitem','menubaritem','tbutton','button','lineedit')):   # markers: allow round corners on small items
    path(f'expand-{n}-normal', [(rect(200+20*i, 2000, 10, 10), W, 1)], (200+20*i, 2000, 10, 10))
root.insert(0, ET.Comment(' ClearGlass: modified 2026-12-28 from KvFlat, part of Kvantum (https://github.com/tsujan/Kvantum) by Tsu Jan (Pedram Pourang). License: GPL-3.0-or-later, see LICENSE-kvantum. '))
tree.write(f'{out}/ClearGlass.svg', encoding='utf-8', xml_declaration=True)

c = open(f'{src}/KvFlat.kvconfig').read()
def put(sec, **kw):
    global c
    m = re.search(rf'^\[{re.escape(sec)}\]\n', c, re.M)
    if not m: c += f'\n[{sec}]\n'; m = re.search(rf'^\[{re.escape(sec)}\]\n', c, re.M)
    end = re.search(r'^\[', c[m.end():], re.M); end = m.end() + end.start() if end else len(c)
    body = c[m.end():end]
    for k, v in kw.items():
        k = k.replace('__', '.')
        body = re.sub(rf'^{re.escape(k)}=.*\n', '', body, flags=re.M); body = f'{k}={v}\n' + body
    c = c[:m.end()] + body + c[end:]
def frame(sec, r, **kw): put(sec, frame__top=r, frame__bottom=r, frame__left=r, frame__right=r, **kw)
put('%General', author='"ClearGlass, modified from KvFlat by Tsu Jan (GPL-3.0-or-later)"', comment='"Fully clear glass for Dolphin, to match the top bar"',
    composite='true', translucent_windows='true', blurring='false', popup_blurring='false', reduce_window_opacity=0, reduce_menu_opacity=0,
    menu_shadow_depth=0, tooltip_shadow_depth=0, x11drag='none')
T = '#ffffffeb'
put('GeneralColors', **{k.replace('.', '__'): v for k, v in {
    'window.color':'#0c0c1000','inactive.window.color':'#0c0c1000','base.color':'#0c0c1000','inactive.base.color':'#0c0c1000','alt.base.color':'#ffffff0d',
    'button.color':'#3a3a40','light.color':'#5a5a60','mid.light.color':'#4a4a50','dark.color':'#0c0c10','mid.color':'#2a2a30',
    'highlight.color':'#3daee9','inactive.highlight.color':'#3daee9','text.color':T,'window.text.color':T,'button.text.color':T,
    'highlight.text.color':'#ffffff','disabled.text.color':'#ffffff73','tooltip.text.color':T,'tooltip.base.color':'#0c0c10','link.color':'#7cc8f5'}.items()})
put('Hacks', transparent_dolphin_view='true', blur_translucent='false', respect_darkness='false')
frame('PanelButtonCommand', 8, text__normal__color=T, text__focus__color='#ffffff')
for s in ('ItemView','LineEdit','PanelButtonTool','Tab','TabFrame','GroupBox','ToolTip'): frame(s, 8)
frame('ItemView', 8, text__margin__left=0, text__margin__right=0)
frame('ItemView', 6); frame('MenuItem', 6); frame('MenuBarItem', 6); frame('Menu', 12 - 4)
frame('Menu', 8); frame('ScrollbarSlider', 4); frame('ScrollbarTransientSlider', 4, interior='true', interior__element='ss')
frame('GenericFrame', 2); frame('Progressbar', 3); frame('ProgressbarContents', 3)
for s in ('PanelButtonCommand','PanelButtonTool','LineEdit','ItemView'):
    put(s, text__margin__top=0, text__margin__bottom=0)
# small frames keep rows compact; expansion keeps the corners round
for s, e in (('ItemView', 14), ('MenuItem', 14), ('PanelButtonTool', 18), ('LineEdit', 18), ('PanelButtonCommand', 18)): frame(s, 3, frame__expansion=e)
for s in ('ItemView', 'MenuItem'): frame(s, 2)
frame('LineEdit', 3, frame__expansion=18); frame('MenuBarItem', 2, frame__expansion=14)
put('Splitter', indicator__size=0)
put('Window', interior='true', interior__element='window'); put('Dialog', interior='true', interior__element='dialog')
open(f'{out}/ClearGlass.kvconfig', 'w').write(c)
