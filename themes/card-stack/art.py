"""Card stack: a deck of index cards dealt down the screen. One warm ramp
from charcoal to signal orange, each card tabbed with its number; the front
card (Reboot) is the hero in full accent. The selected card turns paper white."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/themes'))
import art_b as A  # noqa: E402

RAMP = ['#1b1b1b', '#241a17', '#2e1a14', '#3d1c12', '#561f10', '#7a240d', '#b02c09', '#fc3a07']
MONO = A.MONO


def lum(h):
    r, g, b = (int(h[i:i + 2], 16) / 255 for i in (1, 3, 5))
    f = lambda c: c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4
    return 0.2126 * f(r) + 0.7152 * f(g) + 0.0722 * f(b)


def scene(b, kv, geo, sel, page):
    from PIL import Image
    o = [A.R(0, 0, A.W, A.H, '#000')]
    if not page:
        o += [A.T(56, 282, 'Recovery', '#fff', 132, 900, ls=-5),
              A.T(62, 336, 'A DECK OF 8  ·  A52SXQ', '#9a9a9a', 30, 500, font=MONO, ls=4)]
        for i in range(8):
            x, y, w, h = geo['items'][i]
            front = i == 7
            fill = '#f4f1ea' if sel else RAMP[i]
            ink = '#000' if sel or lum(fill) > 0.18 else '#fff'
            num = '#fc3a07' if sel else ('#000' if ink == '#000' else '#8a8a8a')
            hh = h if front else h + 60
            o.append(A.R(x, y, w, hh, fill, 40))
            if i:  # the shadow edge of the card above
                o.append(A.R(x, y, w, 3, '#000', 0, op=.55))
            if front:
                o += [A.T(x + 48, y + 150, 'Reboot', ink, 128, 900, ls=-5),
                      A.T(x + 52, y + 222, 'SYSTEM · RECOVERY · DOWNLOAD →', ink, 30, 600, font=MONO, ls=2, op=.8),
                      A.T(x + w - 44, y + 96, '08', num, 44, 700, 'end', MONO)]
            else:
                o += [A.T(x + 48, y + 88, A.A[i], ink, 66, 800, ls=-2),
                      A.T(x + w - 44, y + 84, '%02d' % (i + 1), num, 40, 700, 'end', MONO)]
        x, y, w, h = geo['console']
        o += [A.R(x + 2, y + 2, w - 4, h - 4, '#000', h // 2 - 2, '#f4f1ea', 4),
              A.T(x + w / 2, y + h / 2 + 15, 'CONSOLE  →', '#f4f1ea', 40, 700, 'middle', MONO, ls=6)]
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 's.png'
        A.render(o, p)
        return Image.open(p).convert('RGB')
