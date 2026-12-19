# industrial-hud: chamfered steel plates, safety yellow, JetBrains Mono.
# Called by tools/themes/build.py; also writes the big display font.
import shutil
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

MONO = 'JetBrainsMono Nerd Font Mono'
YEL, PLATE, PANEL, EDGE = '#FFC400', '#1b1d1f', '#121314', '#444444'
NAMES = ['INSTALL', 'WIPE', 'BACKUP', 'RESTORE', 'MOUNT', 'FILES', 'ADVANCED', 'REBOOT']


def big_font(b, kv):
    # 170 px cells for the big percent and state word (BigFontText).
    out = Path(__file__).parent
    with tempfile.TemporaryDirectory() as tmp:
        b.build_font({'art.font': MONO, 'art.font_size': '170'}, Path(tmp))
        shutil.copy(Path(tmp) / 'font.png', out / 'big.png')


def spaced(d, xy, s, f, fill, sp):
    x, y = xy
    for ch in s:
        d.text((x, y), ch, font=f, fill=fill, anchor='ls')
        x += f.getlength(ch) + sp


def scene(b, kv, geo, selected, page):
    if not selected and not page:
        big_font(b, kv)
    rgb = b.rgb
    img = Image.new('RGB', (b.W, b.H), rgb(kv.get('bg')))
    d = ImageDraw.Draw(img)
    f_title, f_sub = b.font(MONO, 70, True), b.font(MONO, 32)
    f_num, f_lab, f_tag = b.font(MONO, 34, True), b.font(MONO, 50, True), b.font(MONO, 36, True)

    # Header plate (on sub pages it leaves room for the back arrow).
    hx = 170 if page else 40
    # Sub pages: a taller plate that holds the engine's page name (big type).
    b.chamfer(d, (hx, 146, 1040 - hx, 244) if page else (hx, 160, 1040 - hx, 170), rgb(PLATE), rgb(YEL), 3)
    if not page:  # sub pages: the engine writes the page name on the plate
        d.text((hx + 40, 240), 'RCV-A52SXQ', font=f_title, fill=rgb(YEL), anchor='ls')
        d.text((hx + 40, 300), 'SYS 9.3 · LINEAGE RECOVERY', font=f_sub, fill=rgb('#999999'), anchor='ls')

    if page:
        ax, ay, aw, ah = geo['page_activity']
        b.chamfer(d, (ax - 6, ay - 6, aw + 12, ah + 12), rgb(PANEL), rgb(YEL), 3)
        return img

    for i, (x, y, w, h) in enumerate(geo['items']):
        sel = selected
        b.chamfer(d, (x, y, w, h), rgb(YEL) if sel else rgb(PLATE), None if sel else rgb(EDGE), 2)
        d.text((x + 40, y + 70), f'0{i + 1}', font=f_num, fill=rgb('#0c0d0e') if sel else rgb(YEL), anchor='ls')
        d.text((x + 40, y + 135), NAMES[i], font=f_lab, fill=rgb('#0c0d0e') if sel else rgb('#eeeeee'), anchor='ls')

    ax, ay, aw, ah = geo['activity']
    b.chamfer(d, (ax, ay, aw, ah), rgb(PANEL), rgb(YEL), 3)
    # Tag in the top right corner: the big state word owns the left.
    tw = sum(f_tag.getlength(c) for c in 'TASK') + 6 * 3
    spaced(d, (ax + aw - 40 - tw, ay + 70), 'TASK', f_tag, rgb(YEL), 6)

    cx, cy, cw, ch = geo['console']
    b.chamfer(d, (cx, cy, cw, ch), rgb(PLATE), rgb(YEL), 2)
    f = b.font(MONO, 44, True)
    s = 'CONSOLE ▸'
    d.text((cx + (cw - f.getlength(s)) / 2, cy + ch / 2), s, font=f, fill=rgb(YEL), anchor='lm')
    return img
