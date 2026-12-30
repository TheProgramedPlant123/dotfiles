"""KDE color scheme: Breeze Dark's roles, white text, folder blue kept."""
import sys
T, off, D = '255,255,255', '165,165,170', '12,12,16'
def sec(n, bg=D, alt='30,30,36', fg=T): return f"""[{n}]
BackgroundAlternate={alt}
BackgroundNormal={bg}
DecorationFocus=61,174,233
DecorationHover=61,174,233
ForegroundActive=61,174,233
ForegroundInactive={off}
ForegroundLink=124,200,245
ForegroundNegative=218,68,83
ForegroundNeutral=246,116,0
ForegroundNormal={fg}
ForegroundPositive=39,174,96
ForegroundVisited=190,150,230

"""
o = "[General]\nColorScheme=ClearGlass\nName=ClearGlass\nAccentColor=61,174,233\n\n[KDE]\ncontrast=4\n\n"
for n in ('Button','Complementary','Tooltip'): o += sec('Colors:'+n)
o += sec('Colors:View', alt='255,255,255,0')   # no stripes in Details view
for n in ('Header','Window'): o += sec('Colors:'+n, D+',0')   # see-through: the status bar paints itself with this
o += sec('Colors:Selection', '61,174,233', '61,174,233')
open(sys.argv[1], 'w').write(o)
