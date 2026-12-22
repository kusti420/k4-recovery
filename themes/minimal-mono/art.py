"""minimal-mono: a Swiss poster. One enormous lowercase word owns the top,
everything else whispers in grey; the only colour on the screen is one
signal-red dot that marks where you are. Inter Thin against Inter Bold."""
from PIL import Image, ImageDraw

RED = '#ff3b30'
NAMES = ['install', 'wipe', 'backup', 'restore', 'mount', 'files', 'advanced', 'reboot']


def scene(b, kv, geo, selected, page):
    rgb = b.rgb
    img = Image.new('RGB', (b.W, b.H), rgb('#000000'))
    d = ImageDraw.Draw(img)
    if page:
        return img
    # Hero: the word, set huge and thin, tight to the left margin.
    hero = b.font('Inter:weight=0', 214)
    d.text((84, 400), 'recovery', font=hero, fill=rgb('#ffffff'), anchor='ls')
    meta = b.font('Inter:weight=80', 36)
    d.text((100, 512), 'a52sxq', font=meta, fill=rgb('#8a8a8a'), anchor='ls')
    d.text((980, 512), 'lineage / k4', font=meta, fill=rgb('#8a8a8a'), anchor='rs')
    d.line([(100, 536), (980, 536)], fill=rgb('#333333'), width=2)

    num = b.font('Inter:weight=80', 34)
    lab = b.font('Inter:weight=50', 76)
    lab_on = b.font('Inter:weight=200', 76)
    for i, (x, y, w, h) in enumerate(geo['items']):
        base = y + h // 2 + 26
        on = selected
        d.text((x, base - 4), f'{i + 1:02d}', font=num, fill=rgb('#ffffff' if on else '#7a7a7a'), anchor='ls')
        d.text((x + 110, base), NAMES[i], font=lab_on if on else lab, fill=rgb('#ffffff' if on else '#9a9a9a'), anchor='ls')
        if on:
            r = 14
            cx, cy = x + w - 20, y + h // 2
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=rgb(RED))
    ax, ay, aw, ah = geo['activity']
    d.line([(100, ay - 20), (980, ay - 20)], fill=rgb('#333333'), width=2)
    return img
