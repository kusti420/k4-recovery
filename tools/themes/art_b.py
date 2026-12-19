#!/usr/bin/env python3
"""Baked scenes for seven concept themes (07-13): dashboard-gauges,
single-column-list, card-stack, minimal-mono, neon-synthwave, dot-matrix,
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


def band():
    return R(0, 0, W, BAND, '#000')


def render(parts, path):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">' + ''.join(parts) + band() + '</svg>'
    with tempfile.TemporaryDirectory() as d:
        src, png = Path(d) / 's.svg', Path(d) / 's.png'
        src.write_text(svg)
        subprocess.run(['rsvg-convert', '-w', str(W), '-h', str(H), '-o', str(png), str(src)], check=True)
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
def dashboard_gauges(geo, sel, page):
    o = [R(0, 0, W, H, '#06080a')]
    if page:
        return o + [T(176, 300, 'A52SXQ · RECOVERY', '#88aaaa', 36, 600, ls=6), L(52, 396, 1028, 396, '#1e2a30', 2)]
    o.append(T(540, 210, 'A52SXQ · RECOVERY', '#88aaaa', 36, 600, 'middle', ls=6))
    ax, ay, aw, ah = geo['activity']
    cx, cy, r = ax + aw // 2, ay + ah // 2, min(aw, ah) // 2 - 24
    # Gauge track the live beads sit on: a ring only, its inside stays plain for the label.
    o.append(C(cx, cy, r, 'none', '#141c21', 44))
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
        return o + page_title('Recovery', 'Galaxy A52s 5G', '#fff', '#888', 72, 34)
    o += [T(60, 250, 'Recovery', '#fff', 80, 700), T(62, 306, 'Galaxy A52s 5G', '#888', 36)]
    for i in range(8):
        x, y, w, h = geo['items'][i]
        ink = '#000' if i == 5 else '#fff'
        o.append(R(x, y, w, h + 60 if i < 7 else h, STACK[i], 44))
        if sel:
            o.append(R(x + 6, y + 6, w - 12, (h + 60 if i < 7 else h) - 12, 'none', 38, ink, 5))
        o += [T(x + 50, y + 88, A[i], ink, 64, 800), T(x + w - 50, y + 88, G[i], ink, 58, font=SYM, a='end')]
        if i == 7:
            o.append(T(x + 52, y + 150, HINTS[i] + '  →', ink, 36, op=.85))
    x, y, w, h = geo['console']
    o += [R(x, y, w, h, '#222', 44), T(x + w / 2, y + h / 2 + 15, 'Console', '#fff', 42, 500, 'middle')]
    return o


# ---------------------------------------------------------------- 10 minimal
def minimal_mono(geo, sel, page):
    o = [R(0, 0, W, H, '#000')]
    if page:
        return o + page_title('recovery', 'a52sxq', '#fff', '#555', 56, 34, tw=300)
    o += [T(100, 360, 'recovery', '#fff', 56, 300), T(100, 420, 'a52sxq', '#555', 36, 300)]
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        if sel:
            o.append(R(x - 60, y + h / 2 - 2, 36, 4, '#fff'))
        o.append(T(x, y + h / 2 + 26, a.lower(), '#fff' if sel or i < 4 else '#999', 72, 300 if sel else 200))
    x, y, w, h = geo['console']
    o.append(T(x + w, y + h / 2 + 14, 'console', '#fff', 40, 300, 'end'))
    return o


# ---------------------------------------------------------------- 11 synthwave
def neon_synthwave(geo, sel, page):
    defs = ('<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0d0221"/>'
            '<stop offset="1" stop-color="#2a0845"/></linearGradient>'
            '<linearGradient id="sun" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffd319"/>'
            '<stop offset=".55" stop-color="#ff6c11"/><stop offset="1" stop-color="#ff2bd6"/></linearGradient>'
            '<filter id="gl" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="8"/></filter>'
            '<filter id="big" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="40"/></filter></defs>')
    o = [defs, R(0, 0, W, H, 'url(#g)')]
    title = lambda y, sz: [f'<g filter="url(#gl)">{T(540, y, "RECOVERY", "#ff2bd6", sz, 900, "middle", ls=10)}</g>',
                           T(540, y, 'RECOVERY', '#ffd6f6', sz, 900, 'middle', ls=10)]
    if page:
        return o + [f'<g filter="url(#gl)">{T(176, 300, "RECOVERY", "#ff2bd6", 80, 900, ls=8)}</g>',
                    T(176, 300, 'RECOVERY', '#ffd6f6', 80, 900, ls=8),
                    T(180, 352, 'A52SXQ ◆ GALAXY A52S 5G', '#2de2e6', 28, 600, ls=4),
                    L(52, 396, 1028, 396, '#ff2bd6', 2, .6)]
    o += title(260, 110) + [T(540, 330, 'A52SXQ ◆ GALAXY A52S 5G', '#2de2e6', 36, 600, 'middle', ls=4)]
    # Sun: pure art, nothing drawn on it.
    cx, cy, r = 540, 640, 230
    o += [C(cx, cy, r + 10, '#ff2bd6', None).replace('/>', ' opacity=".55" filter="url(#big)"/>'),
          C(cx, cy, r, 'url(#sun)')]
    for k in range(6):
        o.append(R(cx - r, cy + 20 + k * 36, 2 * r, 6 + k * 3, '#1a0533'))
    # Activity panel area (geo activity) stays clean; horizon grid below it.
    ax, ay, aw, ah = geo['activity']
    hz = ay + ah + 20
    o.append(L(0, hz, W, hz, '#2de2e6', 3, .9))
    gb = geo['items'][0][1] - 30
    for k in range(13):
        o.append(L(540 + (k - 6) * 30, hz, 540 + (k - 6) * 260, gb, '#ff2bd6', 2, .45))
    yy, step = hz, 14
    while yy < gb:
        o.append(L(0, yy, W, yy, '#ff2bd6', 2, .45))
        yy += step
        step *= 1.45
    for i, a in enumerate(A):
        x, y, w, h = geo['items'][i]
        if sel:
            o += [f'<g filter="url(#gl)">{R(x + 4, y + 4, w - 8, h - 8, "none", 20, "#ff2bd6", 6)}</g>',
                  R(x + 3, y + 3, w - 6, h - 6, '#3a0b5e', 20, '#ff2bd6', 3),
                  T(x + w / 2, y + h / 2 + 15, a.upper(), '#ffd6f6', 42, 800, 'middle', ls=3)]
        else:
            o += [R(x + 3, y + 3, w - 6, h - 6, '#14042b', 20, '#2de2e6', 3),
                  T(x + w / 2, y + h / 2 + 15, a.upper(), '#2de2e6', 42, 700, 'middle', ls=3)]
    x, y, w, h = geo['console']
    o += [R(x + 3, y + 3, w - 6, h - 6, '#14042b', 20, '#ff2bd6', 3),
          T(x + w / 2, y + h / 2 + 15, 'CONSOLE  ▸', '#ff2bd6', 40, 700, 'middle', ls=3)]
    return o


# ---------------------------------------------------------------- 12 dot matrix
def dot_text(x, y, text, cell, c='#fff', font='DejaVu Sans Mono:bold', px=11):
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
        return o + dot_text(180, 238, 'RECOVERY', 7) + [C(1000, 250, 14, '#d71921'),
                                                         T(180, 360, 'A52SXQ', '#888', 30, font=MONO, ls=6)]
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
        return o + page_title('Recovery', 'Galaxy A52s 5G', '#fff', '#8e8e93', 72, 34)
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
              T(x + 75, y + h / 2 + 14, G[i], '#fff', 40, font=SYM, a='middle'),
              T(x + 150, y + h / 2 + 16, a, '#fff', 46),
              chevron(x + w - 44, y + h / 2, '#0a84ff' if sel else '#5a5a5e', 0.9, 5)]
        if i % 4 != 3 and not sel:
            o.append(L(x + 150, y + h - 1, x + w, y + h - 1, '#38383a', 2))
    x, y, w, h = geo['console']
    o += [R(x, y, w, h, '#1c1c1e', 36), T(x + 40, y + h / 2 + 16, 'Console', '#0a84ff', 46),
          chevron(x + w - 44, y + h / 2, '#5a5a5e', 0.9, 5)]
    return o


SCENES = {
    'dashboard-gauges': dashboard_gauges, 'single-column-list': single_column_list, 'card-stack': card_stack,
    'minimal-mono': minimal_mono, 'neon-synthwave': neon_synthwave, 'dot-matrix': dot_matrix, 'ios-sheets': ios_sheets,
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
        render(fn(geo, False, True), out / 'page.png')
        print(tid, 'font.png home.png home_sel.png page.png')


if __name__ == '__main__':
    main(sys.argv[1:])
