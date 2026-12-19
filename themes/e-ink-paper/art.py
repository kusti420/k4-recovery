"""Paper: a printed table of contents. Serif title, a heavy rule, eight rows
with an empty tick box and a page number, hairlines between them, then the
activity as plain prose under a rule and a solid black console bar."""


def scene(b, kv, geo, selected, page):
    from PIL import Image, ImageDraw
    bg, ink, mute = b.rgb(kv['bg']), b.rgb(kv['ink']), b.rgb(kv['mute'])
    hair = (190, 188, 178)
    img = Image.new('RGB', (b.W, b.H), bg)
    d = ImageDraw.Draw(img)
    tf, sf = b.font('Noto Serif', 112, True), b.font('Noto Serif', 40)
    sub = 'Galaxy A52s 5G — a52sxq'
    if page:
        d.text((176, 196), 'Recovery', font=b.font('Noto Serif', 80, True), fill=ink)
        d.text((178, 306), sub, font=b.font('Noto Serif', 34), fill=mute)
        d.rectangle([60, 386, 1020, 389], fill=ink)
        return img
    d.text((60, 176), 'Recovery', font=tf, fill=ink)
    d.text((62, 318), sub, font=sf, fill=mute)
    d.rectangle([60, 382, 1020, 385], fill=ink)
    lf, pf = b.font('Noto Serif', 58), b.font('Noto Serif', 34)
    for i, (x, y, w, h) in enumerate(geo['items']):
        cy = y + h // 2
        if selected:
            d.rectangle([x, y, x + w - 1, y + h - 1], fill=b.rgb(kv['sel']))
        box = [x + 6, cy - 30, x + 66, cy + 30]
        if selected:
            d.rectangle(box, fill=ink)
            d.line([x + 18, cy, x + 32, cy + 15, x + 55, cy - 16], fill=bg, width=7)
        else:
            d.rectangle(box, outline=ink, width=4)
        d.text((x + 110, cy - 42), b.LABELS[i], font=lf, fill=ink)
        pn = 'p.%d' % (i + 1)
        d.text((x + w - 8 - pf.getlength(pn), cy - 20), pn, font=pf, fill=mute)
        d.line([x, y + h + 4, x + w, y + h + 4], fill=hair, width=2)
    ax, ay, aw, ah = geo['activity']
    d.rectangle([60, ay - 3, 1020, ay - 1], fill=ink)
    cx, cy, cw, ch = geo['console']
    d.rectangle([cx, cy, cx + cw - 1, cy + ch - 1], fill=ink)
    cf = b.font('Noto Serif', 52)
    s = 'Open console'
    d.text((cx + (cw - cf.getlength(s)) / 2, cy + ch / 2 - 38), s, font=cf, fill=bg)
    return img
