"""radial-menu scene: eight small circles (icon + label) on a thin orbit
around the live hub, spaced title, console pill. Drawn at 2x and scaled down
for clean edges. Also bakes the idle hub (fish + "idle") and the big percent
digits (ring_digits strip) into home_sel.png for the engine to copy.

Nothing sits behind text: the orbit runs between the circles and is covered
by every circle and by the hub.
"""
import math

from PIL import Image, ImageDraw

S = 2  # supersampling
CX, CY, ORBIT = 540, 1060, 430
ITEM_R, HUB_R = 100, 230
DIGITS = (0, 2290, 11 * 80, 108)  # x, y, w, h in home_sel.png; matches ring_digits


def _icon(d, i, cx, cy, s, c):
    """Line icons, s = half size (in 2x pixels)."""
    w = max(6, int(s / 3.2))
    if i == 0:  # install: down arrow into tray
        d.line([(cx, cy - s), (cx, cy + s * 0.35)], fill=c, width=w)
        d.polygon([(cx - s * 0.55, cy - s * 0.05), (cx + s * 0.55, cy - s * 0.05), (cx, cy + s * 0.6)], fill=c)
        d.line([(cx - s, cy + s), (cx + s, cy + s)], fill=c, width=w)
    elif i == 1:  # wipe: cross
        d.line([(cx - s * 0.75, cy - s * 0.75), (cx + s * 0.75, cy + s * 0.75)], fill=c, width=w)
        d.line([(cx - s * 0.75, cy + s * 0.75), (cx + s * 0.75, cy - s * 0.75)], fill=c, width=w)
    elif i == 2:  # backup: two stacked squares
        k = s * 0.7
        d.rectangle([cx - s, cy - s, cx - s + 2 * k, cy - s + 2 * k], outline=c, width=w)
        d.rectangle([cx + s - 2 * k, cy + s - 2 * k, cx + s, cy + s], outline=c, width=w)
    elif i == 3:  # restore: open circle arrow
        d.arc([cx - s, cy - s, cx + s, cy + s], 200, 520 - 40, fill=c, width=w)
        a = math.radians(200)
        px, py = cx + s * math.cos(a), cy + s * math.sin(a)
        d.polygon([(px - s * 0.5, py - s * 0.15), (px + s * 0.35, py - s * 0.55), (px + s * 0.25, py + s * 0.35)], fill=c)
    elif i == 4:  # mount: eject
        d.polygon([(cx, cy - s), (cx + s, cy + s * 0.25), (cx - s, cy + s * 0.25)], fill=c)
        d.rectangle([cx - s, cy + s * 0.55, cx + s, cy + s * 0.55 + w * 1.4], fill=c)
    elif i == 5:  # files: lined sheet
        d.rectangle([cx - s * 0.85, cy - s, cx + s * 0.85, cy + s], outline=c, width=w)
        for k in (-0.4, 0.05, 0.5):
            d.line([(cx - s * 0.5, cy + s * k), (cx + s * 0.5, cy + s * k)], fill=c, width=w)
    elif i == 6:  # advanced: gear
        for k in range(8):
            a = k * math.pi / 4
            d.line([(cx + s * 0.55 * math.cos(a), cy + s * 0.55 * math.sin(a)),
                    (cx + s * math.cos(a), cy + s * math.sin(a))], fill=c, width=int(w * 1.6))
        d.ellipse([cx - s * 0.7, cy - s * 0.7, cx + s * 0.7, cy + s * 0.7], outline=c, width=w)
        d.ellipse([cx - s * 0.2, cy - s * 0.2, cx + s * 0.2, cy + s * 0.2], fill=c)
    elif i == 7:  # reboot: power
        d.arc([cx - s, cy - s * 0.85, cx + s, cy + s * 1.15], 300, 600 - 0 - 60, fill=c, width=w)
        d.line([(cx, cy - s * 1.1), (cx, cy + s * 0.1)], fill=c, width=w)


def _fish(d, cx, cy, s, c, eye):
    d.ellipse([cx - s * 1.1, cy - s * 0.55, cx + s * 0.6, cy + s * 0.55], fill=c)
    d.polygon([(cx + s * 0.35, cy), (cx + s * 1.1, cy - s * 0.6), (cx + s * 1.1, cy + s * 0.6)], fill=c)
    d.ellipse([cx - s * 0.8, cy - s * 0.2, cx - s * 0.58, cy + s * 0.02], fill=eye)


