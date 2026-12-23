#!/usr/bin/env python3
"""LiveArea art for Pizza Frenzy, composed from the game's own pictures (no image generator, nothing drawn by hand).

Source: PizzaFrenzy.saf of the player's or packager's own copy of the game (read only).
  res/menuassets/levelsummarybkg   the pizzeria kitchen (the scene)
  res/menuassets/pizzafrenzylogo   the title logo
  res/menuassets/lorenzoportrait   the chef
  res/pizza/decoratepizza + toppings   a pizza, as the game builds them
  res/fonts/titlefont              the game's title font (PopCap fontboy: colour JPEG + alpha PNG + glyph table)
Outputs (one folder, as CMakeLists.txt's ART wants; the VPK puts them where the Bejeweled 3 port has them):
  icon0.png 128x128, pic0.png 960x544, bg.png 840x500 (LiveArea background),
  startup.png 280x158 (the part of bg.png under the gate: no seam), template.xml
  shader_bg.png 960x544 and shader_pizza.png (RGBA): the first launch's shader screen (host_vita.c ss_*), like Bejeweled 3's: the
  kitchen dimmed with the logo; the pizza alone, which the Vita shows dark and fills with light from the bottom as the shaders compile
Gate (style a1): 280x158 at (280, 139) of the background.
The output is derived from the game: it goes into the VPK only, never into a repository.

usage: livearea_pizza.py PizzaFrenzy.saf OUT_FOLDER --credit "Ported by NAME"
"""
import argparse, io, os, re, struct, sys
from PIL import Image, ImageFilter, ImageEnhance

GATE = (280, 139, 280, 158)


def saf_open(path):
    d = open(path, 'rb').read()
    if d[:4] != b'FFAS':
        sys.exit('not a Pizza Frenzy archive: ' + path)
    toc = struct.unpack_from('<I', d, 8)[0]; t = d[toc:]; cnt = struct.unpack_from('<I', t, 20)[0]; o = 24; ent = {}
    for _ in range(cnt):
        off, size = struct.unpack_from('<II', t, o); o += 24; nl = struct.unpack_from('<H', t, o)[0]; o += 2
        ent[t[o:o + nl].split(b'\0')[0].decode('latin1').lower()] = (off, size); o += nl
    return d, ent


def entry(saf, name):
    d, ent = saf; off, size = ent[name.lower()]; return d[off:off + size]


def picture(saf, base):
    """res/x/name -> RGBA (name.jpg colour, _name.png alpha when the game has one)"""
    im = Image.open(io.BytesIO(entry(saf, base + '.jpg'))).convert('RGBA')
    folder, nm = base.rsplit('/', 1); a = folder + '/_' + nm + '.png'
    if a.lower() in saf[1]:
        im.putalpha(Image.open(io.BytesIO(entry(saf, a))).convert('L'))
    return im


class Font:
    """a PopCap fontboy font: glyphs in rows of height + 2, each b + 2 wide with its pixels 1 in; overlaps drawn around"""
    def __init__(self, saf, base):
        x = entry(saf, base + '.xml').decode('latin1'); head = x[:x.index('>')]
        g = lambda k: int(re.search(k + r'="(-?\d+)"', head).group(1))
        self.h, self.asc, self.space = g('height'), g('ascent'), g('spaceWidth'); self.lo, self.ro = g('leftOverlap'), g('rightOverlap')
        self.img = picture(saf, base.replace('/fonts/', '/fonts/'))
        self.gl = {}; row = -1; cx = 0
        for m in re.finditer(r'<!-- row|<glyph char="(\d+)" a="(-?\d+)" b="(\d+)" c="(-?\d+)"', x):
            if m.group(0) == '<!-- row': row += 1; cx = 0; continue
            ch, a, b, c = map(int, m.groups())
            self.gl[chr(ch)] = (cx + 1, row * (self.h + 2) + 1, b, a, c); cx += b + 2

    def adv(self, ch):
        if ch not in self.gl: return self.space
        _, _, b, a, c = self.gl[ch]; return a + b + c - self.lo - self.ro

    def render(self, text, scale):
        w = sum(self.adv(ch) for ch in text) + self.lo + self.ro
        out = Image.new('RGBA', (w, self.h), (0, 0, 0, 0)); pen = 0
        for ch in text:
            if ch in self.gl and self.gl[ch][2] > 0:
                gx, gy, b, a, c = self.gl[ch]
                out.alpha_composite(self.img.crop((gx, gy, gx + b, gy + self.h)), (pen + a, 0))
            pen += self.adv(ch)
        return out.resize((max(1, round(out.width * scale)), max(1, round(out.height * scale))), Image.LANCZOS)


