"""Terminal: green phosphor code on a black screen with digital rain behind it.

Concept: a hacked terminal at 3 a.m. that has just typed you a message.
The header is a typed two-line wake-up call with a block cursor; each action
is a command line; the focused line glows. Behind everything, columns of
mirrored half-width katakana and digits fall, dim, and stop short of every
place the phone draws live text (Activity, page rows), so they never cost
readability. Katakana is not in the engine fonts, so the rain is baked here.
Drawn at 2x.
"""
import random

from PIL import Image, ImageDraw, ImageFilter, ImageOps

S = 2
CMDS = ['install', 'wipe', 'backup', 'restore', 'mount', 'files', 'advanced', 'reboot']
NOTES = ['// flash zip', '// data, cache', '// save parts', '// from backup', '// partitions',
         '// browse', '// tools, logs', '// sys, dl']
# Half-width katakana and digits, the rain's alphabet.
RAIN = [chr(c) for c in range(0xFF66, 0xFF9E)] + list('0123456789:=*+-<>|')
GREEN = (0, 255, 65)
PITCH = 34  # rain column pitch, 1x px


def rain_font(b, size):
    # Host CJK face (half-width katakana); any face with U+FF66.. works.
    from PIL import ImageFont
    import subprocess
    path = subprocess.run(['fc-match', '-f', '%{file}', 'Noto Sans Mono CJK JP:weight=200'],
                          capture_output=True, text=True, check=True).stdout
    f = ImageFont.truetype(path, size)
    # fc-match never fails: refuse a face without katakana instead of baking tofu.
    tofu = f.getmask('\uffff').getbbox()
    if 'CJK' not in path or f.getmask('\uff71').getbbox() in (None, tofu):
        raise SystemExit(f'terminal-cli: no half-width katakana in {path!r}; install Noto Sans CJK')
    return f


def glyph_cache(b, size):
    f = rain_font(b, size)
    out = {}
    for ch in RAIN:
        g = Image.new('L', (size, size), 0)
        ImageDraw.Draw(g).text((size / 2, size / 2), ch, font=f, fill=255, anchor='mm')
        out[ch] = ImageOps.mirror(g)  # mirrored, as on the falling screens
    return out


