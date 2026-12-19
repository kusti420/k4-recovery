"""ios-sheets: iOS Settings, Large Title edition. A heavy 128 px "Recovery"
large title, inset grouped lists with saturated squircle icons, and a focus
that is the system blue filling the whole row. Drawn at 2x, scaled down."""

import math

from PIL import Image, ImageDraw

S = 2
ICON = ['#ff9f0a', '#ff453a', '#0a84ff', '#30d158', '#64d2ff', '#bf5af2', '#8e8e93', '#ff375f']
BLUE, GROUP, SEP = '#0a84ff', '#1c1c1e', '#38383a'


# Glyphs shared in spirit with memeui, copied so the themes stay independent.
def icon(d, i, cx, cy, s, c):
    w = max(8, int(s / 3.2))
    if i == 0:  # install: arrow down to a line
        d.line([(cx, cy - s), (cx, cy + s * 0.3)], fill=c, width=w)
        d.polygon([(cx - s * 0.6, cy - s * 0.1), (cx + s * 0.6, cy - s * 0.1), (cx, cy + s * 0.6)], fill=c)
        d.rounded_rectangle([cx - s, cy + s * 0.85, cx + s, cy + s * 0.85 + w], w // 2, fill=c)
    elif i == 1:  # wipe: sparkle broom-ish star
        for a in range(4):
            t = a * math.pi / 2
            d.polygon([(cx + s * math.cos(t), cy + s * math.sin(t)),
                       (cx + s * 0.22 * math.cos(t + math.pi / 4), cy + s * 0.22 * math.sin(t + math.pi / 4)),
                       (cx, cy), (cx + s * 0.22 * math.cos(t - math.pi / 4), cy + s * 0.22 * math.sin(t - math.pi / 4))], fill=c)
    elif i == 2:  # backup: cloud
        d.ellipse([cx - s, cy - s * 0.1, cx - s * 0.1, cy + s * 0.7], fill=c)
        d.ellipse([cx - s * 0.55, cy - s * 0.75, cx + s * 0.45, cy + s * 0.25], fill=c)
        d.ellipse([cx, cy - s * 0.35, cx + s, cy + s * 0.7], fill=c)
        d.rectangle([cx - s * 0.55, cy + s * 0.2, cx + s * 0.55, cy + s * 0.7], fill=c)
    elif i == 3:  # restore: circular arrow
        d.arc([cx - s, cy - s, cx + s, cy + s], 160, 470, fill=c, width=w)
        a = math.radians(160)
        px, py = cx + s * math.cos(a), cy + s * math.sin(a)
        d.polygon([(px - s * 0.6, py - s * 0.2), (px + s * 0.5, py - s * 0.25), (px - s * 0.05, py + s * 0.65)], fill=c)
    elif i == 4:  # mount: stacked disks
        for k in (-0.55, 0.05, 0.65):
            d.rounded_rectangle([cx - s, cy + s * k - s * 0.25, cx + s, cy + s * k + s * 0.25], s * 0.25, fill=c)
    elif i == 5:  # files: folder
        d.rounded_rectangle([cx - s, cy - s * 0.75, cx - s * 0.1, cy - s * 0.2], s * 0.15, fill=c)
        d.rounded_rectangle([cx - s, cy - s * 0.45, cx + s, cy + s * 0.8], s * 0.2, fill=c)
    elif i == 6:  # advanced: sliders
        for k, kx in ((-0.55, 0.3), (0.0, -0.4), (0.55, 0.1)):
            d.rounded_rectangle([cx - s, cy + s * k - w / 3, cx + s, cy + s * k + w / 3], w / 3, fill=c)
            d.ellipse([cx + s * kx - s * 0.22, cy + s * k - s * 0.22, cx + s * kx + s * 0.22, cy + s * k + s * 0.22], fill=c)
    elif i == 7:  # reboot: power
        d.arc([cx - s, cy - s * 0.85, cx + s, cy + s * 1.15], 300, 540, fill=c, width=w)
        d.line([(cx, cy - s * 1.1), (cx, cy + s * 0.1)], fill=c, width=w)


def scene(b, kv, geo, selected, page):
    rgb = b.rgb
    img = Image.new('RGB', (b.W * S, b.H * S), (0, 0, 0))
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((b.W, b.H), Image.LANCZOS)
    tf = b.font('Inter:weight=210', 128 * S)
    d.text((44 * S, 330 * S), 'Recovery', font=tf, fill=(255, 255, 255), anchor='ls')
    sf = b.font('Inter:weight=100', 38 * S)
    d.text((1036 * S, 330 * S), 'A52s 5G', font=sf, fill=rgb('#8e8e93'), anchor='rs')
    items = geo['items']
    for g in (items[:4], items[4:]):
        x, y = g[0][0], g[0][1]
        w, h = g[0][2], g[-1][1] + g[-1][3] - y
        d.rounded_rectangle([x * S, y * S, (x + w) * S, (y + h) * S], 36 * S, fill=rgb(GROUP))
    lf = b.font('Inter:weight=100', 52 * S)
    lfs = b.font('Inter:weight=200', 52 * S)
    cf = b.font('Inter:weight=200', 48 * S)
    for i, (x, y, w, h) in enumerate(items):
        first, last = i % 4 == 0, i % 4 == 3
        if selected:
            r = 36 * S
            d.rounded_rectangle([x * S, y * S, (x + w) * S, (y + h) * S], r, fill=rgb(BLUE),
                                corners=(first, first, last, last))
        elif not last:
            d.line([(x + 150) * S, (y + h - 1) * S, (x + w) * S, (y + h - 1) * S], fill=rgb(SEP), width=2 * S)
        s = 84
        ix, iy = x + 36, y + (h - s) // 2
        d.rounded_rectangle([ix * S, iy * S, (ix + s) * S, (iy + s) * S], 22 * S,
                            fill=(255, 255, 255) if selected else rgb(ICON[i]))
        icon(d, i, (ix + s / 2) * S, (iy + s / 2) * S, 24 * S, rgb(ICON[i]) if selected else (255, 255, 255))
        d.text(((x + 150) * S, (y + h / 2) * S), b.LABELS[i], font=lfs if selected else lf, fill=(255, 255, 255), anchor='lm')
        d.text(((x + w - 40) * S, (y + h / 2) * S), '›', font=cf, fill=(255, 255, 255) if selected else rgb('#5a5a5f'), anchor='rm')
    cx, cy, cw, ch = geo['console']
    d.rounded_rectangle([cx * S, cy * S, (cx + cw) * S, (cy + ch) * S], 36 * S, fill=rgb(GROUP))
    d.text(((cx + 40) * S, (cy + ch / 2) * S), 'Console', font=lf, fill=rgb(BLUE), anchor='lm')
    d.text(((cx + cw - 40) * S, (cy + ch / 2) * S), '›', font=cf, fill=rgb('#5a5a5f'), anchor='rm')
    if selected:
        bake_digits(b, img, S, b.rgb(kv['hero_inner']), b.rgb(kv['ink']), 'Inter:weight=210')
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
