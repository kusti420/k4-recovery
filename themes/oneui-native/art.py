"""One UI 9 look-alike: large left title in the top third, an Activity card,
then the eight actions in two grouped rounded cards on black, low in the
thumb zone. Each row: a coloured round icon tile, the name and a grey
summary. Drawn at 2x and scaled down.

Colours and sizes come from the One UI 9 SecSettings resources (aapt2 dump of
SM-S948B_EUX SecSettings.apk, 9.3.205 tree, dark values; 1 dp = 2.8125 px):
  background   sesl_round_and_bgcolor_dark -> basic_token_gray_100   #010102
  card         sesl_background_color_dark  -> basic_token_gray_95    #17171a
  primary text sesl_primary_text_color_dark -> basic_token_gray_01   #fcfcff
  summary      sesl_secondary_text_color_dark -> basic_token_gray_40 #a3a3a7
  divider      sesl_list_divider_color_dark -> basic_token_gray_80   #3a3a3d
  accent       sesl_primary_dark_color_dark -> basic_token_primary_40 #598fff
  card radius  sesl_rounded_corner_radius 26 dp = 73 px
  title        sesl_appbar_extended_title_text_size 34 sp = 96 px
  row title    sesl_list_primary_text_size 17 sp = 48 px
  summary      sesl_list_secondary_text_size 12 sp ~ 36 px (rounded up for 450 dpi)
Nothing sits behind text: tiles, dividers and cards only frame it.
"""
import math

from PIL import Image, ImageDraw

S = 2
CARD_R = 73
SUMMARY = ['Update from ADB or storage', 'Factory reset, cache, system', 'Save partitions to storage',
           'Bring back a saved backup', 'System, vendor, data, SD card', 'Browse and manage files',
           'Logs, theme, settings', 'System, recovery, download']
# One UI settings icon tile colours (blue, red, green, teal / orange, yellow-brown, grey, purple).
TILE = ['#3e91ff', '#f2555a', '#2fb36b', '#17a7b8', '#ff8a24', '#c58b17', '#7d7d84', '#8f6cff']
GROUP_GAP = 16  # half the gap between the two groups, taken from rows 4 and 5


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
    bg, ink, mute = b.rgb(kv['bg']), b.rgb(kv['ink']), b.rgb(kv['mute'])
    card, rim, accent = b.rgb(kv['surface']), b.rgb(kv['rim']), b.rgb(kv['accent'])
    W, H = b.W, b.H
    img = Image.new('RGB', (W * S, H * S), bg)
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((W, H), Image.LANCZOS)
    p = lambda *v: [x * S for x in v]

    # Large title in the top third, One UI extended app bar style.
    # One UI's split: the top third is only the title, big and calm.
    tf = b.font('Inter:weight=80', 158 * S)
    sf = b.font('Inter:weight=80', 42 * S)
    d.text((W // 2 * S, 400 * S), 'Recovery', font=tf, fill=ink, anchor='ms')
    d.text((W // 2 * S, 480 * S), 'Galaxy A52s 5G  ·  One UI 9', font=sf, fill=mute, anchor='ms')

    items = geo['items']
    lf, mf = b.font('Inter:weight=80', 48 * S), b.font('Inter', 36 * S)
    sel = b.rgb(kv['sel'])
    for g in (0, 1):
        rows = items[g * 4:g * 4 + 4]
        x, y0, w = rows[0][0], rows[0][1] + (GROUP_GAP if g else 0), rows[0][2]
        y1 = rows[-1][1] + rows[-1][3] - (0 if g else GROUP_GAP)
        d.rounded_rectangle(p(x, y0, x + w - 1, y1 - 1), CARD_R * S, fill=card)
        for k, (rx, ry, rw, rh) in enumerate(rows):
            i = g * 4 + k
            top = ry + (GROUP_GAP if g and k == 0 else 0)
            bot = ry + rh - (GROUP_GAP if not g and k == 3 else 0)
            if selected:
                # Pressed row: lighter fill, clipped to the group's rounded shape.
                m = Image.new('L', (W * S, H * S), 0)
                ImageDraw.Draw(m).rounded_rectangle(p(x, y0, x + w - 1, y1 - 1), CARD_R * S, fill=255)
                r = Image.new('L', (W * S, H * S), 0)
                ImageDraw.Draw(r).rectangle(p(rx, top, rx + rw - 1, bot - 1), fill=255)
                from PIL import ImageChops
                img.paste(sel, (0, 0), ImageChops.multiply(m, r))
                d = ImageDraw.Draw(img)
            cy = (top + bot) // 2
            tx = rx + 48 + 48
            d.ellipse(p(tx - 48, cy - 48, tx + 48, cy + 48), fill=(255, 255, 255) if selected else b.rgb(TILE[i]))
            icon(d, i, tx * S, cy * S, 24 * S, b.rgb(TILE[i]) if selected else (255, 255, 255))
            d.text(((rx + 176) * S, (cy - 50) * S), b.LABELS[i], font=lf, fill=ink)
            d.text(((rx + 176) * S, (cy + 8) * S), SUMMARY[i], font=mf, fill=ink if selected else mute)
            if k < 3:
                d.line(p(rx + 176, bot - 1, rx + rw - 48, bot - 1), fill=rim, width=2 * S)
    if selected:
        bake_digits(b, img, S, b.rgb(kv['hero_inner']), b.rgb(kv['ink']), 'Inter:weight=80')
    return img.resize((W, H), Image.LANCZOS)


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
