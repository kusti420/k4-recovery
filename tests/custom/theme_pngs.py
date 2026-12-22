"""Every theme PNG must load in minui, not just in cairo: 8-bit (or less) gray,
RGB or palette, no alpha; backdrops 1080x2400, titles at most 1080x250, fonts
gray with a width divisible by 96."""
import re
import struct
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2] / 'themes'
bad = 0
for conf in sorted(root.glob('*/theme.conf')):
    kv = dict(l.split('=', 1) for l in conf.read_text().splitlines() if '=' in l and not l.lstrip().startswith('#'))
    kv = {k.strip(): v.strip() for k, v in kv.items()}
    for key in ('home_image', 'home_sel_image', 'page_image', 'title_image', 'font'):
        if key not in kv:
            continue
        p = conf.parent / kv[key]
        data = p.read_bytes()[:33] if p.exists() else b''
        if data[:8] != b'\x89PNG\r\n\x1a\n':
            print(f'{p}: missing or not a PNG'); bad += 1; continue
        w, h, depth, ctype = struct.unpack_from('>IIBB', data, 16)
        ok = depth <= 8 and ctype in (0, 2, 3) and (ctype != 2 or depth == 8)
        if key == 'font':
            ok = ok and ctype == 0 and w % 96 == 0 and h % 2 == 0
        elif key == 'title_image':
            ok = ok and w <= 1080 and h <= 250
        else:
            ok = ok and (w, h) == (1080, 2400)
        if not ok:
            print(f'{p}: {w}x{h} depth {depth} colour type {ctype} will not load in minui'); bad += 1
# Picker thumbnails (theme_picker.h kThumbW x kThumbH): every theme has one,
# the default theme's sits with the recovery images.
for thumb in [p.parent / 'thumb.png' for p in sorted(root.glob('*/theme.conf'))] + \
        [root.parent / 'res-xxhdpi/images/theme_thumb_default.png']:
    data = thumb.read_bytes()[:33] if thumb.exists() else b''
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        print(f'{thumb}: missing; run tools/themes/build.py --thumbs'); bad += 1; continue
    w, h, depth, ctype = struct.unpack_from('>IIBB', data, 16)
    if (w, h) != (360, 800) or depth > 8 or ctype not in (0, 2, 3) or (ctype == 2 and depth != 8):
        print(f'{thumb}: {w}x{h} depth {depth} colour type {ctype} will not load as a thumbnail'); bad += 1
sys.exit(1 if bad else 0)
