"""Status bar as a motorsport timing tower: the Activity strip under the
status bar is the live timing banner; the eight actions are grid slots with
big position numbers, Barlow Condensed caps, carbon black and signal yellow.
Selected slot turns into the yellow pit board. Nothing sits behind text that
the engine draws (the banner and pages are plain).
"""
from PIL import Image, ImageDraw

YEL, CARBON, TILE, PURPLE = (255, 212, 0), (8, 8, 8), (24, 24, 24), (168, 92, 255)
LABELS = ['INSTALL', 'WIPE', 'BACKUP', 'RESTORE', 'MOUNT', 'FILES', 'ADVANCED', 'REBOOT']
BLACK = 'Barlow Condensed:weight=210'
BOLD = 'Barlow Condensed:weight=200'


def checker(d, x, y, w, h, c, k=20):
    for j in range(0, h, k):
        for i in range(0, w, k):
            if (i // k + j // k) % 2 == 0:
                d.rectangle([x + i, y + j, x + min(i + k, w) - 1, y + min(j + k, h) - 1], fill=c)


def scene(b, kv, geo, selected, page):
    W, H = b.W, b.H
    img = Image.new('RGB', (W, H), CARBON)
    d = ImageDraw.Draw(img)
    if page:
        return img
    tx, ty, tw, th = geo['title']
    # Title: huge condensed headline, a chequered flag block on the right.
    ft = b.font(BLACK, 168)
    d.text((56, ty - 6), 'RECOVERY', font=ft, fill=(255, 255, 255))
    checker(d, W - 60 - 120, ty + 34, 120, 80, (255, 255, 255))
    fs = b.font(BOLD, 40)
    t = 'A52SXQ'
    d.text((W - 60 - fs.getlength(t), ty + 130), t, font=fs, fill=YEL)
    fn, fl, fp = b.font(BLACK, 230), b.font(BLACK, 76), b.font(BOLD, 36)
    for i, (x, y, w, h) in enumerate(geo['items']):
        sel = selected
        bgc = YEL if sel else TILE
        d.rectangle([x, y, x + w - 1, y + h - 1], fill=bgc)
        ink = CARBON if sel else (255, 255, 255)
        # Sector stripe on top: yellow on the grid, purple on the selected board.
        d.rectangle([x, y, x + w - 1, y + 9], fill=CARBON if sel else (YEL if i == 0 else (70, 70, 70)))
        n = str(i + 1)
        d.text((x + w - 36 - fn.getlength(n), y - 30), n, font=fn,
               fill=(0, 0, 0) if sel else (58, 58, 58))
        d.text((x + 32, y + 36), 'P' + n, font=fp, fill=CARBON if sel else YEL)
        d.text((x + 30, y + h - 112), LABELS[i], font=fl, fill=ink)
    # Console: the pit lane exit, full width.
    x, y, w, h = geo['console']
    sel = selected
    d.rectangle([x, y, x + w - 1, y + h - 1], fill=YEL if sel else TILE)
    checker(d, x + w - 140, y, 140, h, CARBON if sel else (60, 60, 60), 20)
    fc = b.font(BLACK, 72)
    ink = CARBON if sel else (255, 255, 255)
    d.text((x + 32, y + (h - 72) // 2 - 16), 'CONSOLE', font=fc, fill=ink)
    ax, ay = x + 32 + fc.getlength('CONSOLE') + 28, y + h // 2
    d.rectangle([ax, ay - 5, ax + 44, ay + 5], fill=ink)
    d.polygon([(ax + 30, ay - 24), (ax + 60, ay), (ax + 30, ay + 24)], fill=ink)
    d.text((x + w - 140 - 24 - fp.getlength('PIT'), y + (h - 36) // 2 - 6), 'PIT', font=fp, fill=CARBON if sel else YEL)
    return img
