"""timeline-stepper: a metro line map. The rail is one thick violet line,
each action is a station (white interchange ring), names in condensed
caps; the header is the line's roundel. Drawn at 2x, scaled down."""
from PIL import Image, ImageDraw

S = 2
LINE = (138, 108, 255)
NIGHT = (8, 7, 16)
WHITE = (255, 255, 255)
RX = 92  # rail centre x


def scene(b, kv, geo, selected, page):
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), NIGHT)
    d = ImageDraw.Draw(img)
    s = lambda *v: [int(x * S) for x in v]
    if page:
        # Sub pages: the line keeps running down the left edge.
        d.rectangle(s(0, 146, 14, geo['page_activity'][1] - 40), fill=LINE)
        d.ellipse(s(-20, geo['page_activity'][1] - 60, 20, geo['page_activity'][1] - 20), fill=LINE)
        return img.resize((W, H), Image.Resampling.LANCZOS)
    items = geo['items']
    lab = b.font('Barlow Condensed:weight=210', 84 * S)
    sub = b.font('Barlow Condensed:weight=200', 40 * S)
    num = b.font('Barlow Condensed:weight=200', 34 * S)
    # Header: the line's roundel and name.
    tx, ty, R = 60, 196, 70
    d.ellipse(s(tx, ty, tx + 2 * R, ty + 2 * R), fill=LINE)
    d.ellipse(s(tx + 22, ty + 22, tx + 2 * R - 22, ty + 2 * R - 22), fill=NIGHT)
    d.rectangle(s(tx - 16, ty + R - 20, tx + 2 * R + 16, ty + R + 20), fill=WHITE)
    d.text((S * (tx + R), S * (ty + R + 1)), 'A52S', font=b.font('Barlow Condensed:weight=210', 34 * S), fill=NIGHT, anchor='mm')
    big = b.font('Barlow Condensed:weight=210', 128 * S)
    d.text((S * 240, S * (ty + R - 14)), 'RECOVERY', font=big, fill=WHITE, anchor='ls')
    d.text((S * 244, S * (ty + R + 52)), 'LINE R  ·  8 STATIONS  ·  A52SXQ', font=sub, fill=LINE, anchor='ls')
    # Rail: from the first station to the terminus.
    y0 = items[0][1] + items[0][3] // 2
    y1 = items[7][1] + items[7][3] // 2
    d.rounded_rectangle(s(RX - 14, y0 - 60, RX + 14, y1), 14 * S, fill=LINE)
    ay = geo['activity'][1]
    for yy in range(y1 + 50, ay - 30, 44):
        d.rectangle(s(RX - 6, yy, RX + 6, min(yy + 24, ay - 30)), fill=LINE)
    names = ['INSTALL', 'WIPE', 'BACKUP', 'RESTORE', 'MOUNT', 'FILES', 'ADVANCED', 'REBOOT']
    zones = ['ZIP · IMAGE', 'DATA · CACHE', 'PARTITIONS', 'FROM BACKUP', 'SYSTEM · USB', 'STORAGE', 'TOOLS', 'SYSTEM']
    for i, (x, y, w, h) in enumerate(items):
        cy = y + h // 2
        r = 34 if i in (0, 7) else 26
        d.ellipse(s(RX - r, cy - r, RX + r, cy + r), fill=WHITE)
        d.ellipse(s(RX - r + 11, cy - r + 11, RX + r - 11, cy + r - 11), fill=NIGHT if i not in (0, 7) else LINE)
        if selected:
            d.rounded_rectangle(s(x, y + 6, x + w, y + h - 6), (h - 12) // 2 * S, fill=LINE)
        fg = NIGHT if selected else WHITE
        d.text((S * (x + 44), S * (cy + 4)), names[i], font=lab, fill=fg, anchor='lm')
        d.text((S * (x + w - 44), S * (cy - 18)), f'{i + 1:02d}', font=num, fill=fg if selected else LINE, anchor='rm')
        d.text((S * (x + w - 44), S * (cy + 22)), zones[i], font=sub if False else num, fill=fg if selected else (150, 150, 170), anchor='rm')
    # Console: baked button on its own row.
    cx, cy, cw, ch = geo['console']
    d.rounded_rectangle(s(cx, cy, cx + cw, cy + ch), ch // 2 * S, outline=LINE, width=4 * S)
    d.text((S * (cx + cw // 2), S * (cy + ch // 2)), 'CONSOLE  >', font=b.font('Barlow Condensed:weight=210', 56 * S), fill=WHITE, anchor='mm')
    return img.resize((W, H), Image.Resampling.LANCZOS)
