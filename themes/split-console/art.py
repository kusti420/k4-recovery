"""Split console: a live tmux session. The top pane is a control deck of
eight chips (F-key index, cyan line icon, mono caps label), a cyan pane
border splits it from the live log pane below, and a tmux status line sits
at the bottom as the console button. JetBrains Mono throughout; one accent.
Nothing is baked under engine text: chips and the log pane are flat.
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
    chip, rim, mute = b.rgb(kv['surface2']), b.rgb(kv['rim']), b.rgb(kv['mute'])
    dark = (6, 20, 24)
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((W, H), Image.LANCZOS)
    mono = lambda wt, px: b.font('JetBrains Mono:weight=%d' % wt, px * S)
    # Header: the session prompt, big. "a52sxq" is the dominant word.
    t1 = mono(205, 76)
    d.text((60 * S, 152 * S), 'a52sxq', font=t1, fill=ink)
    tx = 60 * S + t1.getlength('a52sxq') + 22 * S
    d.text((tx, 182 * S), ':recovery', font=mono(100, 40), fill=accent)
    # Chips: flat panels, F-key top left, icon, caps label.
    lf, kf = mono(200, 30), mono(100, 24)
    for i, (x, y, w, h) in enumerate(geo['items']):
        box = [x * S, y * S, (x + w - 1) * S, (y + h - 1) * S]
        fg = dark if selected else ink
        if selected:
            d.rectangle(box, fill=accent)
        else:
            d.rectangle(box, fill=chip, outline=rim, width=2 * S)
        d.text(((x + 18) * S, (y + 14) * S), 'F%d' % (i + 1), font=kf, fill=dark if selected else mute)
        icon(d, i, (x + w / 2) * S, (y + 100) * S, 34 * S, dark if selected else accent)
        lab = b.LABELS[i].upper()
        d.text(((x + w / 2) * S - lf.getlength(lab) / 2, (y + 168) * S), lab, font=lf, fill=fg)
    # Pane border: tmux draws the active pane's edge in the accent, with a
    # pane tag riding on it.
    ay = geo['activity'][1]
    by = ay - 34
    d.rectangle([0, (by - 2) * S, W * S, (by + 2) * S], fill=accent)
    tf = mono(200, 26)
    tag = ' 1:log ~ tail -f /tmp/recovery.log '
    tw = tf.getlength(tag)
    d.rectangle([60 * S, (by - 20) * S, 60 * S + tw, (by + 20) * S], fill=bg)
    d.text((60 * S, (by - 17) * S), tag, font=tf, fill=accent)
    # Status line at the console button: [recovery] 0:deck 1:log*  CONSOLE >
    cx, cy, cw, ch = geo['console']
    d.rectangle([0, cy * S, W * S, (cy + ch) * S], fill=accent)
    sf, sb = mono(100, 34), mono(205, 40)
    mid = (cy + ch / 2) * S
    d.rectangle([0, cy * S, 300 * S, (cy + ch) * S], fill=dark)
    d.text((44 * S, mid - 24 * S), '[a52sxq]', font=sb, fill=accent)
    d.text((330 * S, mid - 20 * S), '0:deck  1:log*', font=sf, fill=dark)
    lab = 'CONSOLE >'
    d.text(((cx + cw - 30) * S - sb.getlength(lab), mid - 24 * S), lab, font=sb, fill=dark)
    return img.resize((W, H), Image.LANCZOS)
