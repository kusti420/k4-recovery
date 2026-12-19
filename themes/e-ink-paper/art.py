"""Paper: a letterpress title page printed in two inks, black and vermilion.
A huge serif "Recovery" over a heavy vermilion rule, then a table of
contents: roman chapter numerals, dot leaders and page numbers. The selected
chapter is printed in reverse, paper on solid black."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/themes'))
import art_b as A  # noqa: E402

SERIF = 'Noto Serif,serif'
PAPER, INK, RED, MUTE = '#ecebe4', '#1a1a1a', '#b42a14', '#555555'
ROMAN = ['I', 'II', 'III', 'IV', 'V', 'VI', 'VII', 'VIII']


def scene(b, kv, geo, sel, page):
    from PIL import Image
    o = [A.R(0, 0, A.W, A.H, PAPER)]
    if not page:
        o += [A.T(52, 372, 'Recovery', INK, 196, 700, font=SERIF, ls=-6),
              A.R(60, 404, 960, 10, RED),
              A.T(60, 462, 'A FIELD MANUAL FOR THE GALAXY A52s 5G', RED, 30, 700, font=SERIF, ls=4)]
        for i, a in enumerate(A.A):
            x, y, w, h = geo['items'][i]
            cy = y + h / 2
            if sel:
                o.append(A.R(x, y, w, h, INK))
            fg = PAPER if sel else INK
            num = '#ff6a4d' if sel else RED
            o += [A.T(x + 104, cy + 17, ROMAN[i], num, 42, 700, 'end', SERIF),
                  A.T(x + 136, cy + 24, a, fg, 68, 400, font=SERIF)]
            lw = b.font('Noto Serif', 68).getlength(a)
            o.append(f'<line x1="{x + 136 + lw + 24:.0f}" y1="{cy + 20}" x2="{x + w - 90}" y2="{cy + 20}" stroke="{fg}" '
                     f'stroke-width="5" stroke-dasharray="1 14" stroke-linecap="round" opacity=".55"/>')
            o.append(A.T(x + w - 24, cy + 20, str(i + 1), fg, 48, 400, 'end', SERIF))
            if not sel:
                o.append(A.L(x, y + h + 4, x + w, y + h + 4, '#c8c6ba', 2))
        ax, ay, aw, ah = geo['activity']
        o.append(A.R(60, ay - 6, 960, 6, INK))
        x, y, w, h = geo['console']
        o += [A.R(x, y, w, h, INK), A.R(x, y, 18, h, RED),
              A.T(x + w / 2, y + h / 2 + 18, 'Open the console  →', PAPER, 52, 400, 'middle', SERIF)]
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 's.png'
        A.render(o, p)
        return Image.open(p).convert('RGB')
