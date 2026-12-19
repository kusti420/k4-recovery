"""memeui: a playful nod to phone skins with a control centre. Big rounded
"Recovery" header with the subtitle "definitely not MIUI", soft colour blobs
pre-blurred into the top corner (never under text), a frosted Activity card
drawn by the engine, and the eight actions as big colourful rounded icon
tiles with bold rounded labels, low in the thumb zone. All art is drawn
here; no third-party logos or assets. Drawn at 2x and scaled down.
"""
import math

from PIL import Image, ImageDraw, ImageFilter

S = 2
TILE = [('#ff7a45', '#ff4f6d'), ('#ff5f8a', '#d64bff'), ('#4fc3ff', '#3a7bff'), ('#3ee08f', '#18b26b'),
        ('#ffc93c', '#ff9f1a'), ('#7c8cff', '#5b5bff'), ('#9aa3b5', '#6b7489'), ('#ff6b6b', '#e8364f')]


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


def gradient_tile(size, r, c1, c2):
    g = Image.new('RGB', (size, size))
    gd = ImageDraw.Draw(g)
    for y in range(size):
        k = y / size
        gd.line([(0, y), (size, y)], fill=tuple(int(a + (b - a) * k) for a, b in zip(c1, c2)))
    m = Image.new('L', (size, size), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, size - 1, size - 1], r, fill=255)
    return g, m


def scene(b, kv, geo, selected, page):
    bg, ink, mute = b.rgb(kv['bg']), b.rgb(kv['ink']), b.rgb(kv['mute'])
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    if page:
        # Sub pages carry text everywhere: a plain ground.
        return img.resize((W, H), Image.LANCZOS)
    # Soft blobs, pre-blurred, in the top right corner and the gap between
    # the Activity card and the tiles: no text sits on them.
    blob = Image.new('RGB', (W * S, H * S), bg)
    bd = ImageDraw.Draw(blob)
    bd.ellipse([780 * S, 40 * S, 1240 * S, 420 * S], fill=b.rgb('#5b3cff'))
    bd.ellipse([620 * S, -80 * S, 1000 * S, 300 * S], fill=b.rgb('#ff5f8a'))
    blob = blob.filter(ImageFilter.GaussianBlur(110 * S))
    img = Image.blend(img, blob, 0.55)
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((W, H), Image.LANCZOS)
    # Hero: a die-cut sticker. Thick white outline, a hard candy shadow,
    # slightly rotated; the badge sticker slaps on top of the corner.
    def sticker(text, size, fill, angle, shadow, bgc=(255, 255, 255)):
        f = b.font('Nunito:weight=210', size * S)
        tw, th = int(f.getlength(text)) + 120 * S, int(size * 1.45) * S
        lay = Image.new('L', (tw, th), 0)
        ImageDraw.Draw(lay).text((60 * S, th // 2), text, font=f, fill=255, anchor='lm',
                                 stroke_width=18 * S, stroke_fill=255)
        ink_m = Image.new('L', (tw, th), 0)
        ImageDraw.Draw(ink_m).text((60 * S, th // 2), text, font=f, fill=255, anchor='lm')
        out = Image.new('RGB', (tw, th), bgc)
        ImageDraw.Draw(out).text((60 * S, th // 2), text, font=f, fill=fill, anchor='lm')
        return (out.rotate(angle, Image.BICUBIC, expand=True), lay.rotate(angle, Image.BICUBIC, expand=True),
                shadow)

    def slap(st, x, y, off=14):
        out, m, sh = st
        img.paste(Image.new('RGB', out.size, b.rgb(sh)), ((x + off) * S, (y + off) * S), m)
        img.paste(out, (x * S, y * S), m)

    slap(sticker('Recovery', 176, b.rgb('#16161f'), 4, '#ff4f6d'), 20, 470)
    slap(sticker('definitely not MIUI', 50, b.rgb('#ffffff'), -7, '#16161f', b.rgb('#e8364f')), 470, 790, 8)
    d = ImageDraw.Draw(img)
    lf = b.font('Nunito:weight=200', 40 * S)
    for i, (x, y, w, h) in enumerate(geo['items']):
        if selected:
            d.rounded_rectangle([x * S, y * S, (x + w - 1) * S, (y + h - 1) * S], 56 * S, fill=b.rgb(kv['sel']), outline=(255, 255, 255), width=8 * S)
        size = 168
        tx, ty = x + (w - size) // 2, y + 24
        g, m = gradient_tile(size * S, 56 * S, b.rgb(TILE[i][0]), b.rgb(TILE[i][1]))
        img.paste(g, (tx * S, ty * S), m)
        d = ImageDraw.Draw(img)
        icon(d, i, (tx + size // 2) * S, (ty + size // 2) * S, 44 * S, (255, 255, 255))
        lab = b.LABELS[i]
        d.text(((x + w / 2) * S - lf.getlength(lab) / 2, (y + h - 72) * S), lab, font=lf, fill=ink)
    return img.resize((W, H), Image.LANCZOS)
