#!/usr/bin/env python3
"""Pre-render theme assets on the PC: font atlases, title strips and scene
backdrops. Everything expensive (blur, glow, gradients, big type) is baked
here so the phone only blits. Reads themes/<id>/theme.conf (the art.* keys),
writes PNGs next to it. Usage: tools/themes/build.py [theme_id ...]

Needs python3-pillow, g++ and fontconfig (fc-match). See docs/THEMES.md.
"""
import atexit
import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
THEMES = ROOT / 'themes'
W, H, BAND = 1080, 2400, 146
LABELS = ['Install', 'Wipe', 'Backup', 'Restore', 'Mount', 'Files', 'Advanced', 'Reboot']
ICONS = ['⬇', '✕', '⧉', '↺', '⏏', '▤', '⚙', '⏻']


def conf(path):
    kv = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if line and not line.startswith('#') and '=' in line:
            k, v = line.split('=', 1)
            kv[k.strip()] = v.strip()
    return kv


def rgb(v, default='#000000'):
    v = v or default
    return tuple(int(v[i:i + 2], 16) for i in (1, 3, 5))


# Shipped OFL fonts (tools/themes/fonts, licences beside them): the build
# does not depend on what the host has installed. Family -> (file, weight
# axis?); static families list one file per weight.
FONTS = Path(__file__).resolve().parent / 'fonts'
SHIPPED = {
    'Inter': 'Inter-VF.ttf',
    'JetBrains Mono': 'JetBrainsMono-VF.ttf',
    'JetBrainsMono Nerd Font Mono': 'JetBrainsMono-VF.ttf',
    'Space Grotesk': 'SpaceGrotesk-VF.ttf',
    'Nunito': 'Nunito-VF.ttf',
    'VT323': {400: 'VT323-Regular.ttf'},
    'Barlow Condensed': {400: 'BarlowCondensed-Regular.ttf', 700: 'BarlowCondensed-Bold.ttf',
                         900: 'BarlowCondensed-Black.ttf'},
    'Noto Sans Mono': {400: 'NotoSansMono-Regular.ttf', 700: 'NotoSansMono-Bold.ttf'},
    'Noto Serif': {400: 'NotoSerif-Regular.ttf', 700: 'NotoSerif-Bold.ttf'},
}
# fontconfig weights (as in theme.conf specs like Inter:weight=210) to CSS.
FC_WEIGHT = {0: 100, 40: 200, 50: 300, 80: 400, 100: 500, 180: 600, 200: 700, 205: 800, 210: 900, 215: 950}


def parse_spec(family, bold=False):
    """'Inter:weight=210' -> ('Inter', 900)."""
    name, weight = family, 700 if bold else 400
    if ':' in family:
        name, _, rest = family.partition(':')
        for part in rest.split(':'):
            k, _, v = part.partition('=')
            if k == 'weight' and v.isdigit():
                n = int(v)
                weight = FC_WEIGHT.get(n, min(FC_WEIGHT.values(), key=lambda w: abs(w - n)))
            elif k == 'bold' or part == 'bold':
                weight = 700
    if bold:
        weight = max(weight, 700)
    return name.strip(), weight


def font_file(family, bold=False):
    name, weight = parse_spec(family, bold)
    entry = SHIPPED.get(name)
    if isinstance(entry, dict):
        best = min(entry, key=lambda w: abs(w - weight))
        return str(FONTS / entry[best])
    if entry:
        return str(FONTS / entry)
    spec = family + (':bold' if bold else '')
    print(f'warning: font {name!r} is not shipped; using the host font', file=sys.stderr)
    return subprocess.run(['fc-match', '-f', '%{file}', spec], capture_output=True, text=True, check=True).stdout


