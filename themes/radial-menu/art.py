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
    act, track = b.rgb(kv['act']), b.rgb(kv['hero_off'])
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    d = ImageDraw.Draw(img)
    p = lambda *v: [x * S for x in v]

    if page:  # the engine draws the page name (page_title = name)
        return img.resize((W, H), Image.LANCZOS)
    # Spaced title, as in the concept.
    tf = b.font('Inter', 66 * S, True)
    title = 'RECOVERY'
    track_px = 16 * S
    tw = sum(tf.getlength(ch) for ch in title) + track_px * (len(title) - 1)
    x = W * S / 2 - tw / 2
    for ch in title:
        d.text((x, 168 * S), ch, font=tf, fill=ink)
        x += tf.getlength(ch) + track_px
    sf = b.font('Inter', 34 * S)
    sub = 'Galaxy A52s 5G'
    d.text((W * S / 2 - sf.getlength(sub) / 2, 256 * S), sub, font=sf, fill=mute)

    if page:
        return img.resize((W, H), Image.LANCZOS)

    # Orbit, then circles over it, then the hub over it.
    d.ellipse(p(CX - ORBIT, CY - ORBIT, CX + ORBIT, CY + ORBIT), outline=rim, width=3 * S)
    lf = b.font('Inter', 27 * S, True)
    sel_fill = tuple(int(surface[k] * 0.75 + accent[k] * 0.25) for k in range(3))
    for i, (ix, iy, iw, ih) in enumerate(geo['items']):
        cx, cy = ix + iw // 2, iy + ih // 2
        r = ITEM_R
        d.ellipse(p(cx - r, cy - r, cx + r, cy + r), fill=accent if selected else rim)
        k = 4 if selected else 2
        d.ellipse(p(cx - r + k, cy - r + k, cx + r - k, cy + r - k), fill=sel_fill if selected else surface)
        _icon(d, i, cx * S, (cy - 12) * S, 19 * S, ink if selected else accent)
        lab = b.LABELS[i]
        d.text((cx * S - lf.getlength(lab) / 2, (cy + 22) * S), lab, font=lf, fill=ink)
    # Hub (the engine draws the live ring over this disc; same colours).
    d.ellipse(p(CX - HUB_R, CY - HUB_R, CX + HUB_R, CY + HUB_R), fill=act)
    if selected:
        # Idle hub art, copied by the engine while nothing runs.
        _fish(d, CX * S, (CY - 24) * S, 72 * S, accent, act)
        idf = b.font('Inter', 38 * S)
        d.text((CX * S - idf.getlength('idle') / 2, (CY + 70) * S), 'idle', font=idf, fill=mute)
        # Big percent digits on the hub colour.
        dx, dy, dw, dh = DIGITS
        cw = dw // 11
        d.rectangle(p(dx, dy, dx + dw, dy + dh), fill=act)
        df = b.font('Inter', 100 * S, True)
        pf = b.font('Inter', 84 * S, True)
        for k, ch in enumerate('0123456789%'):
            f = pf if ch == '%' else df
            bb = f.getbbox(ch)
            gx = (dx + k * cw + cw / 2) * S - (bb[0] + bb[2]) / 2
            gy = (dy + dh / 2) * S - (bb[1] + bb[3]) / 2
            d.text((gx, gy), ch, font=f, fill=ink)

    # Console pill.
    cx0, cy0, cw0, ch0 = geo['console']
    d.rounded_rectangle(p(cx0, cy0, cx0 + cw0, cy0 + ch0), radius=ch0 * S // 2, fill=surface)
    cf = b.font('Inter', 40 * S)
    d.text((W * S / 2 - cf.getlength('Console') / 2, (cy0 + ch0 / 2) * S), 'Console', font=cf, fill=ink, anchor='lm')
    return img.resize((W, H), Image.LANCZOS)
