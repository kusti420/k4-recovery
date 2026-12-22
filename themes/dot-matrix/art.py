"""Dot matrix: a station departure board at night. Amber LED dots on black,
each action a departure line with its number; the selected line is lit solid
amber with the dots knocked out in black."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/themes'))
import art_b as A  # noqa: E402

AMBER, DIM, BG = '#ffb000', '#3a2800', '#000'


def scene(b, kv, geo, sel, page):
    from PIL import Image
    o = [A.R(0, 0, A.W, A.H, BG)]
    if not page:
        # The board's name, in big dots, with the unlit grid behind nothing else.
        o += A.dot_text(62, 214, 'RECOVERY', 13, AMBER, px=11)
        o += [A.T(62, 384, 'DEPARTURES  ·  A52SXQ', '#b98a2a', 30, 700, font=A.MONO, ls=5),
              A.L(60, 404, 1020, 404, '#3a2800', 2)]
        for i, a in enumerate(A.A):
            x, y, w, h = geo['items'][i]
            fg = BG if sel else AMBER
            if sel:
                o.append(A.R(x, y, w, h, AMBER))
            else:
                o.append(A.L(x, y + h + 4, x + w, y + h + 4, '#1c1400', 2))
            o += A.dot_text(x + 24, y + 22, a.upper(), 7, fg, px=10)
            o += A.dot_text(x + w - 130, y + 22, '%02d' % (i + 1), 7, BG if sel else '#a07000', px=10)
        x, y, w, h = geo['console']
        o += [A.R(x, y, w, h, '#000', 0, AMBER, 4),
              A.T(x + w / 2, y + h / 2 + 16, 'CONSOLE  >>', AMBER, 44, 800, 'middle', A.MONO, ls=8)]
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 's.png'
        A.render(o, p)
        return Image.open(p).convert('RGB')