def font(family, size, bold=False):
    f = ImageFont.truetype(font_file(family, bold), size)
    name, weight = parse_spec(family, bold)
    if isinstance(SHIPPED.get(name), str):
        axes = f.get_variation_axes()
        vals = []
        for a in axes:
            n = a.get('name')
            n = n.decode() if isinstance(n, bytes) else n
            if n == 'Weight':
                vals.append(max(a['minimum'], min(a['maximum'], weight)))
            elif n == 'Optical size':
                vals.append(max(a['minimum'], min(a['maximum'], size * 3 // 4)))
            else:
                vals.append(a['default'])
        f.set_variation_by_axes(vals)
    return f


_geometry_bin = None


def geometry(conf_path):
    """The layout table, from the same C++ header the phone uses."""
    global _geometry_bin
    if _geometry_bin is None:
        tmp = tempfile.TemporaryDirectory()
        atexit.register(tmp.cleanup)
        out = Path(tmp.name) / 'themes'
        subprocess.run(['g++', '-fno-rtti', '-std=c++17', '-I' + str(ROOT / 'recovery_ui/include'), str(ROOT / 'tests/custom/themes.cpp'), '-o', str(out)]
                       + subprocess.run(['pkg-config', '--cflags', '--libs', 'cairo'], capture_output=True,
                                        text=True, check=True).stdout.split(), check=True)
        _geometry_bin = out
    res = subprocess.run([str(_geometry_bin), '--geometry', str(conf_path)], capture_output=True, text=True,
                         check=True, cwd=ROOT)
    return json.loads(res.stdout)


def save(img, path):
    """Opaque RGB, palette-quantised when that keeps it small; minui reads both."""
    img = img.convert('RGB')
    q = img.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    q.save(path, optimize=True)


# ---- Font atlas: minui format, 96 glyphs (0x20..0x7f) per row, regular row
# then bold row, 8-bit grey.
def build_font(kv, out, key='art.font', name='font.png'):
    family, size = kv[key], int(kv.get(key + '_size', '40'))
    dots = kv.get(key + '_style') == 'dots'
    reg, bold = font(family, size * 3 // 4), font(family, size * 3 // 4, True)
    mono = abs(reg.getlength('i') - reg.getlength('M')) < 1
    # minui fonts are fixed-width: proportional faces get a cell near their
    # average letter, wide letters are squeezed a little.
    cw = int(kv.get(key + '_cell', '0')) or math.ceil(reg.getlength('M') if mono else reg.getlength('n') * 1.08)
    atlas = Image.new('L', (cw * 96, size * 2), 0)
    d = ImageDraw.Draw(atlas)
    for row, f in enumerate((reg, bold)):
        asc, desc = f.getmetrics()
        top = row * size + (size - asc - desc) // 2
        for i in range(96):
            ch = chr(32 + i) if i < 95 else ' '
            w = f.getlength(ch)
            if w > cw:
                g = Image.new('L', (math.ceil(w) + 2, size), 0)
                ImageDraw.Draw(g).text((1, top - row * size), ch, font=f, fill=255)
                atlas.paste(g.resize((cw, size)), (i * cw, row * size))
            else:
                d.text((i * cw + (cw - w) / 2, top), ch, font=f, fill=255)
    if dots:
        # LED matrix: sample the glyphs on a grid and draw round dots.
        step = max(3, size // 9)
        src = atlas
        atlas = Image.new('L', src.size, 0)
        d = ImageDraw.Draw(atlas)
        for y in range(0, src.height, step):
            for x in range(0, src.width, step):
                if src.getpixel((min(x + step // 2, src.width - 1), min(y + step // 2, src.height - 1))) > 110:
                    r = step * 0.42
                    d.ellipse([x + step / 2 - r, y + step / 2 - r, x + step / 2 + r, y + step / 2 + r], fill=255)
    atlas.save(out / name, optimize=True)


# ---- Title strip: big type on the theme background.
def draw_title(img, kv, x0, y0, width, align=None):
    d = ImageDraw.Draw(img)
    text = kv.get('art.title', 'Recovery')
    size = int(kv.get('art.title_size', '96'))
    f = font(kv.get('art.title_font', 'Inter'), size, kv.get('art.title_weight', 'bold') == 'bold')
    color = rgb(kv.get('art.title_color', kv.get('ink', '#ffffff')))
    align = align or kv.get('art.title_align', 'left')
    tw = f.getlength(text)
    if tw > width - 100:
        # Never clip: a title wider than its strip shrinks to fit.
        size = int(size * (width - 100) / tw)
        f = font(kv.get('art.title_font', 'Inter'), size, kv.get('art.title_weight', 'bold') == 'bold')
        tw = f.getlength(text)
    x = x0 + 60 if align == 'left' else x0 + (width - tw) / 2
    y = y0 + int(kv.get('art.title_y', '40'))
    if kv.get('art.title_effect') == 'glow':
        glow = Image.new('RGB', img.size, (0, 0, 0))
        ImageDraw.Draw(glow).text((x, y), text, font=f, fill=rgb(kv.get('accent')))
        glow = glow.filter(ImageFilter.GaussianBlur(10))
        img.paste(Image.composite(glow, img, glow.convert('L').point(lambda v: min(255, v * 3))), (0, 0))
        d = ImageDraw.Draw(img)
    d.text((x, y), text, font=f, fill=color)
    sub = kv.get('art.subtitle')
    if sub:
        fs = font(kv.get('art.subtitle_font', kv.get('art.title_font', 'Inter')), int(kv.get('art.subtitle_size', '38')))
        sw = fs.getlength(sub)
        sx = x0 + 60 if align == 'left' else x0 + (width - sw) / 2
        d.text((sx, y + size * float(kv.get('art.subtitle_gap', '1.05'))), sub, font=fs, fill=rgb(kv.get('art.subtitle_color', kv.get('mute', '#888888'))))


def build_title(kv, out):
    img = Image.new('RGB', (W, 240), rgb(kv.get('bg')))
    draw_title(img, kv, 0, 0, W)
    save(img, out / 'title.png')


# ---- Scenes: full backdrops with the static menu drawn in, plus the same
# with every item selected (the phone copies the selected item's rectangle).
def blobs(img, spec):
    small = Image.new('RGB', (W // 8, H // 8), img.getpixel((W // 2, H // 2)))
    d = ImageDraw.Draw(small)
    for cx, cy, r, c in spec:
        d.ellipse([(cx - r) / 8, (cy - r) / 8, (cx + r) / 8, (cy + r) / 8], fill=rgb(c))
    small = small.filter(ImageFilter.GaussianBlur(15))
    img.paste(small.resize((W, H), Image.BICUBIC))


def frosted(img, box, radius, tint=(255, 255, 255), alpha=0.13, border=(255, 255, 255), border_alpha=0.22, bw=2):
    x, y, w, h = box
    region = img.crop((x, y, x + w, y + h)).filter(ImageFilter.GaussianBlur(6))
    region = Image.blend(region, Image.new('RGB', region.size, tint), alpha)
    mask = Image.new('L', region.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius, fill=255)
    img.paste(region, (x, y), mask)
    edge = Image.new('RGB', region.size, border)
    em = Image.new('L', region.size, 0)
    ImageDraw.Draw(em).rounded_rectangle([0, 0, w - 1, h - 1], radius, outline=int(255 * border_alpha), width=bw)
    img.paste(edge, (x, y), em)


def chamfer(d, box, fill, outline=None, width=0, k=28):
    x, y, w, h = box
    pts = [(x + k, y), (x + w, y), (x + w, y + h - k), (x + w - k, y + h), (x, y + h), (x, y + k)]
    d.polygon(pts, fill=fill, outline=outline, width=width)


def scene(kv, geo, selected, page):
    kind = kv['art.scene']
    bg, ink, accent = rgb(kv.get('bg')), rgb(kv.get('ink', '#ffffff')), rgb(kv.get('accent'))
    accent2, text, mute = rgb(kv.get('accent2', kv.get('accent'))), rgb(kv.get('text', kv.get('ink'))), rgb(kv.get('mute', '#888888'))
    img = Image.new('RGB', (W, H), bg)
    lf = font(kv.get('art.label_font', 'Inter'), int(kv.get('art.label_size', '44')), kv.get('art.label_weight') == 'bold')
    icon_font = font(kv.get('art.icon_font', 'DejaVu Sans'), int(kv.get('art.icon_size', '56')))
    case = kv.get('art.label_case', '')
    label = lambda s: s.upper() if case == 'upper' else s.lower() if case == 'lower' else s
    act = geo['page_activity'] if page else geo['activity']

    if kind == 'glass':
        blobs(img, [(200, 500, 380, '#FC3A07'), (900, 1300, 420, '#5b2cff'), (300, 2000, 360, '#00b3a4')])
    elif kind == 'synthwave':
        top, bot = rgb('#0d0221'), rgb('#2a0845')
        d = ImageDraw.Draw(img)
        for y in range(H):
            t = y / H
            d.line([(0, y), (W, y)], fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)))
        if not page:
            ax, ay, aw, ah = geo['activity']
            cx, cy, r = ax + aw // 2, ay + ah // 2, aw // 2 - 10
            glow = Image.new('RGB', (W, H), (0, 0, 0))
            ImageDraw.Draw(glow).ellipse([cx - r - 30, cy - r - 30, cx + r + 30, cy + r + 30], fill=(255, 60, 120))
            glow = glow.filter(ImageFilter.GaussianBlur(40))
            img = Image.composite(glow, img, glow.convert('L').point(lambda v: min(255, v * 2)))
            d = ImageDraw.Draw(img)
            for yy in range(cy - r, cy + r):
                t = (yy - (cy - r)) / (2 * r)
                half = math.sqrt(max(0, r * r - (yy - cy) ** 2))
                c = (255, int(220 - 150 * t), int(60 + 60 * t))
                d.line([(cx - half, yy), (cx + half, yy)], fill=c)
            for k in range(6):
                yy = cy + 20 + k * 36
                d.rectangle([cx - r, yy, cx + r, yy + 6 + k * 3], fill=bot)
            hz = ay + ah + 130
            for k in range(11):
                d.line([(540, hz), (-900 + k * 288, H)], fill=(255, 43, 214), width=2)
            for k in range(9):
                yy = hz + int((k / 8) ** 2 * (H - hz))
                d.line([(0, yy), (W, yy)], fill=(255, 43, 214), width=2)
    elif kind == 'crt':
        d = ImageDraw.Draw(img)
        d.rounded_rectangle([24, BAND + 6, W - 24, H - 24], 50, fill=rgb('#1c1000'))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, BAND], fill=(0, 0, 0))

    # Title: home at the layout's title box, pages right of the back arrow.
    if page:
        # page_title = name: the engine draws the headline itself.
        if kv.get('page_title') != 'name':
            draw_title(img, kv, 150, 150, W - 150, align='left')
    elif kv.get('art.title'):
        draw_title(img, kv, 0, geo['title'][1], W)
    d = ImageDraw.Draw(img)

    if not page:
        for i, (x, y, w, h) in enumerate(geo['items']):
            sel = selected
            name = label(LABELS[i])
            if kind == 'glass':
                frosted(img, (x, y, w, h), 40, alpha=0.24 if sel else 0.13, border=accent if sel else (255, 255, 255),
                        border_alpha=1 if sel else .22, bw=4 if sel else 2)
                d = ImageDraw.Draw(img)
                d.text((x + 50, y + 30), ICONS[i], font=icon_font, fill=ink)
                d.text((x + 50, y + h - 80), name, font=lf, fill=ink)
            elif kind == 'synthwave':
                c = (255, 43, 214) if sel else (45, 226, 230)
                if sel:
                    d.rounded_rectangle([x, y, x + w, y + h], 20, fill=(70, 10, 80))
                d.rounded_rectangle([x, y, x + w, y + h], 20, outline=c, width=3)
                tw = lf.getlength(name)
                d.text((x + (w - tw) / 2, y + (h - lf.size) / 2 - 4), name, font=lf, fill=c)
            elif kind == 'crt':
                amber, dark = rgb('#ffb000'), rgb('#120a00')
                if sel:
                    d.rectangle([x, y, x + w, y + h], fill=amber)
                d.text((x + 40, y + (h - lf.size) / 2 - 4), ' ' + name, font=lf, fill=dark if sel else amber)
                fk = font('Noto Sans Mono', 40)
                d.text((x + w - 40 - fk.getlength(f'F{i + 1}'), y + (h - 40) / 2 - 2), f'F{i + 1}', font=fk,
                       fill=dark if sel else amber)
            elif kind == 'brutalist':
                if sel:
                    d.rectangle([x, y, x + w, y + h], fill=(255, 255, 255))
                d.line([(0, y), (W, y)], fill=(255, 255, 255), width=4)
                d.text((40, y + (h - lf.size) / 2 - 18), name, font=lf, fill=(0, 0, 0) if sel else (255, 255, 255))
                nf = font(kv.get('art.label_font', 'Inter'), 60, True)
                n = f'0{i + 1}'
                d.text((W - 40 - nf.getlength(n), y + (h - 60) / 2 - 8), n, font=nf, fill=accent if sel else (85, 85, 85))
            elif kind == 'stack':
                cols = ['#FC3A07', '#E0245E', '#7B3FE4', '#2D7FF9', '#11A683', '#E8A317', '#5C6B7A', '#B0263A']
                full = 300
                d.rounded_rectangle([x, y, x + w, y + full], 44, fill=rgb(cols[i]),
                                    outline=(255, 255, 255) if sel else None, width=8 if sel else 0)
                tc = (0, 0, 0) if i == 5 else (255, 255, 255)
                d.text((x + 50, y + 30), name, font=lf, fill=tc)
                d.text((x + w - 50 - icon_font.getlength(ICONS[i]), y + 34), ICONS[i], font=icon_font, fill=tc)
            elif kind == 'hud':
                yel = rgb('#FFC400')
                chamfer(d, (x, y, w, h), yel if sel else rgb('#1b1d1f'), None if sel else rgb('#444444'), 2)
                nf = font('Noto Sans Mono', 34, True)
                d.text((x + 40, y + 30), f'0{i + 1}', font=nf, fill=rgb('#0c0d0e') if sel else yel)
                d.text((x + 40, y + 80), name, font=lf, fill=rgb('#0c0d0e') if sel else (238, 238, 238))
        if kind == 'brutalist':
            y_end = geo['items'][7][1] + geo['items'][7][3]
            d.line([(0, y_end), (W, y_end)], fill=(255, 255, 255), width=4)

    # Panels that stay under live text.
    if kind == 'glass':
        frosted(img, tuple(act), 60, alpha=0.14)
        if not geo['console_inside'] and not page:
            frosted(img, tuple(geo['console']), 60, alpha=0.18)
            d = ImageDraw.Draw(img)
            cx, cy, cw, ch = geo['console']
            f = font('Inter', 42)
            d.text((cx + (cw - f.getlength('Console')) / 2, cy + (ch - 42) / 2 - 6), 'Console', font=f, fill=ink)
    elif kind == 'hud':
        ax, ay, aw, ah = act
        chamfer(d, (ax - 6, ay - 6, aw + 12, ah + 12), None, rgb('#FFC400'), 3)
        if not page:
            cx, cy, cw, ch = geo['console']
            chamfer(d, (cx, cy, cw, ch), rgb('#1b1d1f'), rgb('#FFC400'), 2)
            f = font('Noto Sans Mono', 40, True)
            d.text((cx + 40, cy + (ch - 40) / 2 - 4), 'CONSOLE >', font=f, fill=rgb('#FFC400'))
    elif not page and not geo['console_inside'] and kind in ('synthwave', 'crt', 'brutalist', 'stack'):
        cx, cy, cw, ch = geo['console']
        f = font(kv.get('art.label_font', 'Inter'), 42, True)
        s = label('Console >')
        if kind == 'brutalist':
            # The band is the button: its box, clear of the rounded corners.
            d.rectangle([cx, cy, cx + cw - 1, cy + ch - 1], fill=(255, 255, 255))
            fb = font(kv.get('art.label_font', 'Inter'), 80, True)
            d.text((cx + 16, cy + (ch - 80) / 2 - 14), 'CONSOLE →', font=fb, fill=(0, 0, 0))
        else:
            c = (255, 43, 214) if kind == 'synthwave' else rgb('#ffb000') if kind == 'crt' else (255, 255, 255)
            fillc = {'stack': (34, 34, 34)}.get(kind)
            d.rounded_rectangle([cx, cy, cx + cw, cy + ch], 44 if kind == 'stack' else 0, fill=fillc,
                                outline=None if kind == 'stack' else c, width=3)
            d.text((cx + (cw - f.getlength(s)) / 2, cy + (ch - 42) / 2 - 6), s, font=f, fill=c)

    if kind == 'crt':
        # Scanlines and a phosphor frame over everything baked.
        d = ImageDraw.Draw(img)
        d.rounded_rectangle([60, (BAND + 20) if page else geo['items'][0][1] - 40, W - 60,
                             (H - 40) if page else geo['items'][7][1] + geo['items'][7][3] + 40], 0,
                            outline=rgb('#ffb000'), width=4)
        dark = Image.new('RGB', (W, H), (0, 0, 0))
        mask = Image.new('L', (W, H), 0)
        md = ImageDraw.Draw(mask)
        for y in range(BAND, H, 8):
            md.rectangle([0, y, W, y + 2], fill=60)
        img = Image.composite(dark, img, mask)
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, BAND - 1], fill=(0, 0, 0))
    return img


def build(theme_id):
    out = THEMES / theme_id
    kv = conf(out / 'theme.conf')
    made = []
    if 'art.font' in kv:
        build_font(kv, out)
        made.append('font.png')
    if 'art.big_font' in kv:
        # Big type for percentages and slab words (theme key big_font).
        build_font(kv, out, 'art.big_font', 'big.png')
        made.append('big.png')
    if 'art.mid_font' in kv:
        # Display type for slab lines and page names (theme key mid_font).
        build_font(kv, out, 'art.mid_font', 'mid.png')
        made.append('mid.png')
    if 'art.name_font' in kv:
        # Page names on sub pages (theme key name_font).
        build_font(kv, out, 'art.name_font', 'name.png')
        made.append('name.png')
    if 'art.title' in kv and 'art.scene' not in kv:
        build_title(kv, out)
        made.append('title.png')
    if 'art.scene' in kv:
        geo = geometry(out / 'theme.conf')
        save(scene(kv, geo, False, False), out / 'home.png')
        save(scene(kv, geo, True, False), out / 'home_sel.png')
        save(scene(kv, geo, False, True), out / 'page.png')
        made += ['home.png', 'home_sel.png', 'page.png']
    print(theme_id, ' '.join(made))


def write_bp():
    """themes/Android.bp: one module per theme into /system/etc/recovery-themes/<id>
    of the recovery image, and recovery-themes to pull them all in."""
    ids = sorted(p.name for p in THEMES.iterdir() if (p / 'theme.conf').exists())
    out = ['// Generated by tools/themes/build.py. Add recovery-themes to PRODUCT_PACKAGES.', '']
    for i in ids:
        files = sorted(f.name for f in (THEMES / i).iterdir() if f.suffix in ('.conf', '.png'))
        out += ['prebuilt_etc {', f'    name: "recovery-theme-{i}",', '    recovery: true,',
                f'    sub_dir: "recovery-themes/{i}",', '    srcs: [' + ', '.join(f'"{i}/{f}"' for f in files) + '],', '}', '']
    out += ['phony {', '    name: "recovery-themes",', '    required: [',
            *[f'        "recovery-theme-{i}",' for i in ids], '    ],', '}', '']
    (THEMES / 'Android.bp').write_text('\n'.join(out))


def build_default():
    """The default theme's display type (sub page headlines):
    res-xxhdpi/images/custom_display.png, Inter ExtraBold."""
    kv = {'art.mid_font': 'Inter:weight=205', 'art.mid_font_size': '84'}
    build_font(kv, ROOT / 'res-xxhdpi/images', 'art.mid_font', 'custom_display.png')
    print('default custom_display.png')


if __name__ == '__main__':
    if sys.argv[1:] == ['--default']:
        build_default()
        sys.exit(0)
    ids = sys.argv[1:] or sorted(p.name for p in THEMES.iterdir() if (p / 'theme.conf').exists())
    for i in ids:
        build(i)
    write_bp()
