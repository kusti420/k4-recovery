#!/usr/bin/env python3
"""Pre-render theme assets on the PC: font atlases, title strips and scene
backdrops. Everything expensive (blur, glow, gradients, big type) is baked
here so the phone only blits. Reads themes/<id>/theme.conf (the art.* keys),
writes PNGs next to it, and the picker thumbnail (thumb.png).
Usage: tools/themes/build.py [theme_id ...] | --default | --thumbs [theme_id ...]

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
    # Host fonts make the build depend on the PC (themes still use DejaVu Sans
    # for icons); RECOVERY_THEMES_STRICT_FONTS=1 makes this an error.
    if os.environ.get('RECOVERY_THEMES_STRICT_FONTS') == '1':
        sys.exit(f'error: font {name!r} is not shipped (tools/themes/fonts)')
    print(f'warning: font {name!r} is not shipped; using the host font', file=sys.stderr)
    path = subprocess.run(['fc-match', '-f', '%{file}', spec], capture_output=True, text=True, check=True).stdout
    if not path or not Path(path).is_file():
        sys.exit(f'error: font {name!r}: fc-match found no file')
    return path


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


def _host_bin():
    global _geometry_bin
    if _geometry_bin is None:
        tmp = tempfile.TemporaryDirectory()
        atexit.register(tmp.cleanup)
        out = Path(tmp.name) / 'themes'
        subprocess.run(['g++', '-fno-rtti', '-std=c++17', '-I' + str(ROOT / 'recovery_ui/include'), str(ROOT / 'tests/custom/themes.cpp'), '-o', str(out)]
                       + subprocess.run(['pkg-config', '--cflags', '--libs', 'cairo'], capture_output=True,
                                        text=True, check=True).stdout.split(), check=True)
        _geometry_bin = out
    return _geometry_bin


THUMB_W, THUMB_H = 360, 800  # theme_picker.h kThumbW, kThumbH


def build_thumb(theme_id, dest):
    """The picker thumbnail: the theme's idle home as the engine draws it
    (host twin of the phone draw), at 1/3 scale. Rewritten only when more
    than the status bar clock changed, so rebuilds stay quiet in git."""
    with tempfile.TemporaryDirectory() as tmp:
        full = Path(tmp) / 'home.png'
        subprocess.run([str(_host_bin()), '--thumb', theme_id, str(full)], check=True, cwd=ROOT)
        img = Image.open(full).convert('RGB').resize((THUMB_W, THUMB_H), Image.Resampling.LANCZOS)
    if dest.exists():
        old = Image.open(dest).convert('RGB')
        if old.size == img.size:
            band = (0, BAND // 3, THUMB_W, THUMB_H)
            if old.crop(band).tobytes() == img.crop(band).tobytes():
                return False
    save(img, dest)
    return True


def geometry(conf_path):
    """The layout table, from the same C++ header the phone uses."""
    res = subprocess.run([str(_host_bin()), '--geometry', str(conf_path)], capture_output=True, text=True,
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
    # The engine's limits (ScreenRecoveryUI::LoadTheme): a theme past them builds
    # but falls back to the default on the phone, so stop here instead.
    if cw < 8 or size < 16:
        sys.exit(f'error: {key}: cell {cw}x{size} under the engine minimum 8x16')
    if key == 'art.big_font' and cw * 8 > 1000:
        sys.exit(f'error: {key}: cell width {cw} over 125 (8 cells must fit 1000 px)')
    atlas = Image.new('L', (cw * 96, size * 2), 0)
    d = ImageDraw.Draw(atlas)
    metrics = []  # per row: (left, advance) of the 96 glyphs, in atlas pixels
    for row, f in enumerate((reg, bold)):
        metrics.append([])
        asc, desc = f.getmetrics()
        top = row * size + (size - asc - desc) // 2
        for i in range(96):
            ch = chr(32 + i) if i < 95 else ' '
            w = f.getlength(ch)
            metrics[row].append((0, cw) if w > cw else (round((cw - w) / 2), max(1, round(w))))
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
    if key == 'art.body_font':
        # Real advance widths for proportional body text (theme key body_font):
        # <name>.metrics, two lines (regular, bold) of 96 "left advance" pairs.
        (out / (Path(name).stem + '.metrics')).write_text(
            '\n'.join(' '.join(f'{l} {a}' for l, a in row) for row in metrics) + '\n')


# ---- Title strip: big type on the theme background.
def draw_title(img, kv, x0, y0, width, align=None):
    d = ImageDraw.Draw(img)
    text = kv.get('art.title', 'Recovery')
    size = int(kv.get('art.title_size', '96'))
    f = font(kv.get('art.title_font', 'Inter'), size, kv.get('art.title_weight', 'bold') == 'bold')
    color = rgb(kv.get('art.title_color', kv.get('ink', '#ffffff')))
    align = align or kv.get('art.title_align', 'left')
    track = float(kv.get('art.title_tracking', '0'))  # px between letters, negative = tighter
    tl = lambda ff: ff.getlength(text) + track * (len(text) - 1)
    tw = tl(f)
    room = width - 2 * int(kv['art.title_x']) if 'art.title_x' in kv else width - 100
    if tw > room:
        # Never clip: a title wider than its strip shrinks to fit.
        size = int(size * room / tw)
        f = font(kv.get('art.title_font', 'Inter'), size, kv.get('art.title_weight', 'bold') == 'bold')
        tw = tl(f)
    lx = int(kv.get('art.title_x', '60'))
    x = x0 + lx if align == 'left' else x0 + (width - tw) / 2
    y = y0 + int(kv.get('art.title_y', '40'))
    if kv.get('art.title_effect') == 'glow':
        glow = Image.new('RGB', img.size, (0, 0, 0))
        ImageDraw.Draw(glow).text((x, y), text, font=f, fill=rgb(kv.get('accent')))
        glow = glow.filter(ImageFilter.GaussianBlur(10))
        img.paste(Image.composite(glow, img, glow.convert('L').point(lambda v: min(255, v * 3))), (0, 0))
        d = ImageDraw.Draw(img)
    if track:
        cx = x
        for ch in text:
            d.text((cx, y), ch, font=f, fill=color)
            cx += f.getlength(ch) + track
    else:
        d.text((x, y), text, font=f, fill=color)
    sub = kv.get('art.subtitle')
    if sub:
        fs = font(kv.get('art.subtitle_font', kv.get('art.title_font', 'Inter')), int(kv.get('art.subtitle_size', '38')))
        sw = fs.getlength(sub)
        sx = x0 + lx + 4 if align == 'left' else x0 + (width - sw) / 2
        d.text((sx, y + size * float(kv.get('art.subtitle_gap', '1.05'))), sub, font=fs, fill=rgb(kv.get('art.subtitle_color', kv.get('mute', '#888888'))))


def build_title(kv, out):
    img = Image.new('RGB', (W, 240), rgb(kv.get('bg')))
    draw_title(img, kv, 0, 0, W)
    save(img, out / 'title.png')


# ---- Scenes: full backdrops with the static menu drawn in, plus the same
# with every item selected (the phone copies the selected item's rectangle).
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

    if kind == 'crt':
        d = ImageDraw.Draw(img)
        d.rounded_rectangle([24, BAND + 6, W - 24, H - 24], 50, fill=rgb('#1c1000'))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, BAND], fill=(0, 0, 0))

    # Title: home at the layout's title box, pages right of the back arrow.
    if page:
        # page_title = name: the engine draws the headline itself.
        if kind == 'crt' and kv.get('page_title') != 'name':
            # The CRT title bar: an amber band with dark type, right of the back arrow.
            amber, dark = rgb('#ffb000'), rgb('#120a00')
            d.rectangle([140, 176, W - 64, 256], fill=amber)
            tf = font(kv.get('art.title_font', 'Noto Sans Mono'), 44, True)
            t = kv.get('art.title', 'Recovery')
            d.text((140 + (W - 64 - 140 - tf.getlength(t)) / 2, 216 - 30), t, font=tf, fill=dark)
        elif kv.get('page_title') != 'name':
            draw_title(img, kv, 150, 150, W - 150, align='left')
    elif kv.get('art.title'):
        draw_title(img, kv, 0, geo['title'][1], W)
    d = ImageDraw.Draw(img)

    if not page:
        for i, (x, y, w, h) in enumerate(geo['items']):
            sel = selected
            name = label(LABELS[i])
            if kind == 'crt':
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
    if kind == 'hud':
        ax, ay, aw, ah = act
        chamfer(d, (ax - 6, ay - 6, aw + 12, ah + 12), None, rgb('#FFC400'), 3)
        if not page:
            cx, cy, cw, ch = geo['console']
            chamfer(d, (cx, cy, cw, ch), rgb('#1b1d1f'), rgb('#FFC400'), 2)
            f = font('Noto Sans Mono', 40, True)
            d.text((cx + 40, cy + (ch - 40) / 2 - 4), 'CONSOLE >', font=f, fill=rgb('#FFC400'))
    elif not page and not geo['console_inside'] and kind in ('crt', 'brutalist', 'stack'):
        cx, cy, cw, ch = geo['console']
        f = font(kv.get('art.label_font', 'Inter'), 42, True)
        s = label('Console >')
        if kind == 'brutalist':
            # The band is the button: its box, clear of the rounded corners.
            d.rectangle([cx, cy, cx + cw - 1, cy + ch - 1], fill=(255, 255, 255))
            if cx == 0 and cw == W:
                # A full-width bar runs on to the bottom edge, following the
                # display's rounded corners (safe radius 87), so no black band is left.
                for y in range(cy + ch, H):
                    dy = y - (H - 87)
                    inset = 0 if dy < 0 else math.ceil(87 - math.sqrt(max(0, 87 * 87 - dy * dy))) + 2
                    d.line([(inset, y), (W - 1 - inset, y)], fill=(255, 255, 255))
            fb = font(kv.get('art.label_font', 'Inter'), 80, True)
            # Label on the page's 40 px left edge, centred in the touch box.
            d.text((40, cy + (ch - 80) / 2 - 14), 'CONSOLE →', font=fb, fill=(0, 0, 0))
        else:
            c = rgb('#ffb000') if kind == 'crt' else (255, 255, 255)
            fillc = {'stack': (34, 34, 34)}.get(kind)
            d.rounded_rectangle([cx, cy, cx + cw, cy + ch], 44 if kind == 'stack' else 0, fill=fillc,
                                outline=None if kind == 'stack' else c, width=3)
            d.text((cx + (cw - f.getlength(s)) / 2, cy + (ch - 42) / 2 - 6), s, font=f, fill=c)

    if kind == 'crt':
        # Scanlines and a phosphor frame over everything baked.
        d = ImageDraw.Draw(img)
        if not page:
            d.rounded_rectangle([60, geo['items'][0][1] - 40, W - 60,
                                 geo['items'][7][1] + geo['items'][7][3] + 40], 0, outline=rgb('#ffb000'), width=4)
        dark = Image.new('RGB', (W, H), (0, 0, 0))
        mask = Image.new('L', (W, H), 0)
        md = ImageDraw.Draw(mask)
        for y in range(BAND, H, 8):
            md.rectangle([0, y, W, y + 2], fill=60)
        img = Image.composite(dark, img, mask)
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, BAND - 1], fill=(0, 0, 0))
    return img


def theme_dir(theme_id):
    """A theme id names one directory directly under themes/."""
    if not theme_id or theme_id != Path(theme_id).name or theme_id.startswith('.') \
            or not (THEMES / theme_id / 'theme.conf').is_file():
        sys.exit(f'error: {theme_id!r} is not a theme under {THEMES}')
    return THEMES / theme_id


def build(theme_id):
    out = theme_dir(theme_id)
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
    if 'art.body_font' in kv:
        # Proportional body text (theme key body_font); size defaults to art.font's.
        kv.setdefault('art.body_font_size', kv.get('art.font_size', '40'))
        if 'art.font' in kv and kv['art.body_font_size'] != kv.get('art.font_size', '40'):
            sys.exit(f'error: {theme_id}: art.body_font_size must equal art.font_size (same line height)')
        build_font(kv, out, 'art.body_font', 'body.png')
        made += ['body.png', 'body.metrics']
    if 'art.name_font' in kv:
        # Page names on sub pages (theme key name_font).
        build_font(kv, out, 'art.name_font', 'name.png')
        made.append('name.png')
    if 'art.title' in kv and 'art.scene' not in kv and not (out / 'art.py').exists():
        build_title(kv, out)
        made.append('title.png')
    custom = out / 'art.py'
    if custom.exists():
        # A theme's own scene: themes/<id>/art.py defines scene(b, kv, geo,
        # selected, page) -> PIL image; b is this module (fonts, helpers).
        import importlib.util
        spec = importlib.util.spec_from_file_location('theme_art_' + theme_id.replace('-', '_'), custom)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        geo = geometry(out / 'theme.conf')
        me = sys.modules[__name__]
        for name, sel, page in (('home.png', False, False), ('home_sel.png', True, False), ('page.png', False, True)):
            img = mod.scene(me, kv, geo, sel, page)
            ImageDraw.Draw(img).rectangle([0, 0, W, BAND - 1], fill=(0, 0, 0))
            save(img, out / name)
            made.append(name)
        if hasattr(mod, 'extra'):
            # Further assets of the theme (e.g. a rain atlas): extra(b, kv, dir) -> names.
            made += mod.extra(me, kv, out)
    elif 'art.scene' in kv:
        geo = geometry(out / 'theme.conf')
        save(scene(kv, geo, False, False), out / 'home.png')
        save(scene(kv, geo, True, False), out / 'home_sel.png')
        save(scene(kv, geo, False, True), out / 'page.png')
        made += ['home.png', 'home_sel.png', 'page.png']
    # Last: the thumbnail shows the assets just built.
    if build_thumb(theme_id, out / 'thumb.png'):
        made.append('thumb.png')
    print(theme_id, ' '.join(made))


def write_bp():
    """themes/Android.bp: one module per theme into /system/etc/recovery-themes/<id>
    of the recovery image, and recovery-themes to pull them all in."""
    ids = sorted(p.name for p in THEMES.iterdir() if (p / 'theme.conf').exists())
    out = ['// Generated by tools/themes/build.py. Add recovery-themes to PRODUCT_PACKAGES.', '']
    for i in ids:
        files = sorted(f.name for f in (THEMES / i).iterdir() if f.suffix in ('.conf', '.png', '.metrics'))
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
    # Body type for rows and Activity text at the menu font's 48 px height;
    # the engine takes the advances from the glyph ink (no .metrics shipped).
    body = {'art.font': 'Inter', 'art.font_size': '48'}
    build_font(body, ROOT / 'res-xxhdpi/images', 'art.font', 'custom_body.png')
    build_thumb('default', DEFAULT_THUMB)
    print('default custom_display.png custom_body.png theme_thumb_default.png')


DEFAULT_THUMB = ROOT / 'res-xxhdpi/images/theme_thumb_default.png'


if __name__ == '__main__':
    if sys.argv[1:] == ['--default']:
        build_default()
        sys.exit(0)
    if sys.argv[1:2] == ['--thumbs']:
        # Only the picker thumbnails (after another theme's art changed).
        ids = sys.argv[2:] or ['default'] + sorted(p.name for p in THEMES.iterdir() if (p / 'theme.conf').exists())
        for i in ids:
            if i != 'default':
                theme_dir(i)
            changed = build_thumb(i, DEFAULT_THUMB if i == 'default' else THEMES / i / 'thumb.png')
            print(i, 'thumb.png' if changed else '(thumb unchanged)')
        write_bp()
        sys.exit(0)
    ids = sys.argv[1:] or sorted(p.name for p in THEMES.iterdir() if (p / 'theme.conf').exists())
    for i in ids:
        build(i)
    write_bp()
