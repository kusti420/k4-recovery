#!/usr/bin/env python3
"""Baked scenes for six concept themes (07-13): dashboard-gauges,
single-column-list, card-stack, minimal-mono, dot-matrix,
ios-sheets. Each scene is drawn as SVG at the layout's own rectangles (from
the C++ table, via build.geometry) and rendered with rsvg-convert, so it
matches the concept drawings type for type. The phone only blits the result
and draws the live parts (status bar, Activity panel, selection sprite).

Rule kept by every scene: no decoration under any place where the phone
draws text (Activity rectangle, page content, labels).

Usage: tools/themes/art_b.py [theme_id ...]   (needs rsvg-convert, Pillow)
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build  # noqa: E402

W, H, BAND = 1080, 2400, 146
A = build.LABELS
G = ['⬇', '✕', '⧉', '↺', '⏏', '▤', '⚙', '⏻']
SANS = 'Inter,DejaVu Sans,sans-serif'
MONO = 'JetBrainsMono Nerd Font Mono,JetBrains Mono,DejaVu Sans Mono,monospace'
SYM = 'DejaVu Sans,Noto Sans Symbols 2,Noto Sans Symbols,sans-serif'


def esc(s):
    return s.replace('&', '&amp;').replace('<', '&lt;')


def R(x, y, w, h, f, rx=0, st=None, sw=0, op=1):
    s = f' stroke="{st}" stroke-width="{sw}"' if st else ''
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{f}"{s} opacity="{op}"/>'


def T(x, y, t, f='#fff', sz=40, w=400, a='start', font=SANS, op=1, ls=0):
    return (f'<text x="{x}" y="{y}" fill="{f}" font-size="{sz}" font-weight="{w}" text-anchor="{a}" '
            f'font-family="{font}" opacity="{op}" letter-spacing="{ls}">{esc(t)}</text>')


def C(x, y, r, f, st=None, sw=0):
    s = f' stroke="{st}" stroke-width="{sw}"' if st else ''
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{f}"{s}/>'


def L(x1, y1, x2, y2, c, w=2, op=1):
    return f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{c}" stroke-width="{w}" opacity="{op}"/>'


def chevron(x, y, c, s=1.0, w=5):
    """A drawn '›', right edge at x, centred on y (fonts vary too much)."""
    return (f'<path d="M{x - 14 * s:.1f} {y - 16 * s:.1f} L{x:.1f} {y:.1f} L{x - 14 * s:.1f} {y + 16 * s:.1f}" '
            f'fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>')


# Line icons for the eight actions, drawn as paths in a 48x48 box so they
# never depend on a host font having the glyph (empty boxes on other PCs).
ICON_PATHS = [
    'M24 6 V32 M13 21 L24 32 L35 21 M10 41 H38',                                   # install
    'M12 12 L36 36 M36 12 L12 36',                                                 # wipe
    'M16 16 h22 v22 h-22 Z M10 32 V10 H32',                                        # backup
    'M10 24 A14 14 0 1 0 15 13 M8 8 V16 H16',                                      # restore
    'M24 8 L40 28 H8 Z M8 38 H40',                                                 # mount
    'M10 8 H38 V40 H10 Z M17 18 H31 M17 25 H31 M17 32 H26',                        # files
    'M24 15 A9 9 0 1 0 24.01 15 M24 4 V10 M24 38 V44 M4 24 H10 M38 24 H44 '
    'M10 10 L14 14 M34 34 L38 38 M38 10 L34 14 M14 34 L10 38',                     # advanced
    'M24 6 V22 M15 12 A16 16 0 1 0 33 12',                                         # reboot
]


def icon(i, cx, cy, size, c, sw=4.0):
    """Action icon i centred on cx, cy, size px tall, stroke sw px."""
    k = size / 48
    return (f'<g transform="translate({cx - size / 2:.1f} {cy - size / 2:.1f}) scale({k:.4f})">'
            f'<path d="{ICON_PATHS[i]}" fill="none" stroke="{c}" stroke-width="{sw / k:.2f}" '
            f'stroke-linecap="round" stroke-linejoin="round"/></g>')


def band():
    return R(0, 0, W, BAND, '#000')


def render(parts, path):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">' + ''.join(parts) + band() + '</svg>'
    with tempfile.TemporaryDirectory() as d:
        src, png = Path(d) / 's.svg', Path(d) / 's.png'
        src.write_text(svg)
        # The shipped OFL fonts first, so the scene matches the atlases on any PC.
        fc = Path(d) / 'fonts.conf'
        fc.write_text(f'<?xml version="1.0"?><fontconfig><dir>{build.FONTS}</dir>'
                      '<include ignore_missing="yes">/etc/fonts/fonts.conf</include></fontconfig>')
        env = dict(__import__('os').environ, FONTCONFIG_FILE=str(fc))
        subprocess.run(['rsvg-convert', '-w', str(W), '-h', str(H), '-o', str(png), str(src)], check=True, env=env)
        build.save(Image.open(png), path)


def page_title(title, sub, tc, sc, tsz, ssz, tw=700, font=SANS, ls=0, sls=0, rule=None):
    """Sub page header right of the back arrow (x 24..144, y 215..335)."""
    o = [T(176, 282, title, tc, tsz, tw, font=font, ls=ls)]
    if sub:
        o.append(T(178, 282 + ssz + 14, sub, sc, ssz, font=font, ls=sls))
    if rule:
        o.append(L(52, 396, 1028, 396, rule, 2))
    return o


# ---------------------------------------------------------------- 07 gauges
DIG_Y = 1800  # ring_digits = 12,1800,1056,170: empty in every other use


def dashboard_gauges(geo, sel, page):
    o = [R(0, 0, W, H, '#06080a')]
    if page:
        return o + [T(176, 300, 'A52SXQ · RECOVERY', '#88aaaa', 36, 600, ls=6), L(52, 396, 1028, 396, '#1e2a30', 2)]
    o.append(T(540, 210, 'A52SXQ · RECOVERY', '#88aaaa', 36, 600, 'middle', ls=6))
    ax, ay, aw, ah = geo['activity']
    cx, cy, r = ax + aw // 2, ay + ah // 2, min(aw, ah) // 2 - 24
    # Gauge track the live beads sit on: a ring only, its inside stays plain for the label.
    o.append(C(cx, cy, r, 'none', '#141c21', 30))
    if sel:
        # Idle hub (copied by the phone while nothing runs) and the ring_digits strip
        # "0123456789%" in light type, in a part of this image that is never shown.
        o += [T(cx, cy + 40, 'READY', '#ffffff', 120, 200, 'middle', ls=2),
              T(cx, cy + 110, 'NOTHING RUNNING', '#88aaaa', 30, 600, 'middle', ls=5)]
        for k, ch in enumerate('0123456789%'):
            o.append(T(12 + k * 96 + 48, DIG_Y + 140, ch, '#ffffff', 170 if ch != '%' else 90, 200, 'middle'))
    o.append(C(cx, cy, r + 34, 'none', '#10161a', 2))
    for k in range(60):  # tick marks outside the track
        a = math.radians(-90 + k * 6)
        r0, r1 = r + 44, r + (60 if k % 5 == 0 else 52)
        o.append(L(cx + r0 * math.cos(a), cy + r0 * math.sin(a), cx + r1 * math.cos(a), cy + r1 * math.sin(a),
                   '#2a3a42' if k % 5 == 0 else '#18222a', 3))
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        if sel:
            o += [R(x, y, w, h, '#1a1410', 28, '#fc3a07', 4), R(x + 16, y + h - 26, w - 32, 6, '#fc3a07', 3)]
        else:
            o.append(R(x + 1, y + 1, w - 2, h - 2, '#10161a', 28, '#1e2a30', 2))
        c = '#ffffff' if sel else '#ccddee'
        o += [T(x + w / 2, y + h * 0.47, G[i], '#fc3a07' if sel else c, 60, font=SYM, a='middle'),
              T(x + w / 2, y + h * 0.80, a, c, 32, 600 if sel else 500, 'middle')]
    cx_, cy_, cw, ch = geo['console']
    o += [R(cx_ + 1, cy_ + 1, cw - 2, ch - 2, '#10161a', 28, '#1e2a30', 2),
          T(cx_ + cw / 2, cy_ + ch / 2 + 15, 'Console', '#ccddee', 42, 500, 'middle')]
    return o


# ---------------------------------------------------------------- 08 list
HINTS = ['Flash a zip or image', 'Data, cache, dalvik', 'Save partitions', 'From a backup',
         'System, vendor, USB-OTG', 'Browse storage', 'Partitions, logs, tools', 'System, recovery, download']


def single_column_list(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o + page_title('Recovery', 'Galaxy A52s 5G', '#fff', '#888', 64, 36, rule='#1a1a1a')
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        if sel:
            o += [R(x, y, w, h, '#1b0a05', 28), R(x, y + 24, 8, h - 48, '#fc3a07', 4)]
        iy = y + (h - 96) // 2
        o += [R(x + 24, iy, 96, 96, '#2a1208' if sel else '#1c1c1c', 28),
              T(x + 72, iy + 66, G[i], '#fc3a07', 50, font=SYM, a='middle'),
              T(x + 160, y + h / 2 - 8, a, '#fff', 50, 600 if sel else 500),
              T(x + 160, y + h / 2 + 46, HINTS[i], '#aaa' if sel else '#888', 34),
              chevron(x + w - 30, y + h / 2, '#fc3a07' if sel else '#555', 1.1)]
        if i < 7 and not sel:
            o.append(L(x + 160, y + h + 7, x + w, y + h + 7, '#1a1a1a', 2))
    x, y, w, h = geo['console']
    o += [L(x, y - 20, x + w, y - 20, '#1a1a1a', 2),
          R(x + 24, y + (h - 96) // 2, 96, 96, '#1c1c1c', 28),
          T(x + 72, y + h / 2 + 16, '>_', '#fc3a07', 40, 700, 'middle', font=MONO),
          T(x + 160, y + h / 2 + 16, 'Console', '#fff', 46, 500),
          chevron(x + w - 30, y + h / 2, '#555', 1.1)]
    return o


# ---------------------------------------------------------------- 09 card stack
STACK = ['#FC3A07', '#E0245E', '#7B3FE4', '#2D7FF9', '#11A683', '#E8A317', '#5C6B7A', '#B0263A']


def card_stack(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o  # page_title = name: the phone draws the page name
    o += [T(60, 250, 'Recovery', '#fff', 80, 700), T(62, 306, 'Galaxy A52s 5G', '#888', 36)]
    for i in range(8):
        x, y, w, h = geo['items'][i]
        ink = '#000' if i == 5 else '#fff'
        o.append(R(x, y, w, h + 60 if i < 7 else h, STACK[i], 44))
        if sel:
            o.append(R(x + 6, y + 6, w - 12, (h + 60 if i < 7 else h) - 12, 'none', 38, ink, 5))
        o += [T(x + 50, y + 88, A[i], ink, 64, 800), icon(i, x + w - 74, y + 66, 48, ink, 5)]
        if i == 7:
            o.append(T(x + 52, y + 150, HINTS[i] + '  →', ink, 36, op=.85))
    x, y, w, h = geo['console']
    o += [R(x, y, w, h, '#222', 44), T(x + w / 2, y + h / 2 + 15, 'Console', '#fff', 42, 500, 'middle')]
    return o


# ---------------------------------------------------------------- 10 minimal
def minimal_mono(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o  # page_title = name
    o += [T(100, 360, 'recovery', '#fff', 56, 300), T(100, 420, 'a52sxq', '#555', 36, 300)]
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        if sel:
            o.append(R(x - 60, y + h / 2 - 2, 36, 4, '#fff'))
        o.append(T(x, y + h / 2 + 26, a.lower(), '#fff' if sel or i < 4 else '#999', 72, 300 if sel else 200))
    x, y, w, h = geo['console']
    o.append(T(x + w, y + h / 2 + 14, 'console', '#fff', 40, 300, 'end'))
    return o


# ---------------------------------------------------------------- 12 dot matrix
def dot_text(x, y, text, cell, c='#fff', font='JetBrains Mono:bold', px=11):
    """Text as an LED matrix: render small, then one dot per lit pixel."""
    from PIL import ImageDraw, ImageFont
    f = ImageFont.truetype(build.font_file(font.split(':')[0], 'bold' in font), px)
    bb = f.getbbox(text)
    im = Image.new('L', (bb[2] + 2, bb[3] + 2), 0)
    ImageDraw.Draw(im).text((1, 1), text, 255, font=f)
    o = []
    for j in range(im.height):
        for i in range(im.width):
            if im.getpixel((i, j)) > 110:
                o.append(C(x + i * cell, y + (j - bb[1]) * cell, cell * 0.38, c))
    return o


def dot_matrix(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o + [C(1000, 166, 14, '#d71921')]  # page_title = name
    o += dot_text(64, 200, 'RECOVERY', 10) + [C(1000, 240, 18, '#d71921'), T(60, 360, 'A52SXQ', '#888', 36, font=MONO, ls=6)]
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        rx = h // 2 if i % 3 == 0 else 28
        o.append(R(x, y, w, h, '#fff' if sel else '#111', rx))
        o += [T(x + 50, y + h / 2 + 16, a.upper(), '#000' if sel else '#fff', 44, 700, font=MONO, ls=3),
              C(x + w - 50 - (20 if i % 3 == 0 else 0), y + 50, 9, '#d71921' if sel or i == 0 else '#444')]
    x, y, w, h = geo['console']
    o += [R(x, y, w, h, '#fff', h // 2), T(x + w / 2, y + h / 2 + 16, 'CONSOLE', '#000', 44, 700, 'middle', MONO, ls=6)]
    return o


# ---------------------------------------------------------------- 13 iOS sheets
IOS = ['#FF9F0A', '#FF453A', '#0A84FF', '#30D158', '#64D2FF', '#BF5AF2', '#8E8E93', '#FF375F']


def ios_sheets(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o  # page_title = name
    o += [T(60, 262, 'Recovery', '#fff', 92, 700), T(62, 322, 'Galaxy A52s 5G', '#8e8e93', 38)]
    it = geo['items']
    for g in (it[:4], it[4:]):
        x, y, w = g[0][0], g[0][1], g[0][2]
        o.append(R(x, y, w, g[-1][1] + g[-1][3] - y, '#1c1c1e', 36))
    for i, a in enumerate(A):
        x, y, w, h = it[i]
        if sel:
            top, bot = i % 4 == 0, i % 4 == 3
            o.append(f'<clipPath id="k{i}"><rect x="{x}" y="{y}" width="{w}" height="{h}"/></clipPath>')
            o.append(f'<g clip-path="url(#k{i})">' + R(x, y - (0 if top else 40), w, h + (0 if top else 40) + (0 if bot else 40), '#2c2c2e', 36) + '</g>')
        o += [R(x + 40, y + (h - 70) // 2, 70, 70, IOS[i], 18),
              icon(i, x + 75, y + h / 2, 38, '#fff', 4),
              T(x + 150, y + h / 2 + 16, a, '#fff', 46),
              chevron(x + w - 44, y + h / 2, '#0a84ff' if sel else '#5a5a5e', 0.9, 5)]
        if i % 4 != 3 and not sel:
            o.append(L(x + 150, y + h - 1, x + w, y + h - 1, '#38383a', 2))
    x, y, w, h = geo['console']
    o += [R(x, y, w, h, '#1c1c1e', 36), T(x + 40, y + h / 2 + 16, 'Console', '#0a84ff', 46),
          chevron(x + w - 44, y + h / 2, '#5a5a5e', 0.9, 5)]
    return o

# ---------------------------------------------------------------- 02 material pills
def material_you_pills(geo, sel, page):
    """Tonal pills, each with its icon in a round chip; the title is baked too."""
    o = [R(0, 0, W, H, '#1a1110')]
    if page:
        return o
    o += [T(60, 268, 'Recovery', '#ffdad2', 96, 400), T(62, 330, 'Galaxy A52s 5G · a52sxq', '#d8c2bc', 38)]
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        r = h // 2
        o.append(R(x, y, w, h, '#8c2a12' if sel else '#3b2b27', r))
        cr = h * 0.27
        o += [C(x + r, y + h / 2, cr, '#ffdad2' if sel else '#5a4540'),
              T(x + r, y + h / 2 + 17, G[i], '#8c2a12' if sel else '#ffdad2', 44, font=SYM, a='middle'),
              T(x + r + cr + 28, y + h / 2 + 17, a, '#ffffff' if sel else '#ffdad2', 50, 500)]
    return o


# ---------------------------------------------------------------- 14/15 tiles
def tiles(geo, sel, page, centred, title_y, sub):
    """Icon tiles (bottom sheet: icon over a centred label; status bar: icon
    top left, label bottom left), the title baked above them."""
    o = [R(0, 0, W, H, '#0a0a0a' if centred else '#000')]
    if page:
        return o
    o += [T(60, title_y, 'Recovery', '#fff', 84, 700), T(62, title_y + 52, sub, '#8a8a8a', 34)]
    tile, rim, acc = '#161616', '#fc3a07', '#fc3a07'
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        o.append(R(x, y, w, h, '#3a1206' if sel else tile, 36))
        if sel:
            o.append(R(x + 2, y + 2, w - 4, h - 4, 'none', 34, rim, 4))
        ic = '#ffffff' if sel else acc
        if centred:
            o += [icon(i, x + w / 2, y + h / 2 - 34, 64, ic, 5), T(x + w / 2, y + h / 2 + 64, a, '#fff', 42, 600, 'middle')]
        else:
            o += [icon(i, x + 64, y + 66, 52, ic, 5), T(x + 40, y + h - 44, a, '#fff', 52, 700)]
    x, y, w, h = geo['console']
    o.append(R(x, y, w, h, '#3a1206' if sel else tile, 36))
    if sel:
        o.append(R(x + 2, y + 2, w - 4, h - 4, 'none', 34, rim, 4))
    if centred:
        o += [T(x + w / 2, y + h / 2 - 10, '>_', acc, 64, 700, 'middle', MONO), T(x + w / 2, y + h / 2 + 64, 'Console', '#fff', 42, 600, 'middle')]
    else:
        o += [T(x + 40, y + h / 2 + 18, 'Console', '#fff', 48, 600), chevron(x + w - 44, y + h / 2, '#8a8a8a', 0.9, 5)]
    return o


def bottom_sheet(geo, sel, page):
    return tiles(geo, sel, page, True, 250, 'a52sxq')


def statusbar_tiles(geo, sel, page):
    return tiles(geo, sel, page, False, geo['items'][0][1] - 90, 'Galaxy A52s 5G  ·  a52sxq')


SCENES = {
    'dashboard-gauges': dashboard_gauges, 'single-column-list': single_column_list, 'card-stack': card_stack,
    'material-you-pills': material_you_pills, 'minimal-mono': minimal_mono, 'dot-matrix': dot_matrix, 'ios-sheets': ios_sheets,
    'bottom-sheet-activity': bottom_sheet, 'statusbar-activity': statusbar_tiles,
}


def main(ids):
    for tid in ids or SCENES:
        out = build.THEMES / tid
        kv = build.conf(out / 'theme.conf')
        if 'art.font' in kv:
            build.build_font(kv, out)
        geo = build.geometry(out / 'theme.conf')
        fn = SCENES[tid]
        render(fn(geo, False, False), out / 'home.png')
        render(fn(geo, True, False), out / 'home_sel.png')
        if 'page_image' in kv:
            render(fn(geo, False, True), out / 'page.png')
        print(tid, 'font.png home.png home_sel.png page.png')


if __name__ == '__main__':
    main(sys.argv[1:])