def rain(b, W, H, seed, density=1.0, bright=1.0, glyph=30, pitch=PITCH, xs=None):
    """Mask layer (L) of falling columns: bright head, fading tail."""
    rnd = random.Random(seed)
    size = glyph * S
    glyphs = glyph_cache(b, size)
    lay = Image.new('L', (W, H), 0)
    step = (glyph + 6) * S
    for cx in (xs if xs is not None else range(4 * S, W, pitch * S)):
        for _ in range(2):
            if rnd.random() > .62 * density:
                continue
            head = rnd.randrange(0, H + 600 * S)
            n = rnd.randrange(8, 30)
            for k in range(n):
                y = head - k * step
                if y < -step or y > H:
                    continue
                a = 1.0 if k == 0 else max(0.0, .62 * (1 - k / n))
                v = int(255 * a * bright)
                if v <= 4:
                    continue
                ch = rnd.choice(RAIN)
                lay.paste(v, (cx, y), glyphs[ch].point(lambda p, v=v: p * v // 255))
    return lay


def tint(img, lay, peak):
    """Composite the rain mask in green up to `peak` (0..255 brightness)."""
    col = Image.new('RGB', img.size, (int(peak * .25), peak, int(peak * .32)))
    img.paste(col, (0, 0), lay)


def glow_text(img, xy, text, f, fill, anchor, radius=7 * S, strength=1.0):
    W, H = img.size
    m = Image.new('L', (W, H), 0)
    ImageDraw.Draw(m).text(xy, text, font=f, fill=255, anchor=anchor)
    halo = m.filter(ImageFilter.GaussianBlur(radius)).point(lambda p: min(255, int(p * 1.6 * strength)))
    img.paste(Image.new('RGB', (W, H), GREEN), (0, 0), halo)
    ImageDraw.Draw(img).text(xy, text, font=f, fill=fill, anchor=anchor)


def glow_line(img, y, x0, x1, width):
    W, H = img.size
    m = Image.new('L', (W, H), 0)
    ImageDraw.Draw(m).rectangle([x0, y, x1, y + width], fill=255)
    img.paste(Image.new('RGB', (W, H), GREEN), (0, 0), m.filter(ImageFilter.GaussianBlur(9 * S)))
    img.paste(Image.new('RGB', (W, H), (190, 255, 205)), (0, 0), m)


def scene(b, kv, geo, selected, page):
    W, H = b.W * S, b.H * S
    blk = (0, 0, 0)
    ink, dim, ghost = b.rgb(kv['ink']), b.rgb(kv['mute']), (0, 92, 28)
    img = Image.new('RGB', (W, H), blk)
    d = ImageDraw.Draw(img)
    if page:
        # Sub pages: the rain only in the two 22 px edge gutters, where no text
        # may go, so every page (Console included) runs inside falling code.
        lay = rain(b, W, H, 11, density=3.2, glyph=18, xs=[2 * S, W - 20 * S])
        cut = Image.new('L', (W, H), 0)
        ImageDraw.Draw(cut).rectangle([22 * S, 0, W - 22 * S, H], fill=255)
        lay.paste(0, (0, 0), cut)
        tint(img, lay, 235)
        return img.resize((b.W, b.H), Image.LANCZOS)

    # Rain over the whole home, then cleared where text lives.
    lay = rain(b, W, H, 7, density=1.5)
    keep = Image.new('L', (W, H), 255)
    k = ImageDraw.Draw(keep)
    ax, ay, aw, ah = [v * S for v in geo['activity']]
    k.rectangle([ax - 10 * S, ay - 70 * S, ax + aw + 10 * S, ay + ah + 10 * S], fill=0)
    cx, cy, cw, ch = [v * S for v in geo['console']]
    k.rectangle([cx - 10 * S, cy - 10 * S, cx + cw + 10 * S, cy + ch + 10 * S], fill=0)
    lf = b.font(kv['art.label_font'], int(kv['art.label_size']) * S)
    nf = b.font('JetBrains Mono:weight=100', 30 * S)
    for i, (ix, iy, iw, ih) in enumerate(geo['items']):
        ix, iy, iw, ih = ix * S, iy * S, iw * S, ih * S
        # Clear behind the command and its note, keep the middle of the line.
        k.rectangle([ix, iy + 6 * S, ix + 110 * S + lf.getlength(CMDS[i]) + 40 * S, iy + ih - 6 * S], fill=60)
        k.rectangle([ix + iw - nf.getlength(NOTES[i]) - 60 * S, iy + 6 * S, ix + iw, iy + ih - 6 * S], fill=60)
    k.rectangle([0, 146 * S, W, 290 * S], fill=50)
    from PIL import ImageChops
    lay = ImageChops.multiply(lay, keep)
    tint(img, lay, 130)

    # Header: a typed wake-up call, the cursor parked after the last word.
    hf = b.font('JetBrains Mono:weight=100', 38 * S)
    tf = b.font('JetBrains Mono:weight=205', 54 * S)
    d.text((40 * S, 182 * S), 'wake up.', font=hf, fill=dim, anchor='lm')
    d.text((W - 40 * S, 182 * S), 'a52sxq / tty1', font=nf, fill=dim, anchor='rm')
    line = 'follow the white rabbit.'
    glow_text(img, (40 * S, 244 * S), line, tf, (214, 255, 222), 'lm', strength=.55)
    x = 40 * S + tf.getlength(line) + 14 * S
    d.rectangle([x, 220 * S, x + 28 * S, 268 * S], fill=GREEN)

    # Command lines.
    for i, (ix, iy, iw, ih) in enumerate(geo['items']):
        ix, iy, iw, ih = ix * S, iy * S, iw * S, ih * S
        my = iy + ih / 2
        if selected:
            d.rectangle([ix, iy, ix + iw, iy + ih], fill=(0, 34, 12))
            img.paste(blk, (ix, iy, ix + 6 * S, iy + ih))
            glow_line(img, iy, ix, ix + iw, 2 * S)
            glow_line(img, iy + ih - 2 * S, ix, ix + iw, 2 * S)
            glow_text(img, (ix + 90 * S, my), CMDS[i], lf, (225, 255, 232), 'lm')
            d.text((ix + 24 * S, my), '$', font=lf, fill=GREEN, anchor='lm')
            cx_ = ix + 90 * S + lf.getlength(CMDS[i]) + 12 * S
            d.rectangle([cx_, my - 26 * S, cx_ + 26 * S, my + 26 * S], fill=GREEN)
            d.text((ix + iw - 24 * S, my), NOTES[i], font=nf, fill=(150, 255, 170), anchor='rm')
        else:
            d.text((ix + 24 * S, my), '$', font=lf, fill=dim, anchor='lm')
            d.text((ix + 90 * S, my), CMDS[i], font=lf, fill=ink, anchor='lm')
            d.text((ix + iw - 24 * S, my), NOTES[i], font=nf, fill=dim, anchor='rm')

    # The live readout's header rule.
    ry = ay - 30 * S
    d.text((ax, ry), '// live', font=nf, fill=dim, anchor='lm')
    x0 = ax + nf.getlength('// live') + 20 * S
    d.line([(x0, ry), (ax + aw, ry)], fill=ghost, width=2 * S)

    # Console: an open pipe, bright frame, glyphs dripping out of it.
    d.rectangle([cx, cy, cx + cw, cy + ch], fill=(0, 22, 8), outline=(0, 150, 44), width=2 * S)
    cf = b.font('JetBrains Mono:weight=205', 46 * S)
    glow_text(img, (cx + 40 * S, cy + ch / 2), '$ tail -f console', cf, (210, 255, 220), 'lm', strength=.4)
    d.text((cx + cw - 40 * S, cy + ch / 2), '↵', font=b.font('DejaVu Sans', 52 * S), fill=GREEN, anchor='rm')
    return img.resize((b.W, b.H), Image.LANCZOS)
