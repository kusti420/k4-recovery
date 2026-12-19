"""Gauges: an instrument cluster at night. The Activity ring is the
speedometer (a numbered 0-100 dial with a red line), the actions are
warning-light tiles that light up when selected, and a gear selector sits
under them with R engaged: the phone is in Recovery."""
import math
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/themes'))
import art_b as A  # noqa: E402

BG, TILE, RIM, ACC, OK, MUTE = '#06080a', '#0d1215', '#1e2a30', '#fc3a07', '#3fd1a0', '#88aaaa'
DIG_Y = 1800  # ring_digits = 12,1800,1056,170 in home_sel.png (never shown there)


def scene(b, kv, geo, sel, page):
    from PIL import Image
    T, R, C, L = A.T, A.R, A.C, A.L
    o = [R(0, 0, A.W, A.H, BG)]
    if page:
        o.append(L(52, 396, 1028, 396, RIM, 2))
    else:
        ax, ay, aw, ah = geo['activity']
        cx, cy, r = ax + aw // 2, ay + ah // 2, min(aw, ah) // 2 - 24
        o.append(C(cx, cy, r, 'none', '#121a1f', 30))
        if sel:
            o += [T(cx, cy + 46, 'READY', '#ffffff', 132, 300, 'middle', ls=4),
                  T(cx, cy + 116, 'ENGINE OFF · NOTHING RUNNING', MUTE, 26, 600, 'middle', ls=4)]
            for k, ch in enumerate('0123456789%'):
                o.append(T(12 + k * 96 + 48, DIG_Y + 140, ch, '#ffffff', 170 if ch != '%' else 90, 200, 'middle'))
        # The dial: 0..100 clockwise from the top, a tick every 2, numerals every 10,
        # the last tenth in red.
        for k in range(50):
            if 19 <= k <= 31:
                continue  # the dial's open bottom: the readout lines sit there
            a = math.radians(-90 + k * 7.2)
            major = k % 5 == 0
            red = k >= 45
            r0, r1 = r + 40, r + (66 if major else 54)
            o.append(L(cx + r0 * math.cos(a), cy + r0 * math.sin(a), cx + r1 * math.cos(a), cy + r1 * math.sin(a),
                       ACC if red else ('#5a7480' if major else '#24323a'), 5 if major else 3))
            if major:
                rn = r + 96
                o.append(T(cx + rn * math.cos(a), cy + rn * math.sin(a) + 11, str(k * 2), ACC if red else '#7a94a0',
                           34, 700, 'middle'))
        o.append(f'<path d="M{cx + (r + 40) * math.cos(math.radians(234)):.1f} {cy + (r + 40) * math.sin(math.radians(234)):.1f} '
                 f'A{r + 40} {r + 40} 0 0 1 {cx:.1f} {cy - r - 40:.1f}" fill="none" stroke="{ACC}" stroke-width="4"/>')
        for i, a in enumerate(A.A):
            x, y, w, h = geo['items'][i]
            if sel:
                o += [R(x, y, w, h, '#1c0d07', 24, ACC, 4), R(x + 24, y + h - 30, w - 48, 8, ACC, 4)]
            else:
                o.append(R(x + 1, y + 1, w - 2, h - 2, TILE, 24, RIM, 2))
            o += [A.icon(i, x + w / 2, y + h * 0.40, 64, ACC if sel else '#5a7480', 5),
                  T(x + w / 2, y + h * 0.80, a.upper(), '#ffffff' if sel else '#b8ccd6', 28, 700, 'middle', ls=2)]
        # Gear selector: P R N D, R engaged.
        gy = 1930
        if not sel:
            for k, g in enumerate('PRND'):
                gx = 540 + (k - 1.5) * 190
                on = g == 'R'
                if on:
                    o.append(R(gx - 70, gy - 108, 140, 140, ACC, 20))
                o.append(T(gx, gy, g, '#000' if on else '#2e3e46', 110, 800, 'middle'))
            o.append(T(540, gy + 92, 'GEAR R  ·  RECOVERY  ·  A52SXQ', MUTE, 28, 700, 'middle', ls=6))
        x, y, w, h = geo['console']
        o += [R(x + 1, y + 1, w - 2, h - 2, TILE, 24, RIM, 2),
              T(x + w / 2, y + h / 2 + 14, 'CONSOLE', '#b8ccd6', 38, 700, 'middle', ls=8)]
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 's.png'
        A.render(o, p)
        return Image.open(p).convert('RGB')