def scene(b, kv, geo, selected, page):
    bg, ink, accent = b.rgb(kv['bg']), b.rgb(kv['ink']), b.rgb(kv['accent'])
    mute, rim, surface = b.rgb(kv['mute']), b.rgb(kv['rim']), b.rgb(kv['surface'])
    act = b.rgb(kv['act'])
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    d = ImageDraw.Draw(img)
    p = lambda *v: [x * S for x in v]
    COND = 'Barlow Condensed'
    MONO = 'JetBrains Mono:weight=200'

    if page:
        # A watch-maker's rule down the left margin: minor ticks every 20 px,
        # majors every 100 px. Nothing reaches the text column (x >= 40).
        for y in range(420, 1960, 20):
            major = (y - 420) % 100 == 0
            d.rectangle(p(0, y - (1 if major else 0), 16 if major else 8, y + (2 if major else 1)),
                        fill=accent if major else rim)
        return img.resize((W, H), Image.LANCZOS)

    # Header: condensed black title on the left, model line in cobalt mono.
    tf = b.font(COND, 170 * S, True)
    d.text((40 * S, 150 * S), 'RECOVERY', font=tf, fill=ink)
    sf = b.font(MONO, 34 * S)
    d.text((44 * S, 346 * S), 'A52SXQ  /  CAL. 9.3  /  8 FUNCTIONS', font=sf, fill=accent)

    # Dial: a faint outer chapter ring, then 60 minute ticks between hub and
    # the finger holes, majors in cobalt every 5.
    d.ellipse(p(CX - ORBIT, CY - ORBIT, CX + ORBIT, CY + ORBIT), outline=rim, width=2 * S)
    for k in range(60):
        a = math.radians(k * 6 - 90)
        major = k % 5 == 0
        r0, r1 = (262, 318) if major else (290, 312)
        c = accent if major else (70, 75, 84)
        d.line([((CX + r0 * math.cos(a)) * S, (CY + r0 * math.sin(a)) * S),
                ((CX + r1 * math.cos(a)) * S, (CY + r1 * math.sin(a)) * S)],
               fill=c, width=(5 if major else 2) * S)

    lf = b.font(COND, 40 * S, True)
    nf = b.font(MONO, 24 * S)
    for i, (ix, iy, iw, ih) in enumerate(geo['items']):
        cx, cy = ix + iw // 2, iy + ih // 2
        r = ITEM_R - 4
        if selected:
            d.ellipse(p(cx - r, cy - r, cx + r, cy + r), fill=accent)
        else:
            d.ellipse(p(cx - r, cy - r, cx + r, cy + r), fill=surface, outline=rim, width=3 * S)
        fg = ink
        n = f'0{i + 1}'
        d.text((cx * S - nf.getlength(n) / 2, (cy - 70) * S), n, font=nf, fill=ink if selected else accent)
        _icon(d, i, cx * S, (cy - 14) * S, 17 * S, fg)
        lab = b.LABELS[i].upper()
        d.text((cx * S - lf.getlength(lab) / 2, (cy + 14) * S), lab, font=lf, fill=fg)

    # Hub (the engine draws the live arc over this disc; same colours).
    d.ellipse(p(CX - HUB_R, CY - HUB_R, CX + HUB_R, CY + HUB_R), fill=act)
    if selected:
        # Idle hub: hands at ten past ten, cobalt pinion, READY below.
        def hand(deg, ln, w, c):
            a = math.radians(deg - 90)
            d.line([(CX * S, (CY - 20) * S), ((CX + ln * math.cos(a)) * S, (CY - 20 + ln * math.sin(a)) * S)],
                   fill=c, width=w * S)
        hand(300, 120, 10, ink)
        hand(60, 160, 6, ink)
        hand(180, 60, 3, accent)
        d.ellipse(p(CX - 16, CY - 36, CX + 16, CY - 4), fill=accent)
        idf = b.font(COND, 40 * S, True)
        d.text((CX * S - idf.getlength('READY') / 2, (CY + 110) * S), 'READY', font=idf, fill=mute)
        # Big percent digits on the hub colour.
        dx, dy, dw, dh = DIGITS
        cw = dw // 11
        d.rectangle(p(dx, dy, dx + dw, dy + dh), fill=act)
        df = b.font(COND, 128 * S, True)
        pf = b.font(COND, 96 * S, True)
        for k, ch in enumerate('0123456789%'):
            f = pf if ch == '%' else df
            bb = f.getbbox(ch)
            gx = (dx + k * cw + cw / 2) * S - (bb[0] + bb[2]) / 2
            gy = (dy + dh / 2) * S - (bb[1] + bb[3]) / 2
            d.text((gx, gy), ch, font=f, fill=ink)

    # Console: a crown-like pill, cobalt rim.
    cx0, cy0, cw0, ch0 = geo['console']
    d.rounded_rectangle(p(cx0, cy0, cx0 + cw0, cy0 + ch0), radius=ch0 * S // 2, fill=surface,
                        outline=accent, width=3 * S)
    cf = b.font(COND, 52 * S, True)
    lab = 'CONSOLE'
    lw = cf.getlength(lab)
    x0 = W * S / 2 - (lw + 66 * S) / 2
    yc = (cy0 + ch0 / 2) * S
    d.text((x0, yc), lab, font=cf, fill=ink, anchor='lm')
    ax = x0 + lw + 22 * S
    d.line([(ax, yc), (ax + 34 * S, yc)], fill=ink, width=5 * S)
    d.polygon([(ax + 44 * S, yc), (ax + 26 * S, yc - 14 * S), (ax + 26 * S, yc + 14 * S)], fill=ink)

    # Tachymeter rule between the dial and the console: 0..100 in mono.
    ry = 1930
    d.line(p(80, ry, W - 80, ry), fill=rim, width=2 * S)
    tf2 = b.font(MONO, 26 * S)
    for k in range(41):
        x = 80 + (W - 160) * k / 40
        major = k % 10 == 0
        d.line(p(x, ry - (26 if major else 12), x, ry), fill=accent if major else rim, width=(4 if major else 2) * S)
        if major:
            d.text((x * S, (ry + 34) * S), str(k * 10 // 4), font=tf2, fill=mute, anchor='mm')
    return img.resize((W, H), Image.LANCZOS)
