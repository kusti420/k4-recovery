"""material-you-pills: Material 3 Expressive. A big shape-morphing "cookie"
(a 9-lobe scallop) as the hero, tonal peach surfaces, full pills, and a
focus that is the primary colour filling the whole pill. Drawn at 2x."""
import importlib.util
import math
from pathlib import Path

from PIL import Image, ImageDraw

S = 2
_m = importlib.util.spec_from_file_location('meme', Path(__file__).parent.parent / 'memeui' / 'art.py')
meme = importlib.util.module_from_spec(_m)
_m.loader.exec_module(meme)
PRIMARY, ONPRI, SURF, TONE, INK, MUTE = '#ffb4a1', '#5c1a0b', '#3b2b27', '#5c3f37', '#ffdad2', '#d8c2bc'


def cookie(cx, cy, r, lobes, depth, rot=0.0):
    pts = []
    for k in range(720):
        t = k / 720 * 2 * math.pi
        rr = r * (1 - depth + depth * (0.5 + 0.5 * math.cos(lobes * (t + rot))))
        pts.append((cx + rr * math.cos(t), cy + rr * math.sin(t)))
    return pts


def scene(b, kv, geo, selected, page):
    rgb = b.rgb
    img = Image.new('RGB', (b.W * S, b.H * S), rgb(kv['bg']))
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((b.W, b.H), Image.LANCZOS)
    # Hero: two stacked cookies, the back one a tone darker and turned.
    d.polygon([(x * S, y * S) for x, y in cookie(870, 380, 200, 9, 0.12, 0.17)], fill=rgb('#4a302a'))
    d.polygon([(x * S, y * S) for x, y in cookie(870, 380, 166, 9, 0.10)], fill=rgb(PRIMARY))
    meme.icon(d, 3, 870 * S, 384 * S, 64 * S, rgb(ONPRI))
    tf = b.font('Inter:weight=100', 156 * S)
    d.text((52 * S, 640 * S), 'Recovery', font=tf, fill=rgb(INK), anchor='ls')
    sf = b.font('Inter:weight=100', 38 * S)
    d.text((60 * S, 712 * S), 'Galaxy A52s 5G  ·  a52sxq', font=sf, fill=rgb(MUTE), anchor='ls')

    lf = b.font('Inter:weight=200', 50 * S)
    for i, (x, y, w, h) in enumerate(geo['items']):
        on = selected
        d.rounded_rectangle([x * S, y * S, (x + w) * S, (y + h) * S], h // 2 * S, fill=rgb(PRIMARY if on else SURF))
        cr = h // 2 - 22
        cx, cy = x + 22 + cr, y + h // 2
        d.ellipse([(cx - cr) * S, (cy - cr) * S, (cx + cr) * S, (cy + cr) * S], fill=rgb(ONPRI if on else TONE))
        meme.icon(d, i, cx * S, cy * S, 26 * S, rgb(PRIMARY if on else INK))
        d.text(((cx + cr + 30) * S, cy * S), b.LABELS[i], font=lf, fill=rgb(ONPRI if on else INK), anchor='lm')
    if selected:
        bake_digits(b, img, S, b.rgb(kv['hero_inner']), b.rgb(kv['ink']), 'Inter:weight=200')
    return img.resize((b.W, b.H), Image.LANCZOS)


DIGITS = (0, 2280, 11 * 68, 116)  # x, y, w, h in home_sel.png; matches ring_digits


def bake_digits(b, img, scale, ground, ink, spec):
    """The install ring's big percent: 11 equal cells "0123456789%" in a
    corner of home_sel.png the engine never shows (theme key ring_digits).
    Equal cells keep the number from shifting as it counts."""
    d = ImageDraw.Draw(img)
    dx, dy, dw, dh = DIGITS
    cw = dw // 11
    d.rectangle([dx * scale, dy * scale, (dx + dw) * scale, (dy + dh) * scale], fill=ground)
    df, pf = b.font(spec, 104 * scale), b.font(spec, 76 * scale)
    for k, ch in enumerate('0123456789%'):
        f = pf if ch == '%' else df
        bb = f.getbbox(ch)
        d.text(((dx + k * cw + cw / 2) * scale - (bb[0] + bb[2]) / 2, (dy + dh / 2) * scale - (bb[1] + bb[3]) / 2), ch, font=f, fill=ink)
