# single-column-list: the contents page of a print magazine.
# Huge serif masthead, entries as a table of contents with big serif folios,
# hairline rules, one hot magenta accent. Built by tools/themes/build.py.
from PIL import Image, ImageDraw

BG, INK, MUTE, RULE, MAG = (20, 17, 15), (244, 236, 222), (168, 156, 140), (74, 66, 58), (255, 45, 120)
LABELS = ['Install', 'Wipe', 'Backup', 'Restore', 'Mount', 'Files', 'Advanced', 'Reboot']
DEKS = ['Flash a zip or an image', 'Data, cache and dalvik', 'Save partitions to storage',
        'Bring a backup back', 'System, vendor, USB-OTG', 'Browse the storage',
        'Partitions, logs and tools', 'System, recovery, download']


def tracked(d, xy, s, f, fill, track):
    x, y = xy
    for ch in s:
        d.text((x, y), ch, font=f, fill=fill)
        x += f.getlength(ch) + track
    return x


def scene(b, kv, geo, selected, page):
    W, H = 1080, 2400
    img = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(img)
    if page:
        return img  # page_title = name: the engine draws the headline
    serif = lambda s, bold=True: b.font('Noto Serif', s, bold)
    sans = lambda s, w=700: b.font('Inter:weight=%d' % {700: 200, 400: 80, 900: 210}[w], s)
    ax, ay, aw, ah = geo['activity']
    top = ay + ah
    # Kicker row with a double rule: the masthead.
    d.rectangle([40, top + 18, W - 40, top + 21], fill=INK)
    d.rectangle([40, top + 27, W - 40, top + 28], fill=INK)
    k = sans(28)
    tracked(d, (40, top + 44), 'ISSUE 9.3', k, MAG, 4)
    s = 'A52S 5G  /  RECOVERY'
    tracked(d, (W - 40 - k.getlength(s) - 4 * len(s), top + 44), s, k, INK, 4)
    f = serif(176)
    d.text((32, top + 70), 'Contents', font=f, fill=INK)
    d.rectangle([40, geo['items'][0][1] - 14, W - 40, geo['items'][0][1] - 12], fill=INK)
    nf, tf, df = serif(92), serif(64), sans(30, 400)
    for i, (x, y, w, h) in enumerate(geo['items']):
        if selected:
            d.rectangle([0, y, W, y + h - 1], fill=INK)
        ink = BG if selected else INK
        n = '%02d' % (i + 1)
        d.text((x, y + (h - 92) / 2 - 22), n, font=nf, fill=MAG if not selected else (214, 0, 86))
        tx = x + 170
        d.text((tx, y + h / 2 - 62), LABELS[i], font=tf, fill=ink)
        d.text((tx + 2, y + h / 2 + 26), DEKS[i], font=df, fill=(80, 70, 60) if selected else MUTE)
        if not selected and i < 7:
            d.rectangle([tx, y + h - 1, W - 40, y + h - 1], fill=RULE)
    cx, cy, cw, ch = geo['console']
    d.rectangle([cx, cy, cx + cw, cy + ch], outline=INK, width=3)
    cf = serif(56)
    d.text((cx + 40, cy + (ch - 56) / 2 - 16), 'Console', font=cf, fill=INK)
    s = 'THE LIVE LOG  →'
    tracked(d, (cx + cw - 40 - k.getlength(s) - 3 * len(s), cy + (ch - 28) / 2 - 4), s, k, MAG, 3)
    return img
