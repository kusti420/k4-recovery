"""Bottom sheet: a calm canvas of big rounded tiles, and the Activity as a
tall sheet pulled up from the bottom edge with a grab handle; its state word
is the biggest type on the screen. The selected tile fills solid orange."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/themes'))
import art_b as A  # noqa: E402

BG, TILE, SHEET, ACC = '#0a0a0a', '#181818', '#1c1c1c', '#fc3a07'
SUBS = ['Zip or image', 'Data, cache', 'Partitions', 'From a backup', 'Partitions, USB', 'Browse storage',
        'Tools, logs', 'System, download']


def scene(b, kv, geo, sel, page):
    from PIL import Image
    T, R = A.T, A.R
    o = [R(0, 0, A.W, A.H, BG)]
    if page:
        ax, ay, aw, ah = geo['page_activity']
        o += [R(0, ay - 40, A.W, A.H, SHEET, 64), R(A.W / 2 - 60, ay - 22, 120, 12, '#444', 6)]
    else:
        o += [T(56, 262, 'Recovery', '#fff', 108, 800, ls=-4),
              T(60, 316, 'Galaxy A52s 5G  ·  a52sxq', '#9a9a9a', 32, 500)]
        for i, a in enumerate(A.A):
            x, y, w, h = geo['items'][i]
            o.append(R(x, y, w, h, ACC if sel else TILE, 44))
            o += [A.C(x + 74, y + 74, 42, '#000' if sel else '#2a1208'),
                  A.icon(i, x + 74, y + 74, 44, '#fff' if sel else ACC, 5),
                  T(x + 40, y + h - 66, a, '#fff', 56, 800, ls=-1),
                  T(x + 42, y + h - 28, SUBS[i], '#ffffff' if sel else '#a0a0a0', 28, 500, op=.9 if sel else 1)]
        x, y, w, h = geo['console']
        o += [R(x, y, w, h, TILE, h // 2), T(x + 56, y + h / 2 + 15, '>_', ACC, 42, 800, font=A.MONO),
              T(x + 130, y + h / 2 + 15, 'Console', '#fff', 42, 700), A.chevron(x + w - 50, y + h / 2, '#777', 1, 5)]
        ax, ay, aw, ah = geo['activity']
        # The sheet: rounded top, square bottom (runs off the screen), a grab handle.
        o += [R(0, ay - 70, A.W, A.H, SHEET, 64), R(A.W / 2 - 60, ay - 46, 120, 12, '#444', 6)]
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 's.png'
        A.render(o, p)
        return Image.open(p).convert('RGB')
