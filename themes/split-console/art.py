"""Split console: black top with the eight actions as 4x2 chips (orange line
icon, white Inter label), the live console below on deep green, as in the
concept (concepts/16-split-console.svg). Drawn at 2x and scaled down.
Nothing sits behind text: chips are flat, labels sit on the plain chip.
"""
import math

from PIL import Image, ImageDraw

S = 2


def icon(d, i, cx, cy, s, c):
    """White line icons, s = half size (2x pixels)."""
    w = max(6, int(s / 3.6))
    if i == 0:  # install: arrow into tray
        d.line([(cx, cy - s), (cx, cy + s * 0.3)], fill=c, width=w)
        d.polygon([(cx - s * 0.55, cy - s * 0.1), (cx + s * 0.55, cy - s * 0.1), (cx, cy + s * 0.55)], fill=c)
        d.line([(cx - s, cy + s * 0.95), (cx + s, cy + s * 0.95)], fill=c, width=w)
    elif i == 1:  # wipe: bin
        d.line([(cx - s, cy - s * 0.6), (cx + s, cy - s * 0.6)], fill=c, width=w)
        d.line([(cx - s * 0.3, cy - s * 0.95), (cx + s * 0.3, cy - s * 0.95)], fill=c, width=w)
        d.polygon([(cx - s * 0.75, cy - s * 0.45), (cx + s * 0.75, cy - s * 0.45), (cx + s * 0.6, cy + s),
                   (cx - s * 0.6, cy + s)], outline=c, width=w)
    elif i == 2:  # backup: cloud-ish stack (two boxes)
        k = s * 0.72
        d.rounded_rectangle([cx - s, cy - s, cx - s + 2 * k, cy - s + 2 * k], s * 0.2, outline=c, width=w)
        d.rounded_rectangle([cx + s - 2 * k, cy + s - 2 * k, cx + s, cy + s], s * 0.2, fill=c)
    elif i == 3:  # restore: circular arrow
        d.arc([cx - s, cy - s, cx + s, cy + s], 160, 470, fill=c, width=w)
        a = math.radians(160)
        px, py = cx + s * math.cos(a), cy + s * math.sin(a)
        d.polygon([(px - s * 0.55, py - s * 0.2), (px + s * 0.45, py - s * 0.25), (px - s * 0.05, py + s * 0.6)], fill=c)
    elif i == 4:  # mount: drive
        d.rounded_rectangle([cx - s, cy - s * 0.6, cx + s, cy + s * 0.6], s * 0.25, outline=c, width=w)
        d.ellipse([cx + s * 0.35, cy - s * 0.15, cx + s * 0.65, cy + s * 0.15], fill=c)
    elif i == 5:  # files: folder
        d.polygon([(cx - s, cy - s * 0.7), (cx - s * 0.2, cy - s * 0.7), (cx, cy - s * 0.45), (cx + s, cy - s * 0.45),
                   (cx + s, cy + s * 0.8), (cx - s, cy + s * 0.8)], fill=c)
    elif i == 6:  # advanced: gear
        for k in range(8):
            a = k * math.pi / 4
            d.line([(cx + s * 0.5 * math.cos(a), cy + s * 0.5 * math.sin(a)),
                    (cx + s * math.cos(a), cy + s * math.sin(a))], fill=c, width=int(w * 1.7))
        d.ellipse([cx - s * 0.72, cy - s * 0.72, cx + s * 0.72, cy + s * 0.72], fill=c)
        d.ellipse([cx - s * 0.28, cy - s * 0.28, cx + s * 0.28, cy + s * 0.28], fill=None, outline=None)
    elif i == 7:  # reboot: power
        d.arc([cx - s, cy - s * 0.85, cx + s, cy + s * 1.15], 300, 600 - 60, fill=c, width=w)
        d.line([(cx, cy - s * 1.1), (cx, cy + s * 0.1)], fill=c, width=w)



def scene(b, kv, geo, selected, page):
    bg, ink, accent = b.rgb(kv['bg']), b.rgb(kv['ink']), b.rgb(kv['accent'])
    chip, top = b.rgb(kv['surface2']), (0, 0, 0)
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((W, H), Image.LANCZOS)
    ay = geo['activity'][1]
    d.rectangle([0, 0, W * S, ay * S - 1], fill=top)
    d.text((60 * S, 146 * S), 'Recovery \u00b7 a52sxq', font=b.font('Inter:weight=200', 56 * S), fill=(255, 255, 255))
    lf = b.font('Inter:weight=80', 34 * S)
    for i, (x, y, w, h) in enumerate(geo['items']):
        d.rounded_rectangle([x * S, y * S, (x + w - 1) * S, (y + h - 1) * S], 28 * S, fill=chip)
        if selected:
            d.rounded_rectangle([x * S, y * S, (x + w - 1) * S, (y + h - 1) * S], 28 * S, outline=accent, width=4 * S)
        icon(d, i, (x + w / 2) * S, (y + 92) * S, 34 * S, accent)
        lab = b.LABELS[i]
        d.text(((x + w / 2) * S - lf.getlength(lab) / 2, (y + 152) * S), lab, font=lf, fill=(255, 255, 255))
    return img.resize((W, H), Image.LANCZOS)
