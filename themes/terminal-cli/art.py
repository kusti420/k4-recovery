"""Terminal: a powerline zsh session. The header is a baked powerline prompt
(root > a52sxq > ~/recovery), each action is a typed command line with a
dim comment, the selected line inverts to solid phosphor. Drawn at 2x."""
from PIL import Image, ImageDraw

S = 2
CMDS = ['install', 'wipe', 'backup', 'restore', 'mount', 'files', 'advanced', 'reboot']
NOTES = ['# flash zip', '# data, cache', '# save parts', '# from backup', '# partitions',
         '# browse', '# tools, logs', '# sys, dl']


def seg(d, x, y, h, text, f, bgc, fg, last_next=None):
    """One powerline segment; returns its right edge (arrow tip)."""
    pad = 26 * S
    w = f.getlength(text) + 2 * pad
    d.rectangle([x, y, x + w, y + h], fill=bgc)
    d.text((x + pad, y + h / 2), text, font=f, fill=fg, anchor='lm')
    tip = h // 2
    d.polygon([(x + w, y), (x + w + tip, y + h / 2), (x + w, y + h)], fill=bgc)
    return x + w + tip


def scene(b, kv, geo, selected, page):
    W, H = b.W * S, b.H * S
    g, dim, chrome = b.rgb(kv['ink']), b.rgb('#2fae52'), b.rgb('#0f3a1c')
    blk = (0, 0, 0)
    img = Image.new('RGB', (W, H), blk)
    d = ImageDraw.Draw(img)
    if page:
        return img.resize((b.W, b.H), Image.LANCZOS)
    fb = b.font('JetBrains Mono:weight=205', 44 * S)
    fs = b.font('JetBrains Mono:weight=100', 30 * S)
    # Powerline prompt in the title band.
    y, h = 166 * S, 92 * S
    x = 40 * S
    x = seg(d, x, y, h, 'root', fb, g, blk)
    x = seg(d, x + 6 * S, y, h, 'a52sxq', fb, chrome, g)
    x = seg(d, x + 6 * S, y, h, '~/recovery', fb, b.rgb('#071a0d'), g)
    t = 'v9.3'
    d.text((W - 40 * S, y + h / 2), t, font=fs, fill=dim, anchor='rm')
    lf = b.font(kv['art.label_font'], int(kv['art.label_size']) * S)
    nf = b.font('JetBrains Mono:weight=100', 30 * S)
    for i, (ix, iy, iw, ih) in enumerate(geo['items']):
        ix, iy, iw, ih = ix * S, iy * S, iw * S, ih * S
        fg = blk if selected else g
        if selected:
            d.rectangle([ix, iy, ix + iw, iy + ih], fill=g)
        cy = iy + ih / 2
        d.text((ix + 24 * S, cy), '❯' if False else '>', font=lf, fill=fg if selected else dim, anchor='lm')
        d.text((ix + 90 * S, cy), CMDS[i], font=lf, fill=fg, anchor='lm')
        d.text((ix + iw - 24 * S, cy), NOTES[i], font=nf, fill=blk if selected else dim, anchor='rm')
    # Divider over the jobs tail.
    ay = (geo['activity'][1] - 22) * S
    d.line([(40 * S, ay), (W - 40 * S, ay)], fill=chrome, width=2 * S)
    # Console: the last segment of a second prompt.
    cx, cy, cw, ch = [v * S for v in geo['console']]
    d.rectangle([cx, cy, cx + cw, cy + ch], fill=chrome)
    cf = b.font('JetBrains Mono:weight=205', 46 * S)
    d.text((cx + 40 * S, cy + ch / 2), '$ tail -f console', font=cf, fill=g, anchor='lm')
    d.text((cx + cw - 40 * S, cy + ch / 2), '↵', font=b.font('DejaVu Sans', 52 * S), fill=g, anchor='rm')
    return img.resize((b.W, b.H), Image.LANCZOS)
