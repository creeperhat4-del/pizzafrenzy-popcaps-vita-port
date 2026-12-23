#!/usr/bin/env python3
# trophy_pack.py <game archive .saf> <native/<game>/trophies.txt> <art_<game>/trophy> <title>: builds TROPHY.TRP (a PS Vita trophy
# pack) from the list and the game's own pictures (2026-12-23; the format of Bejeweled 3's trophies_vita.cpp, which a real Vita
# accepts with NoTrpDrm: bejeweled3-vita/port/PORTING_PLAYBOOK.md section 10). The output is derived from the game: never in a
# repository. The communication id is read from <out>/commid.txt (one line, e.g. NPWR93386).
# Icons: 240x240 PNG, the game's art on a piece of its main menu's tablecloth; ICON0.PNG 320x176. Run with python3 -I.
import hashlib, io, re, struct, sys
from PIL import Image, ImageFilter

saf_path, list_path, out_dir, title = sys.argv[1:5]
commid = open(out_dir + '/commid.txt').read().split()[0]

# ---- the game's archive (PopCap .saf: "FFAS", table of contents at the offset in +8)
d = open(saf_path, 'rb').read(); assert d[:4] == b'FFAS'
o = struct.unpack_from('<I', d, 8)[0] + 4 + 16; n = struct.unpack_from('<I', d, o)[0]; o += 4; files = {}
for i in range(n):
    off, size = struct.unpack_from('<II', d, o); o += 8 + 16; l = struct.unpack_from('<H', d, o)[0]; o += 2
    files[d[o:o + l - 1].decode('latin1').replace('\\', '/').lower()] = (off, size); o += l
def raw(name):
    off, size = files[name]; return d[off:off + size]
def picture(name):  # name without extension: the colour picture (.jpg) and its alpha mask (_name.png), or a .png with alpha
    name = name.lower(); base, leaf = name.rsplit('/', 1)
    if name + '.jpg' in files:
        im = Image.open(io.BytesIO(raw(name + '.jpg'))).convert('RGB').convert('RGBA'); m = base + '/_' + leaf + '.png'
        if m in files: im.putalpha(Image.open(io.BytesIO(raw(m))).convert('L').resize(im.size))
        return im
    return Image.open(io.BytesIO(raw(name + '.png'))).convert('RGBA')

cloth = picture('res/menuassets/mainmenubg').crop((200, 100, 580, 480))  # the red and white tablecloth: four squares, no plate or cutlery
def backdrop(w, h):
    b = cloth.resize((max(w, h),) * 2, Image.LANCZOS).crop((0, 0, w, h)).convert('RGBA')
    return Image.blend(b, Image.new('RGBA', (w, h), (255, 255, 255, 255)), 0.25)
def place(bg, art, box, shadow=True):
    a = art.copy(); a.thumbnail(box, Image.LANCZOS)
    if max(a.size) < min(box) * 0.7:  # small game art: scale up
        k = min(box[0] / a.size[0], box[1] / a.size[1]); a = a.resize((int(a.size[0] * k), int(a.size[1] * k)), Image.LANCZOS)
    x, y = (bg.size[0] - a.size[0]) // 2, (bg.size[1] - a.size[1]) // 2
    if shadow:
        s = Image.new('RGBA', a.size, (0, 0, 0, 0)); s.putalpha(a.getchannel('A').point(lambda v: v * 0.55)); s = s.filter(ImageFilter.GaussianBlur(5))
        bg.alpha_composite(s, (x + 5, y + 6))
    bg.alpha_composite(a, (x, y)); return bg
MIX = ['pepperoni', 'mushroom', 'olive', 'meatball', 'shrimp', 'pineapple', 'bacon', 'sausage']
def pizza(topping, count):  # the bonus round's big pizza with <count> toppings on it, in rings (topping 'mix': several kinds)
    import math
    p = picture('res/pizza/decoratepizza'); w, h = p.size; cx, cy = w / 2, h / 2
    ts = int(w * (0.20 if count <= 6 else 0.16 if count <= 15 else 0.13))
    tops = [picture('res/pizza/%stopping' % k).resize((ts, ts), Image.LANCZOS) for k in (MIX if topping == 'mix' else [topping])]
    pts = [] if count % 6 == 0 or count < 6 else [(0, 0)]
    rings = [(0.30, 6), (0.20, 9), (0.11, 15)]; left = count - len(pts); r_i = 0
    while left > 0 and r_i < 6:
        r, k = (0.31, min(left, 12)) if r_i == 0 else (0.20, min(left, 10)) if r_i == 1 else (0.10, min(left, 6)) if r_i == 2 else (0.0, 1)
        for j in range(k): a = 2 * math.pi * j / k + r_i * 0.4; pts.append((r * w * math.cos(a), r * h * math.sin(a)))
        left -= k; r_i += 1
    for i, (dx, dy) in enumerate(pts): p.alpha_composite(tops[i % len(tops)], (int(cx + dx - ts / 2), int(cy + dy - ts / 2)))
    return p