def scaled(im, f):
    return im.resize((max(1, round(im.width * f)), max(1, round(im.height * f))), Image.LANCZOS)


def shadow(im, r=6, alpha=150, off=(4, 6)):
    """a soft drop shadow under im, returned on a canvas with margin (same size + 2 * (r * 3))"""
    m = r * 3; c = Image.new('RGBA', (im.width + 2 * m, im.height + 2 * m), (0, 0, 0, 0))
    sh = Image.new('RGBA', im.size, (0, 0, 0, alpha)); sh.putalpha(im.getchannel('A').point(lambda v: v * alpha // 255))
    c.alpha_composite(sh, (m + off[0], m + off[1])); c = c.filter(ImageFilter.GaussianBlur(r)); c.alpha_composite(im, (m, m)); return c, m


def put(dst, im, cx, cy, sh=True):
    if sh:
        c, m = shadow(im); dst.alpha_composite(c, (round(cx - im.width / 2) - m, round(cy - im.height / 2) - m))
    else:
        dst.alpha_composite(im, (round(cx - im.width / 2), round(cy - im.height / 2)))


def pizza(saf):
    """the game's pizza base with toppings (the game's own topping pictures, at the base's scale)"""
    base = picture(saf, 'res/pizza/decoratepizza'); p = base.copy(); W, H = p.size; cx, cy = W / 2, H / 2
    tops = {k: picture(saf, 'res/pizza/' + k + 'topping') for k in ('pepperoni', 'mushroom', 'olive')}
    spots = [(-0.55, -0.42, 'pepperoni'), (0.05, -0.58, 'mushroom'), (0.55, -0.35, 'pepperoni'), (-0.62, 0.12, 'olive'),
             (-0.15, -0.08, 'pepperoni'), (0.32, 0.05, 'olive'), (0.62, 0.32, 'mushroom'), (-0.38, 0.52, 'mushroom'),
             (0.12, 0.55, 'pepperoni'), (-0.02, 0.22, 'olive')]
    for dx, dy, k in spots:
        t = tops[k]; p.alpha_composite(t, (round(cx + dx * W * 0.36 - t.width / 2), round(cy + dy * H * 0.36 - t.height / 2)))
    return p


def scene(saf, W, H):
    bg = picture(saf, 'res/menuassets/levelsummarybkg').convert('RGB'); f = max(W / bg.width, H / bg.height)
    bg = scaled(bg, f); top = round((bg.height - H) * 0.75); bg = bg.crop((round((bg.width - W) / 2), top, round((bg.width - W) / 2) + W, top + H))
    bg = ImageEnhance.Brightness(bg).enhance(0.92).convert('RGBA')
    v = Image.new('L', (W, H), 0); vp = v.load()  # a light vignette: the logo and the words stand out
    for y in range(H):
        for x in range(0, W, 1):
            dx, dy = (x - W / 2) / (W / 2), (y - H / 2) / (H / 2); vp[x, y] = int(min(1.0, max(0.0, (dx * dx + dy * dy - 0.45) / 1.2)) * 110)
    dark = Image.new('RGBA', (W, H), (20, 8, 0, 255)); dark.putalpha(v); bg.alpha_composite(dark); return bg


def compose(saf, W, H, credit, font):
    k = W / 840.0; im = scene(saf, W, H)
    gx, gy, gw, gh = (v * k for v in GATE)
    pz = scaled(pizza(saf), 168 * k / 376); cx, cy = gx + gw / 2, gy + gh / 2 + 2 * k
    gl = Image.new('RGBA', (round(pz.width * 1.7), round(pz.height * 1.7)), (0, 0, 0, 0)); gm = Image.new('L', gl.size, 0)  # a warm glow behind it
    from PIL import ImageDraw; ImageDraw.Draw(gm).ellipse((gl.width * 0.2, gl.height * 0.2, gl.width * 0.8, gl.height * 0.8), fill=200)
    gm = gm.filter(ImageFilter.GaussianBlur(pz.width * 0.16)); glc = Image.new('RGBA', gl.size, (255, 236, 170, 255)); glc.putalpha(gm)
    im.alpha_composite(glc, (round(cx - gl.width / 2), round(cy - gl.height / 2)))
    put(im, pz, cx, cy)       # in the gate, like Bejeweled 3's gem
    put(im, scaled(picture(saf, 'res/menuassets/pizzafrenzylogo'), 1.02 * k), W / 2, gy + gh + 80 * k)
    put(im, scaled(picture(saf, 'res/menuassets/lorenzoportrait'), 0.62 * k), 70 * k, H - 82 * k)
    if credit:
        t = font.render(credit, 0.36 * k); put(im, t, W - 16 * k - t.width / 2, H - 22 * k)
    return im


SS_PIZZA = 270  # the shader screen's pizza: this wide, centred at (480, 302) (host_vita.c SS_PX / SS_PY)


def shader_art(saf):
    im = scene(saf, 960, 544); im = ImageEnhance.Brightness(im).enhance(0.62)  # dimmed, as Bejeweled 3's sky (190 / 256)
    put(im, picture(saf, 'res/menuassets/pizzafrenzylogo'), 480, 92)
    pz = scaled(pizza(saf), SS_PIZZA / 376); return im, pz


def icon(saf):
    s = 128; im = picture(saf, 'res/menuassets/mainmenubg').convert('RGBA')  # the red and white tablecloth
    im = im.crop((150, 300, 150 + 300, 300 + 300)).resize((s, s), Image.LANCZOS)
    put(im, scaled(pizza(saf), 108 / 376), s / 2, s / 2 - 8)
    lg = picture(saf, 'res/menuassets/pizzafrenzylogo'); put(im, scaled(lg, 112 / lg.width), s / 2, s - 26)
    return im


def save(im, path):
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    im.convert('RGB').quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG).save(path, optimize=True)


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('saf'); ap.add_argument('out'); ap.add_argument('--credit', default='')
    a = ap.parse_args(); saf = saf_open(a.saf); font = Font(saf, 'res/fonts/titlefont')
    bg = compose(saf, 840, 500, a.credit, font); save(bg, os.path.join(a.out, 'bg.png'))
    x, y, w, h = GATE; save(bg.crop((x, y, x + w, y + h)), os.path.join(a.out, 'startup.png'))
    save(compose(saf, 960, 544, a.credit, font), os.path.join(a.out, 'pic0.png'))
    save(icon(saf), os.path.join(a.out, 'icon0.png'))
    sb, sp = shader_art(saf); save(sb, os.path.join(a.out, 'shader_bg.png')); sp.save(os.path.join(a.out, 'shader_pizza.png'), optimize=True)
    open(os.path.join(a.out, 'template.xml'), 'w').write(
        '<?xml version="1.0" encoding="utf-8"?>\n\n<livearea style="a1" format-ver="01.00" content-rev="1">\n\t<livearea-background>\n'
        '\t\t<image>bg.png</image>\n\t</livearea-background>\n\n\t<gate>\n\t\t<startup-image>startup.png</startup-image>\n\t</gate>\n</livearea>\n')
    print('LiveArea art written to', a.out)


if __name__ == '__main__':
    main()
