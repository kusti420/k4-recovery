# industrial-hud: a heavy-machinery control plate. Safety yellow on gunmetal,
# hazard chevrons, stencil-condensed Barlow Black, rivets in every corner.
# Called by tools/themes/build.py; also writes the big display font.
import shutil
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

YEL, INK, PLATE, PANEL, EDGE, DIM = '#FFC400', '#0c0d0e', '#1a1c1e', '#121314', '#3a3d40', '#8a8a8a'
BLACK, BOLD = 'Barlow Condensed:weight=210', 'Barlow Condensed:weight=200'
NAMES = ['INSTALL', 'WIPE', 'BACKUP', 'RESTORE', 'MOUNT', 'FILES', 'ADVANCED', 'REBOOT']


def big_font(b, kv):
    out = Path(__file__).parent
    with tempfile.TemporaryDirectory() as tmp:
        b.build_font({'art.font': BLACK, 'art.font_size': '200'}, Path(tmp))
        shutil.copy(Path(tmp) / 'font.png', out / 'big.png')


def hazard(img, box, c1, c2, step=36):
    """Diagonal chevron stripes clipped to box."""
    x0, y0, x1, y1 = box
    tile = Image.new('RGB', (x1 - x0, y1 - y0), c2)
    d = ImageDraw.Draw(tile)
    h = y1 - y0
    for x in range(-h, x1 - x0 + h, step * 2):
        d.polygon([(x, h), (x + step, h), (x + step + h, 0), (x + h, 0)], fill=c1)
    img.paste(tile, (x0, y0))


def rivets(d, box, c, r=6, inset=16):
    x, y, w, h = box
    for px, py in ((x + inset, y + inset), (x + w - inset, y + inset), (x + inset, y + h - inset), (x + w - inset, y + h - inset)):
        d.ellipse([px - r, py - r, px + r, py + r], fill=c)


def scene(b, kv, geo, selected, page):
    if not selected and not page:
        big_font(b, kv)
    rgb = b.rgb
    img = Image.new('RGB', (b.W, b.H), rgb(kv.get('bg')))
    d = ImageDraw.Draw(img)

    if page:
        # A hazard rule under the engine's headline: no frame for the
        # headline to collide with, arrow or not.
        hazard(img, (0, 384, b.W, 396), rgb(YEL), rgb(INK), 14)
        ax, ay, aw, ah = geo['page_activity']
        d = ImageDraw.Draw(img)
        b.chamfer(d, (ax - 6, ay - 6, aw + 12, ah + 12), rgb(PANEL), rgb(YEL), 3)
        return img

    # Hero: the machine's name plate, full-bleed yellow, black stencil type.
    d.rectangle([0, 160, b.W, 336], fill=rgb(YEL))
    hazard(img, (0, 160, 40, 336), rgb(INK), rgb(YEL), 22)
    hazard(img, (b.W - 40, 160, b.W, 336), rgb(INK), rgb(YEL), 22)
    d = ImageDraw.Draw(img)
    ft = b.font(BLACK, 168)
    d.text((70, 318), 'RECOVERY', font=ft, fill=rgb(INK), anchor='ls')
    fs = b.font(BOLD, 40)
    for k, s in enumerate(('UNIT A52SXQ', 'SYS 9.3', 'CLASS K4')):
        d.text((b.W - 76, 214 + k * 44), s, font=fs, fill=rgb(INK), anchor='rs')

    fn, fl = b.font(BLACK, 92), b.font(BOLD, 56)
    for i, (x, y, w, h) in enumerate(geo['items']):
        sel = selected
        b.chamfer(d, (x, y, w, h), rgb(YEL) if sel else rgb(PLATE), None if sel else rgb(EDGE), 2)
        if sel:  # a heavy black chevron edge on the lit plate
            hazard(img, (x + w - 46, y + 30, x + w - 20, y + h - 30), rgb(INK), rgb(YEL), 14)
            d = ImageDraw.Draw(img)
        rivets(d, (x, y, w, h), rgb(INK) if sel else rgb(EDGE), 5, 14)
        d.text((x + 34, y + 104), f'{i + 1:02d}', font=fn, fill=rgb(INK) if sel else rgb(YEL), anchor='ls')
        d.text((x + 34, y + 152), NAMES[i], font=fl, fill=rgb(INK) if sel else rgb('#eeeeee'), anchor='ls')

    ax, ay, aw, ah = geo['activity']
    b.chamfer(d, (ax, ay, aw, ah), rgb(PANEL), rgb(YEL), 3)
    # A hazard foot on the panel: the live text owns everything above it.
    hazard(img, (ax + 40, ay + ah - 52, ax + aw - 40, ay + ah - 28), rgb(YEL), rgb(PANEL), 20)
    d = ImageDraw.Draw(img)
    rivets(d, (ax, ay, aw, ah), rgb(EDGE), 6, 18)

    cx, cy, cw, ch = geo['console']
    b.chamfer(d, (cx, cy, cw, ch), rgb(PLATE), rgb(YEL), 3)
    f = b.font(BLACK, 64)
    s = 'CONSOLE  >>'
    d.text((cx + (cw - f.getlength(s)) / 2, cy + ch / 2), s, font=f, fill=rgb(YEL), anchor='lm')
    return img
