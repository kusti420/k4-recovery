"""Retro CRT: an amber-phosphor 1984 terminal booted into its BIOS setup
screen. VT323 is the only voice. A huge glowing RECOVERY header, double-line
box-drawing frames, inverse-video selection with a pointer, F-key cells,
then scanlines and a tube vignette baked over everything. Engine text (the
Activity slab, sub page rows) sits on plain fills inside the frames, so no
decoration runs under live type.
"""
import math

from PIL import Image, ImageDraw, ImageFilter

AMBER = (255, 176, 0)
DIM = (150, 98, 0)
DARK = (11, 6, 0)
PANEL = (26, 15, 0)
FACE = 'VT323'


def dbl(d, box, c, w=4, gap=8):
    """A double-line frame, as box-drawing characters would draw it."""
    x0, y0, x1, y1 = box
    d.rectangle([x0, y0, x1, y1], outline=c, width=w)
    d.rectangle([x0 + gap + w, y0 + gap + w, x1 - gap - w, y1 - gap - w], outline=c, width=w)


def tab(b, d, x, y, text, size=44, bg=DARK, fg=AMBER):
    """A label set into a frame's top edge: ' TEXT ' on the ground colour."""
    f = b.font(FACE, size)
    w = f.getlength(text)
    d.rectangle([x - 14, y - size // 2, x + w + 14, y + size // 2], fill=bg)
    d.text((x, y - size * 0.62), text, font=f, fill=fg)


def glow_text(b, img, xy, text, f, c, radius=14, strength=2.2):
    g = Image.new('RGB', img.size, (0, 0, 0))
    ImageDraw.Draw(g).text(xy, text, font=f, fill=c)
    blur = g.filter(ImageFilter.GaussianBlur(radius))
    img = Image.composite(blur, img, blur.convert('L').point(lambda v: min(255, int(v * strength))))
    ImageDraw.Draw(img).text(xy, text, font=f, fill=(255, 214, 120))
    return img


def crt(img, keep):
    """Scanlines and a tube vignette, kept off the boxes in `keep` (live text)."""
    W, H = img.size
    mask = Image.new('L', (W, H), 0)
    md = ImageDraw.Draw(mask)
    for y in range(146, H, 6):
        md.rectangle([0, y, W, y + 1], fill=70)
    vig = Image.new('L', (W // 8, H // 8), 0)
    vd = vig.load()
    for y in range(vig.height):
        for x in range(vig.width):
            nx, ny = (x / vig.width - 0.5) * 2, (y / vig.height - 0.5) * 2
            vd[x, y] = int(min(150, max(0, (nx * nx * 0.55 + ny * ny * 0.35 - 0.25) * 260)))
    vig = vig.resize((W, H), Image.Resampling.BILINEAR)
    mask = Image.composite(Image.new('L', (W, H), 255), mask, vig.point(lambda v: 255 if v > 200 else 0))
    from PIL import ImageChops
    mask = ImageChops.lighter(mask, vig)
    for x0, y0, x1, y1 in keep:
        ImageDraw.Draw(mask).rectangle([x0, y0, x1, y1], fill=0)
    return Image.composite(Image.new('RGB', (W, H), (0, 0, 0)), img, mask)


def scene(b, kv, geo, selected, page):
    W, H = b.W, b.H
    img = Image.new('RGB', (W, H), DARK)
    d = ImageDraw.Draw(img)
    # The tube: a rounded bezel edge just inside the glass.
    d.rounded_rectangle([18, 60, W - 18, H - 18], 64, fill=None if page else (16, 9, 0), outline=(40, 24, 0), width=6)
    keep = []
    if page:
        # Sub pages: the engine draws the name and rows; bake only a frame
        # rule under the header band and a footer status line.
        return img

    items = geo['items']
    top, bot = items[0][1], items[7][1] + items[7][3]
    # Header: huge phosphor RECOVERY, then the BIOS banner bar.
    hf = b.font(FACE, 250)
    t = 'RECOVERY'
    tw = hf.getlength(t)
    img = glow_text(b, img, ((W - tw) / 2, 120), t, hf, AMBER)
    d = ImageDraw.Draw(img)
    bf = b.font(FACE, 46)
    d.rectangle([60, 364, W - 60, 412], fill=AMBER)
    ban = 'A52SXQ SETUP UTILITY  (C) 1984-2026'
    d.text(((W - bf.getlength(ban)) / 2, 362), ban, font=bf, fill=DARK)

    # Menu frame.
    dbl(d, (56, top - 22, W - 56, bot + 22), AMBER)
    lf = b.font(FACE, 84)
    kf = b.font(FACE, 52)
    for i, (x, y, w, h) in enumerate(items):
        name = b.LABELS[i].upper()
        if selected:
            d.rectangle([x, y, x + w, y + h], fill=AMBER)
            fg = DARK
            d.polygon([(x + 22, y + h / 2 - 20), (x + 22, y + h / 2 + 20), (x + 50, y + h / 2)], fill=DARK)
        else:
            fg = AMBER
        d.text((x + 80, y + (h - 84) / 2 - 12), name, font=lf, fill=fg)
        k = f'F{i + 1}'
        kw = kf.getlength(k)
        kx = x + w - 40 - kw
        if selected:
            d.text((kx, y + (h - 52) / 2 - 8), k, font=kf, fill=DARK)
        else:
            d.rectangle([kx - 14, y + 22, kx + kw + 14, y + h - 22], outline=DIM, width=3)
            d.text((kx, y + (h - 52) / 2 - 8), k, font=kf, fill=DIM)
        keep.append((x, y, x + w, y + h))

    # Activity: a double frame around the engine's slab, tab in the top edge.
    ax, ay, aw, ah = geo['activity']
    dbl(d, (ax - 44, ay - 26, ax + aw + 44, ay + ah + 26), AMBER)
    d.rectangle([ax, ay, ax + aw, ay + ah], fill=PANEL)
    tab(b, d, ax + 30, ay - 26 + 2, ' SYSTEM STATUS ', 44, (16, 9, 0))
    keep.append((ax, ay, ax + aw, ay + ah))

    # Console key: inverse frame, like a function key on the keyboard.
    cx, cy, cw, ch = geo['console']
    d.rectangle([cx, cy, cx + cw, cy + ch], outline=AMBER, width=4)
    cf = b.font(FACE, 64)
    s = '[ESC] CONSOLE'
    d.text((cx + (cw - cf.getlength(s)) / 2, cy + (ch - 64) / 2 - 10), s, font=cf, fill=AMBER)
    # Key hints under everything, as a BIOS footer.
    ff = b.font(FACE, 42)
    hint = 'VOL ↑↓ SELECT   POWER ENTER'
    hint = 'VOL:SELECT   POWER:ENTER   HOLD:BACK'
    d.text(((W - ff.getlength(hint)) / 2, cy + ch + 34), hint, font=ff, fill=DIM)

    return crt(img, keep)
