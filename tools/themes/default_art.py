#!/usr/bin/env python3
"""The default theme's home sprites: res-xxhdpi/images/custom_title.png
(1080x250, drawn at y 146) and custom_tiles.png (eight 474x360 tiles, each a
442x328 card, radius 40, in a 16 px black margin: the engine's selection rim
and glow sit in that margin, recovery_ui/dashboard.inc DrawDashboard).

Concept: a precision instrument in graphite and signal orange. A black-weight
title, numbered tiles with a black-weight label and a one-line hint.

Usage: tools/themes/default_art.py   (needs rsvg-convert, Pillow)
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import art_b as A  # noqa: E402
import build  # noqa: E402

OUT = build.ROOT / 'res-xxhdpi/images'
ACC = '#fc3a07'
HINT = ['Zip or image', 'Data, cache, dalvik', 'Save partitions', 'From a backup',
        'Partitions, USB', 'Browse storage', 'Tools and logs', 'System, download']


def svg_png(parts, w, h, path):
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">'
           '<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#232327"/>'
           '<stop offset="1" stop-color="#17171a"/></linearGradient></defs>' + ''.join(parts) + '</svg>')
    with tempfile.TemporaryDirectory() as d:
        src, png = Path(d) / 's.svg', Path(d) / 's.png'
        src.write_text(svg)
        fc = Path(d) / 'fonts.conf'
        fc.write_text(f'<?xml version="1.0"?><fontconfig><dir>{build.FONTS}</dir>'
                      '<include ignore_missing="yes">/etc/fonts/fonts.conf</include></fontconfig>')
        env = dict(os.environ, FONTCONFIG_FILE=str(fc))
        subprocess.run(['rsvg-convert', '-w', str(w), '-h', str(h), '-o', str(png), str(src)], check=True, env=env)
        Image.open(png).convert('RGB').save(path, optimize=True)


def title():
    return [A.R(0, 0, 1080, 250, '#000'),
            A.T(46, 164, 'Recovery', '#fff', 150, 900, ls=-7),
            A.R(56, 222, 56, 8, ACC),
            A.T(132, 233, 'GALAXY A52s 5G  ·  A52SXQ', '#a8a8a8', 30, 600, ls=5)]


def tiles():
    o = [A.R(0, 0, 474, 360 * 8, '#000')]
    for i, a in enumerate(A.A):
        y = 360 * i
        x0, y0, w, h = 16, y + 16, 442, 328
        o += [A.R(x0, y0, w, h, 'url(#g)', 40, '#303036', 2),
              A.R(x0 + 40, y0 + 2, w - 80, 2, '#ffffff', 0, op=.06),
              A.C(x0 + 82, y0 + 82, 46, '#2c130a'),
              A.icon(i, x0 + 82, y0 + 82, 48, ACC, 5),
              A.T(x0 + w - 36, y0 + 76, '%02d' % (i + 1), '#7a7a80', 34, 700, 'end', A.MONO),
              A.T(x0 + 36, y0 + h - 74, a, '#ffffff', 66, 900, ls=-2),
              A.T(x0 + 38, y0 + h - 32, HINT[i], '#a0a0a6', 28, 500)]
    return o


if __name__ == '__main__':
    svg_png(title(), 1080, 250, OUT / 'custom_title.png')
    svg_png(tiles(), 474, 360 * 8, OUT / 'custom_tiles.png')
    print('default custom_title.png custom_tiles.png')