def stack(n):  # n pizzas stacked, seen from the side a little (squashed, each one higher)
    p = picture('res/pizza/decoratepizza'); w, h = p.size; flat = p.resize((w, int(h * 0.42)), Image.LANCZOS); step = int(h * 0.13)
    out = Image.new('RGBA', (w, flat.size[1] + step * (n - 1)), (0, 0, 0, 0))
    for i in range(n): out.alpha_composite(flat, (0, step * (n - 1 - i)))
    return out
def stars(n):  # n HUD stars in an arc
    import math
    st = picture('res/hud/star-full'); s0 = 130; st = st.resize((s0, s0), Image.LANCZOS); out = Image.new('RGBA', (420, 300), (0, 0, 0, 0))
    for i in range(n): a = math.pi * (0.15 + 0.7 * i / max(n - 1, 1)); out.alpha_composite(st, (int(210 - 160 * math.cos(a) - s0 / 2), int(230 - 160 * math.sin(a) - s0 / 2)))
    return out
TOPS = ['cheese', 'pepperoni', 'meatball', 'mushroom', 'olive', 'shrimp', 'pineapple', 'bacon', 'donut', 'banana', 'lobster', 'taco']
def toppings(n):  # n different toppings in a ring (the topping book's titles)
    import math
    out = Image.new('RGBA', (400, 400), (0, 0, 0, 0)); ts = 150 if n <= 6 else 105; r = 120 if n <= 6 else 140
    for i in range(n):
        t = picture('res/pizza/%stopping' % TOPS[i]).resize((ts, ts), Image.LANCZOS); a = 2 * math.pi * i / n - math.pi / 2
        out.alpha_composite(t, (int(200 + r * math.cos(a) - ts / 2), int(200 + r * math.sin(a) - ts / 2)))
    if n > 6: c = picture('res/pizza/cheesetopping').resize((150, 150), Image.LANCZOS); out.alpha_composite(c, (125, 125))
    return out
def gold(w, h):  # the platinum's backdrop: a warm golden glow over the tablecloth
    import math
    b = backdrop(w, h); g = Image.new('RGBA', (w, h)); px = g.load(); cx, cy, R = w / 2, h / 2, math.hypot(w, h) / 2
    for y in range(h):
        for x in range(w):
            k = max(0.0, 1 - math.hypot(x - cx, y - cy) / (R * 0.95)); px[x, y] = (255, int(170 + 70 * k), int(30 + 90 * k), int(255 * min(1.0, 1.25 * k ** 0.7)))
    b.alpha_composite(g); return b
def unwhite(im):  # a picture on a white page (the story's vehicles): the white that touches the border becomes transparent
    from PIL import ImageDraw
    a = im.convert('RGBA'); w, h = a.size; m = Image.new('L', (w + 2, h + 2), 0); px = a.load(); seen = m.load(); st = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for x in (0, w - 1) for y in range(h)]
    while st:
        x, y = st.pop()
        if x < 0 or y < 0 or x >= w or y >= h or seen[x + 1, y + 1]: continue
        r, g, b, _ = px[x, y]
        if min(r, g, b) < 228: continue
        seen[x + 1, y + 1] = 255; st += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    mask = m.crop((1, 1, w + 1, h + 1)).filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.GaussianBlur(1.2))
    a.putalpha(Image.eval(mask, lambda v: 255 - v)); return a.crop(a.getbbox())
def coupon(topping):  # a HUD coupon: the coupon card with a topping on it
    c = picture('res/pizza/couponred').resize((200, 200), Image.LANCZOS); t = picture('res/pizza/%stopping' % topping).resize((130, 130), Image.LANCZOS)
    c.alpha_composite(t, (35, 35)); return c
def icon(spec, w=240, h=240):
    bg = backdrop(w, h)
    if spec == 'logo': return place(bg, picture('res/menuassets/pizzafrenzylogo'), (int(w * 0.92), int(h * 0.92)))
    if spec == 'platinum':  # the game's whole pizza fully loaded, its logo across it, on gold
        bg = gold(w, h); place(bg, pizza('mix', 20), (int(w * 0.86), int(h * 0.86))); lg = picture('res/menuassets/pizzafrenzylogo'); lg.thumbnail((int(w * 0.9), int(h * 0.5)), Image.LANCZOS)
        s_ = Image.new('RGBA', lg.size, (0, 0, 0, 0)); s_.putalpha(lg.getchannel('A').point(lambda v: v * 0.6)); s_ = s_.filter(ImageFilter.GaussianBlur(4))
        y = int(h * 0.62) - lg.size[1] // 2; bg.alpha_composite(s_, ((w - lg.size[0]) // 2 + 3, y + 4)); bg.alpha_composite(lg, ((w - lg.size[0]) // 2, y)); return bg
    for kind, fn, k in (('stack:', stack, 0.86), ('stars:', stars, 0.92), ('toppings:', toppings, 0.92)):
        if spec.startswith(kind): return place(bg, fn(int(spec[len(kind):])), (int(w * k), int(h * k)))
    m = re.match(r'pizza:(\w+):(\d+)$', spec)
    if m: return place(bg, pizza(m.group(1), int(m.group(2))), (int(w * 0.9), int(h * 0.9)))
    if spec.startswith('coupon:'): return place(bg, coupon(spec[7:]), (int(w * 0.8), int(h * 0.8)))
    if spec.startswith('white:'): return place(bg, unwhite(picture(spec[6:])), (int(w * 0.94), int(h * 0.94)))
    return place(bg, picture(spec), (int(w * 0.86), int(h * 0.86)))
def png(im):
    b = io.BytesIO(); im.convert('RGB').save(b, 'PNG', optimize=True); return b.getvalue()
def esc(s): return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;').replace('"', '&quot;')

rows = [l.rstrip('\n').split('|') for l in open(list_path) if l.strip() and not l.startswith('#')]
head = '<!--Sce-Np-Trophy-Signature: ' + 'x' * 320 + '-->\n'  # (exactly 320: Sony's signature's place, NoTrpDrm lets it pass)
head += '<trophyconf version="1.1" platform="psp2" policy="large">\r\n<npcommid>%s_00</npcommid>\r\n<trophyset-version>01.00</trophyset-version>\r\n' % commid
head += '<parental-level license-area="default">0</parental-level>\r\n<title-name>%s</title-name>\r\n<title-detail>%s</title-detail>\r\n' % (esc(title), esc(title))
conf, names = head, head
rows = [r + [''] * (6 - len(r)) for r in rows]
for tid, grade, name, detail, art, hid in rows:
    attrs = 'id="%03d" hidden="%s" ttype="%s" pid="%s"' % (int(tid), 'yes' if hid == 'h' else 'no', grade, '-1' if grade == 'P' else '000')
    conf += '<trophy %s></trophy>\r\n' % attrs
    names += '<trophy %s><name>%s</name><detail>%s</detail></trophy>\r\n' % (attrs, esc(name), esc(detail))
conf += '</trophyconf>\r\n'; names += '</trophyconf>\r\n'
out = [('TROPCONF.SFM', conf.encode()), ('TROP.SFM', names.encode()), ('ICON0.PNG', png(icon('logo', 320, 176)))]
sheet = Image.new('RGB', (8 * 240, ((len(rows) + 7) // 8) * 240))
for i, (tid, grade, name, detail, art, hid) in enumerate(rows):
    im = icon(art); out.append(('TROP%03d.PNG' % int(tid), png(im))); sheet.paste(im.convert('RGB'), ((i % 8) * 240, (i // 8) * 240))
sheet.save(out_dir + '/icons_preview.png')

# ---- TROPHY.TRP (big-endian): header 0x40 {DC A2 4D 00, version 2, u64 size, u32 count, u32 0x40, u32 dev flag 0, sha1 at 0x1C
# over the whole file with that field zeroed}, entries of 0x40 {name[32], u64 offset, u64 size}, files 16-byte aligned
off = (0x40 + len(out) * 0x40 + 15) & ~15; offs = []
for nm, b in out: offs.append(off); off = (off + len(b) + 15) & ~15
trp = bytearray(off); trp[0:4] = b'\xdc\xa2\x4d\x00'; struct.pack_into('>IQIII', trp, 4, 2, off, len(out), 0x40, 0)
for i, (nm, b) in enumerate(out):
    e = 0x40 + i * 0x40; trp[e:e + len(nm)] = nm.encode(); struct.pack_into('>QQ', trp, e + 0x20, offs[i], len(b)); trp[offs[i]:offs[i] + len(b)] = b
trp[0x1c:0x30] = hashlib.sha1(bytes(trp)).digest()
open(out_dir + '/TROPHY.TRP', 'wb').write(trp)
print('TROPHY.TRP: %d trophies, %d bytes (%s); preview %s/icons_preview.png' % (len(rows), len(trp), commid, out_dir))
