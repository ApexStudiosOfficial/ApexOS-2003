#!/usr/bin/env python3
"""mkpintables.py - Apex Pinball Tables: five new tables for 3D Pinball's engine.

    mkpintables.py <Space Cadet PINBALL.DAT> <out folder> [table...]

Each table keeps Space Cadet's layout - its walls, ramps, flippers, bumpers and depth maps, which the
engine's physics and drawing are built on - and gets everything you see and hear new: the playfield art,
every light, flipper, bumper and target, the ball, the score digits, the panel beside the table, its own
colours (a palette of its own), its own sounds and its own music. All of it is drawn and made here:

  - the playfield is painted from the table's depth map (so walls, lanes, ramps and holes stand out where
    the ball meets them), in the table's colours, with its own artwork warped into the table's perspective;
  - each light, flipper and bumper is drawn from its shape alone (which pixels it covers, and its depth
    map for shading), lit or unlit;
  - the sounds are synthesized, one for each sound the engine plays, lasting about as long as the sound it
    replaces; the music is a MIDI song written here.

  GRID      Grid Runner                    light cycles on an endless neon grid
  AERO      The Future We Were Promised    glossy bubbles, blue skies and green hills
  GUARD     The Apex Guard                 the heroes of the Multiverse (art: assets/pintables)
  PIXEL     Pixel Quest                    an 8-bit adventure: coins, blocks and a hero
  XMAS      Christmas Eve Express          snow, lights and presents on the night before Christmas

Writes <out>/<ID>/PINBALL.DAT, PINBALL.MID, SOUND*.WAV and PREVIEW.JPG (and a 600 x 416 picture of the
whole screen, SCREEN.PNG, for the launcher's preview).
"""
import os, sys, struct, math, random, io, wave
import numpy as np
import cv2
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# ======================================================================== the DAT file
FS = [2, -1, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0]


def load(path):
    d = open(path, 'rb').read()
    sig, app, desc, fsz, ngr, body, unk = struct.unpack_from('<21s50s100sIHIH', d, 0)
    p = 183 + unk
    groups = []
    for g in range(ngr):
        n = d[p]; p += 1
        ents = []
        for e in range(n):
            t = d[p]; p += 1
            sz = FS[t] if FS[t] >= 0 else struct.unpack_from('<I', d, p)[0]
            if FS[t] < 0: p += 4
            ents.append([t, d[p:p + sz]]); p += sz
        groups.append(ents)
    return dict(app=app, desc=desc, unk=d[183:183 + unk], groups=groups, sig=sig)


def save(D, path):
    body = bytearray()
    for ents in D['groups']:
        body.append(len(ents))
        for t, b in ents:
            body.append(t)
            if FS[t] < 0: body += struct.pack('<I', len(b))
            body += b
    unk = D['unk']
    hdr = struct.pack('<21s50s100sIHIH', D['sig'], D['app'], D['desc'], 183 + len(unk) + len(body), len(D['groups']), len(body), len(unk))
    open(path, 'wb').write(hdr + unk + body)


def gname(ents):
    for t, b in ents:
        if t == 3: return b.split(b'\0')[0].decode('latin1')
    return ''


def gvalue(ents):
    for t, b in ents:
        if t == 0: return struct.unpack('<h', b)[0]
    return None


class Bmp:
    """an 8-bit bitmap entry: rows are stored bottom up, each 'stride' bytes"""
    def __init__(self, g, e, b):
        self.g, self.e = g, e
        self.res, self.w, self.h, self.x, self.y, self.size, self.flags = struct.unpack_from('<BhhhhiB', b, 0)
        self.head = b[:14]
        self.stride = self.size // self.h if self.h else 0
        a = np.frombuffer(b[14:14 + self.stride * self.h], np.uint8).reshape(self.h, self.stride)
        self.idx = a[::-1, :self.w].copy()                 # top down

    def pack(self, idx):
        a = np.zeros((self.h, self.stride), np.uint8)
        a[:, :self.w] = idx
        return self.head + a[::-1].tobytes()


def zmap_of(b):
    w, h, st = struct.unpack_from('<hhh', b, 0)
    z = np.frombuffer(b[14:14 + st * h * 2], '<u2').reshape(h, st)[::-1, :w]
    return z.astype(np.float32)


# ======================================================================== the Space Cadet table's shapes
class Layout:
    def __init__(self, path):
        self.D = D = load(path)
        G = D['groups']
        self.tg = next(i for i, g in enumerate(G) if gname(g) == 'table')
        for e, (t, b) in enumerate(G[self.tg]):
            if t == 1: self.table = Bmp(self.tg, e, b)
            if t == 12: z = zmap_of(b)
        self.W, self.H, self.TX, self.TY = self.table.w, self.table.h, self.table.x, self.table.y
        self.mask = z < 65535
        # the depth map, less the slope of the playfield: what's left is how high each thing stands
        base = np.zeros(self.H)
        for y in range(self.H):
            r = z[y][self.mask[y]]
            base[y] = np.median(r) if len(r) else 0
        base = np.convolve(np.pad(base, 15, mode='edge'), np.ones(31) / 31, 'valid')
        res = z - base[:, None]
        res[~self.mask] = 0
        self.hgt = np.clip(-res / 4000.0, -1.6, 1.6).astype(np.float32)
        bg = next(i for i, g in enumerate(G) if gname(g) == 'background')
        for e, (t, b) in enumerate(G[bg]):
            if t == 1: self.panel = Bmp(bg, e, b)
            if t == 5: self.pal_at = (bg, e)
        # every other picture: the parts, each frame of them, and what they belong to
        self.parts, self.fonts, self.balls = [], [], []
        parent, frame = '', 0
        for gi, g in enumerate(G):
            n, v = gname(g), gvalue(g)
            if n: parent, frame = n, 0
            elif v == 201 or (v is None and parent == 'font1'): frame += 1
            else: parent, frame = '', 0
            if gi in (self.tg, bg): continue
            for e, (t, b) in enumerate(g):
                if t != 1: continue
                bm = Bmp(gi, e, b)
                bm.parent, bm.frame = parent, frame
                bm.shape = bm.idx != 0
                bm.z = None
                for t2, b2 in g:
                    if t2 == 12:
                        zz = zmap_of(b2)
                        if zz.shape == bm.idx.shape: bm.z = zz
                if parent == 'font1': self.fonts.append(bm)
                elif parent == 'ball': self.balls.append(bm)
                else: self.parts.append(bm)
        # the playfield's corners, for warping flat artwork onto it
        self.quad = np.float32([[72, 0], [293, 0], [363, 425], [2, 425]])

    def flat_to_table(self, flat, border=0):
        """warp a flat picture of the playfield (any size, portrait) onto the table's perspective"""
        h, w = flat.shape[:2]
        M = cv2.getPerspectiveTransform(np.float32([[0, 0], [w, 0], [w, h], [0, h]]), self.quad)
        return cv2.warpPerspective(flat, M, (self.W, self.H), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT, borderValue=border)


# ======================================================================== drawing helpers
def font(names, size):
    for n in names:
        for d in ('/usr/share/fonts/truetype', '/usr/share/fonts/opentype', '/usr/share/fonts'):
            for root, _, files in os.walk(d):
                for f in files:
                    if f.lower().startswith(n.lower()) and f.lower().endswith(('.ttf', '.otf')):
                        try: return ImageFont.truetype(os.path.join(root, f), size)
                        except Exception: pass
    return ImageFont.load_default()


BOLD = ['Anton-Regular', 'ArchivoBlack', 'Montserrat-Black', 'Poppins-Bold', 'DejaVuSans-Bold']
ROUND = ['Poppins-SemiBold', 'Poppins-Bold', 'Montserrat-Bold', 'DejaVuSans-Bold']
PLAIN = ['Poppins-Medium', 'Montserrat-Medium', 'DejaVuSans']


def F(a):
    return np.asarray(a, np.float32) / 255.0


def lerp(a, b, t):
    return a + (b - a) * t


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def normals(h, k):
    gx = cv2.Sobel(h, cv2.CV_32F, 1, 0, ksize=3) * k
    gy = cv2.Sobel(h, cv2.CV_32F, 0, 1, ksize=3) * k
    n = np.dstack([-gx, -gy, np.ones_like(h)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    L = np.float32([-0.45, -0.6, 0.66]); L /= np.linalg.norm(L)
    lam = np.clip((n * L).sum(2), 0, 1)
    spec = np.clip(n[:, :, 2] * 0 + (n * (L + np.float32([0, 0, 1])) / np.linalg.norm(L + np.float32([0, 0, 1]))).sum(2), 0, 1) ** 24
    return lam, spec


def text_img(s, fnt, fill, stroke=0, stroke_fill=(0, 0, 0), glow=None, glow_r=6):
    """text as an RGBA picture, with an outline and a glow if asked"""
    l, t, r, b = fnt.getbbox(s, stroke_width=stroke)
    pad = glow_r * 3 if glow else 2
    im = Image.new('RGBA', (r - l + pad * 2, b - t + pad * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((pad - l, pad - t), s, font=fnt, fill=fill, stroke_width=stroke, stroke_fill=stroke_fill)
    if glow:
        g = Image.new('RGBA', im.size, glow + (0,))
        a = im.split()[3].filter(ImageFilter.GaussianBlur(glow_r))
        a = a.point(lambda v: min(255, v * 2))
        g.putalpha(a)
        g.alpha_composite(im)
        im = g
    return im


def paste(dst, im, cx, cy):
    dst.alpha_composite(im, (int(cx - im.width / 2), int(cy - im.height / 2)))


def radial(w, h, cx, cy, r):
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    return np.clip(1 - np.hypot(x - cx, y - cy) / r, 0, 1)


def star(cx, cy, r, k=5, inner=0.45, rot=-90):
    return [(cx + r * (1 if i % 2 == 0 else inner) * math.cos(math.radians(rot + i * 180 / k)),
             cy + r * (1 if i % 2 == 0 else inner) * math.sin(math.radians(rot + i * 180 / k))) for i in range(k * 2)]


# ======================================================================== the themes
TITLE_Y = 0.735                     # where each table's name goes on the flat playfield (between the circle and the flippers)

class Theme:
    ID = TITLE = ''
    back = (8, 8, 16)               # outside the table
    wall = (90, 90, 110)            # raised: walls, ramps, rails
    wall2 = None                    # second wall colour (a gradient along the table)
    edge = (20, 20, 30)             # outlines
    edge_glow = 0.0                 # how much the outlines glow
    hole = (5, 5, 8)
    lights = [(255, 220, 80)]       # lit colours
    flipper = (230, 230, 230)
    flipper2 = (200, 40, 40)
    bumper = (200, 60, 60)
    bumper_cap = (255, 230, 120)
    target = (250, 200, 40)
    metal = (190, 194, 204)
    ball = (205, 210, 220)
    digit = (255, 200, 40)
    seed = 1

    def field(self, L):
        """the playfield, in table space: an RGB float picture"""
        return np.zeros((L.H, L.W, 3), np.float32) + F((40, 40, 60))

    def decorate(self, L, img):
        """things drawn over the finished table (in table space), if any"""
        return img

    def panel(self, w, h):
        return Image.new('RGB', (w, h), (30, 30, 40))

    def light_color(self, n):
        return self.lights[n % len(self.lights)]

    def wall_texture(self, L, base):
        return base


def light_number(name):
    d = ''.join(c for c in name if c.isdigit())
    return int(d) if d else 0


# ------------------------------------------------------------------------ Grid Runner
class Grid(Theme):
    ID, TITLE = 'GRID', 'Grid Runner'
    back = (0, 0, 0)
    wall = (14, 22, 40); wall2 = (10, 14, 30)
    edge = (60, 230, 255); edge_glow = 0.9
    hole = (0, 0, 0)
    lights = [(60, 230, 255), (255, 140, 30), (90, 255, 220), (255, 90, 40), (140, 200, 255)]
    flipper = (20, 30, 50); flipper2 = (60, 230, 255)
    bumper = (18, 26, 44); bumper_cap = (255, 140, 30)
    target = (255, 140, 30)
    metal = (70, 90, 120)
    ball = (200, 240, 255)
    digit = (60, 230, 255)

    def field(self, L):
        W, H = 360, 640
        im = Image.new('RGB', (W, H), (2, 6, 18))
        d = ImageDraw.Draw(im)
        for y in range(H):
            t = y / H
            d.line([(0, y), (W, y)], (int(2 + 6 * t), int(6 + 14 * t), int(18 + 30 * t)))
        for x in range(0, W + 1, 30): d.line([(x, 0), (x, H)], (20, 90, 130), 1)
        for y in range(0, H + 1, 30): d.line([(0, y), (W, y)], (20, 90, 130), 1)
        for x in range(0, W + 1, 90): d.line([(x, 0), (x, H)], (50, 170, 220), 2)
        for y in range(0, H + 1, 90): d.line([(0, y), (W, y)], (50, 170, 220), 2)
        # light-cycle trails, turning at right angles
        rng = random.Random(4)
        for col in ((60, 230, 255), (255, 140, 30), (60, 230, 255), (255, 140, 30)):
            x, y = rng.choice(range(30, W, 30)), rng.choice(range(60, H, 30))
            pts = [(x, y)]
            for k in range(7):
                if k % 2: x = max(0, min(W, x + rng.choice((-1, 1)) * rng.randint(2, 6) * 30))
                else: y = max(0, min(H, y + rng.choice((-1, 1)) * rng.randint(2, 6) * 30))
                pts.append((x, y))
            d.line(pts, col, 3)
        # the ring in the middle and the name
        cx, cy = W // 2, int(H * 0.5)
        for r, c, w2 in ((120, (60, 230, 255), 3), (100, (255, 140, 30), 2), (60, (60, 230, 255), 2)):
            d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=c, width=w2)
        im = im.filter(ImageFilter.GaussianBlur(0.6))
        rgba = im.convert('RGBA')
        t = text_img('GRID RUNNER', font(BOLD, 34), (220, 250, 255), glow=(60, 200, 255), glow_r=5)
        paste(rgba, t, cx, int(H * TITLE_Y))
        glow = cv2.GaussianBlur(np.asarray(rgba.convert('RGB'), np.float32), (0, 0), 6)
        flat = np.clip(np.asarray(rgba.convert('RGB'), np.float32) + glow * 0.5, 0, 255).astype(np.uint8)
        return L.flat_to_table(flat).astype(np.float32) / 255

    def panel(self, w, h):
        im = Image.new('RGB', (w, h), (0, 0, 0))
        d = ImageDraw.Draw(im)
        hz = 120
        for y in range(hz):
            t = y / hz
            d.line([(0, y), (w, y)], (int(4 + 20 * t), int(4 + 30 * t), int(20 + 60 * t)))
        for y in range(hz, h):
            d.line([(0, y), (w, y)], (2, 4, 12))
        for k in range(-12, 13):            # the grid running to the horizon
            d.line([(w / 2 + k * 6, hz), (w / 2 + k * 60, 175)], (40, 180, 230), 1)
        yy = hz
        for k in range(8):
            yy += 2 + k * 2
            if yy > 175: break
            d.line([(0, yy), (w, yy)], (40, 180, 230), 1)
        d.line([(0, hz), (w, hz)], (120, 240, 255), 2)
        d.line([(10, 165), (70, 165), (70, 140), (140, 140)], (255, 140, 30), 3)
        d.line([(200, 158), (150, 158), (150, 132)], (60, 230, 255), 3)
        rgba = im.convert('RGBA')
        paste(rgba, text_img('GRID', font(BOLD, 46), (230, 250, 255), glow=(60, 220, 255), glow_r=5), w / 2, 40)
        paste(rgba, text_img('RUNNER', font(BOLD, 34), (255, 220, 180), glow=(255, 130, 30), glow_r=5), w / 2, 84)
        return rgba.convert('RGB')


# ------------------------------------------------------------------------ The Future We Were Promised
class Aero(Theme):
    ID, TITLE = 'AERO', 'The Future We Were Promised'
    back = (20, 60, 120)
    wall = (150, 225, 250); wall2 = (90, 190, 240)
    edge = (20, 70, 130); edge_glow = 0.0
    hole = (10, 40, 70)
    lights = [(120, 230, 60), (60, 200, 255), (180, 255, 120), (40, 170, 240), (255, 255, 255)]
    flipper = (250, 252, 255); flipper2 = (60, 190, 250)
    bumper = (60, 180, 240); bumper_cap = (200, 255, 150)
    target = (120, 220, 60)
    metal = (210, 225, 240)
    ball = (60, 110, 210)
    digit = (150, 240, 120)

    def field(self, L):
        W, H = 360, 640
        im = Image.new('RGB', (W, H))
        d = ImageDraw.Draw(im)
        for y in range(H):
            t = y / H
            c = lerp(np.float32((30, 100, 200)), np.float32((150, 215, 250)), min(1, t * 1.4))
            d.line([(0, y), (W, y)], tuple(int(v) for v in c))
        # the sun's glow, green hills, a lake
        rgba = im.convert('RGBA')
        sun = radial(W, H, W * 0.7, H * 0.18, 220)
        arr = np.asarray(rgba).astype(np.float32)
        arr[:, :, :3] += (sun[:, :, None] ** 2) * 120
        rgba = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
        d = ImageDraw.Draw(rgba)
        for off, col in ((0, (110, 200, 60)), (40, (70, 170, 50))):
            pts = [(x, H * 0.78 + off - 30 * math.sin(x / 70.0 + off)) for x in range(0, W + 10, 10)]
            d.polygon(pts + [(W, H), (0, H)], fill=col)
        d.ellipse((60, H * 0.86, 300, H * 0.97), fill=(80, 190, 240))
        d.ellipse((90, H * 0.875, 200, H * 0.91), fill=(200, 240, 255))
        # glossy bubbles
        rng = random.Random(9)
        for i in range(26):
            r = rng.randint(10, 38); x = rng.randint(0, W); y = rng.randint(20, int(H * 0.75))
            b = Image.new('RGBA', (r * 2 + 4, r * 2 + 4), (0, 0, 0, 0))
            bd = ImageDraw.Draw(b)
            bd.ellipse((2, 2, r * 2 + 2, r * 2 + 2), fill=(255, 255, 255, 50), outline=(255, 255, 255, 170), width=2)
            bd.ellipse((r * 0.5, r * 0.35, r * 1.2, r * 0.8), fill=(255, 255, 255, 190))
            rgba.alpha_composite(b, (x - r, y - r))
        # the swoosh and the name
        sw = Image.new('RGBA', (W, H), (0, 0, 0, 0))
        sd = ImageDraw.Draw(sw)
        for k in range(14):
            sd.arc((-200, H * 0.38 + k * 3, W + 200, H * 0.75 + k * 3), 200, 340, fill=(255, 255, 255, 120 - k * 8), width=2)
        rgba.alpha_composite(sw)
        t1 = text_img('The Future', font(ROUND, 30), (255, 255, 255), stroke=2, stroke_fill=(30, 110, 190), glow=(255, 255, 255), glow_r=4)
        t2 = text_img('We Were Promised', font(ROUND, 22), (255, 255, 255), stroke=2, stroke_fill=(30, 110, 190), glow=(255, 255, 255), glow_r=4)
        paste(rgba, t1, W / 2, H * (TITLE_Y - 0.025)); paste(rgba, t2, W / 2, H * (TITLE_Y + 0.025))
        return L.flat_to_table(np.asarray(rgba.convert('RGB'))).astype(np.float32) / 255

    def wall_texture(self, L, base):
        # glass: a bright band of sheen across the raised parts
        y, x = np.mgrid[0:L.H, 0:L.W].astype(np.float32)
        band = 0.5 + 0.5 * np.sin((x * 0.6 + y) / 26.0)
        return base * (0.86 + 0.24 * band[:, :, None])

    def panel(self, w, h):
        im = Image.new('RGB', (w, h))
        d = ImageDraw.Draw(im)
        for y in range(h):
            t = y / h
            c = lerp(np.float32((30, 120, 210)), np.float32((190, 235, 255)), min(1, t * 2.2))
            d.line([(0, y), (w, y)], tuple(int(v) for v in c))
        rgba = im.convert('RGBA')
        d = ImageDraw.Draw(rgba)
        d.polygon([(x, 150 - 14 * math.sin(x / 30.0)) for x in range(0, w + 6, 6)] + [(w, 178), (0, 178)], fill=(100, 195, 60))
        orb = Image.new('RGBA', (70, 70), (0, 0, 0, 0))
        od = ImageDraw.Draw(orb)
        od.ellipse((2, 2, 68, 68), fill=(70, 200, 90, 255), outline=(255, 255, 255, 220), width=2)
        od.ellipse((14, 6, 56, 30), fill=(255, 255, 255, 170))
        for k in range(3): od.arc((10 + k * 6, 20 + k * 6, 60 - k * 6, 70 - k * 6), 200, 340, fill=(255, 255, 255, 160), width=2)
        rgba.alpha_composite(orb, (w // 2 - 35, 6))
        paste(rgba, text_img('The Future', font(ROUND, 26), (255, 255, 255), stroke=2, stroke_fill=(30, 100, 180)), w / 2, 92)
        paste(rgba, text_img('We Were Promised', font(ROUND, 19), (255, 255, 255), stroke=2, stroke_fill=(30, 100, 180)), w / 2, 118)
        return rgba.convert('RGB')


# ------------------------------------------------------------------------ The Apex Guard
class Guard(Theme):
    ID, TITLE = 'GUARD', 'The Apex Guard'
    back = (4, 4, 12)
    wall = (40, 120, 140); wall2 = (60, 50, 120)
    edge = (120, 255, 200); edge_glow = 0.35
    hole = (2, 2, 6)
    lights = [(90, 255, 120), (80, 200, 255), (255, 140, 40), (255, 255, 255), (180, 120, 255)]
    flipper = (235, 240, 245); flipper2 = (60, 200, 120)
    bumper = (40, 70, 120); bumper_cap = (90, 255, 160)
    target = (255, 140, 40)
    metal = (150, 170, 190)
    ball = (215, 225, 235)
    digit = (110, 255, 150)

    def art(self):
        a = os.path.join(ROOT, 'assets', 'pintables')
        return Image.open(os.path.join(a, 'APEXGUARD_POSTER.jpg')).convert('RGB'), Image.open(os.path.join(a, 'APEXGUARD_LOGO.png')).convert('RGBA')

    def field(self, L):
        W, H = 360, 640
        poster, logo = self.art()
        im = Image.new('RGB', (W, H), (6, 6, 20))
        d = ImageDraw.Draw(im)
        for y in range(H):
            t = y / H
            d.line([(0, y), (W, y)], (int(10 + 20 * t), int(6 + 10 * t), int(30 + 40 * t)))
        rgba = im.convert('RGBA')
        # the poster, filling the playfield's width, fading into the dark at its edges
        pw = W; ph = int(poster.height * pw / poster.width)
        p = poster.resize((pw, ph), Image.LANCZOS)
        top = int(H * 0.08)
        fade = np.ones((ph, pw), np.float32)
        yy = np.arange(ph, dtype=np.float32)[:, None]; xx = np.arange(pw, dtype=np.float32)[None, :]
        fade *= np.clip(yy / 60, 0, 1) * np.clip((ph - yy) / 120, 0, 1)
        fade *= np.clip(xx / 30, 0, 1) * np.clip((pw - xx) / 30, 0, 1)
        pa = p.convert('RGBA'); pa.putalpha(Image.fromarray((fade * 235).astype(np.uint8)))
        rgba.alpha_composite(pa, (0, top))
        # the logo near the bottom, under the flippers' reach
        lw = int(W * 0.66); lh = int(logo.height * lw / logo.width)
        lg = logo.resize((lw, lh), Image.LANCZOS)
        sh = Image.new('RGBA', lg.size, (0, 0, 0, 0)); sh.putalpha(lg.split()[3].filter(ImageFilter.GaussianBlur(4)))
        ly = int(H * TITLE_Y - lh / 2)
        rgba.alpha_composite(sh, ((W - lw) // 2 + 2, ly + 3))
        rgba.alpha_composite(lg, ((W - lw) // 2, ly))
        return L.flat_to_table(np.asarray(rgba.convert('RGB'))).astype(np.float32) / 255

    def panel(self, w, h):
        poster, logo = self.art()
        im = Image.new('RGB', (w, h), (6, 6, 18))
        # the poster's heroes along the top
        ph = int(poster.height * w / poster.width)
        p = poster.resize((w, ph), Image.LANCZOS)
        crop = p.crop((0, int(ph * 0.12), w, int(ph * 0.12) + 176))
        im.paste(crop, (0, 0))
        rgba = im.convert('RGBA')
        g = Image.new('RGBA', (w, 60), (0, 0, 0, 0))
        gd = ImageDraw.Draw(g)
        for k in range(60): gd.line([(0, k), (w, k)], (6, 6, 18, int(k * 4)))
        rgba.alpha_composite(g, (0, 118))
        tb = Image.new('RGBA', (w, 40), (0, 0, 0, 0))
        td = ImageDraw.Draw(tb)
        for k in range(40): td.line([(0, k), (w, k)], (4, 4, 14, int(220 - k * 5)))
        rgba.alpha_composite(tb, (0, 0))
        lw = w - 12; lh = int(logo.height * lw / logo.width)
        lg = logo.resize((lw, lh), Image.LANCZOS)
        rgba.alpha_composite(lg, (6, 4))
        return rgba.convert('RGB')


# ------------------------------------------------------------------------ Pixel Quest
PIXFONT = {
    'A': ['01110', '10001', '10001', '11111', '10001', '10001', '10001'], 'B': ['11110', '10001', '11110', '10001', '10001', '10001', '11110'],
    'C': ['01111', '10000', '10000', '10000', '10000', '10000', '01111'], 'D': ['11110', '10001', '10001', '10001', '10001', '10001', '11110'],
    'E': ['11111', '10000', '11110', '10000', '10000', '10000', '11111'], 'G': ['01111', '10000', '10000', '10111', '10001', '10001', '01111'],
    'I': ['11111', '00100', '00100', '00100', '00100', '00100', '11111'], 'L': ['10000', '10000', '10000', '10000', '10000', '10000', '11111'],
    'N': ['10001', '11001', '10101', '10011', '10001', '10001', '10001'], 'O': ['01110', '10001', '10001', '10001', '10001', '10001', '01110'],
    'P': ['11110', '10001', '10001', '11110', '10000', '10000', '10000'], 'Q': ['01110', '10001', '10001', '10001', '10101', '10010', '01101'],
    'R': ['11110', '10001', '10001', '11110', '10100', '10010', '10001'], 'S': ['01111', '10000', '10000', '01110', '00001', '00001', '11110'],
    'T': ['11111', '00100', '00100', '00100', '00100', '00100', '00100'], 'U': ['10001', '10001', '10001', '10001', '10001', '10001', '01110'],
    'X': ['10001', '01010', '00100', '00100', '00100', '01010', '10001'], '1': ['00100', '01100', '00100', '00100', '00100', '00100', '01110'],
    'P2': [], ' ': ['00000'] * 7, '-': ['00000', '00000', '00000', '11111', '00000', '00000', '00000'], '!': ['00100'] * 5 + ['00000', '00100'],
}


def pixtext(d, s, x, y, sc, col, shadow=None):
    for ch in s:
        g = PIXFONT.get(ch, PIXFONT[' '])
        for r, row in enumerate(g):
            for c, v in enumerate(row):
                if v == '1':
                    if shadow: d.rectangle((x + c * sc + sc // 2, y + r * sc + sc // 2, x + c * sc + sc + sc // 2 - 1, y + r * sc + sc + sc // 2 - 1), fill=shadow)
                    d.rectangle((x + c * sc, y + r * sc, x + c * sc + sc - 1, y + r * sc + sc - 1), fill=col)
        x += 6 * sc


def pixw(s, sc):
    return len(s) * 6 * sc - sc


HERO = ['...KK...W', '..KKKK..W', '..KVVK..W', '..KKKK..W', '.PPPPPPYY', 'SPPYPPPS.', '.PPYYPP..', '..PPPP...', '..P..P...', '.BB..BB..']
GEM = ['...CC...', '..CWCC..', '.CWCCCC.', 'CCCCCCCC', '.CCCCCN.', '..CCNN..', '...NN...']
CPAL = {'K': (170, 176, 190), 'V': (80, 230, 255), 'W': (240, 240, 250), 'P': (140, 60, 200), 'Y': (255, 210, 40), 'S': (240, 190, 150),
        'B': (110, 60, 20), 'C': (70, 220, 240), 'N': (30, 140, 190)}


def sprite(d, pat, x, y, sc):
    for r, row in enumerate(pat):
        for c, ch in enumerate(row):
            if ch in CPAL: d.rectangle((x + c * sc, y + r * sc, x + c * sc + sc - 1, y + r * sc + sc - 1), fill=CPAL[ch])


class Pixel(Theme):
    ID, TITLE = 'PIXEL', 'Pixel Quest'
    back = (0, 0, 0)
    wall = (200, 90, 40); wall2 = (170, 60, 30)
    edge = (40, 16, 8)
    hole = (0, 0, 0)
    lights = [(255, 210, 40), (255, 60, 60), (60, 220, 60), (60, 140, 255), (255, 255, 255)]
    flipper = (250, 250, 250); flipper2 = (230, 40, 40)
    bumper = (40, 180, 60); bumper_cap = (255, 230, 60)
    target = (255, 210, 40)
    metal = (180, 180, 190)
    ball = (230, 230, 240)
    digit = (255, 255, 255)

    def field(self, L):
        W, H = 180, 320                    # drawn in big pixels, then scaled up without smoothing
        im = Image.new('RGB', (W, H), (20, 30, 110))
        d = ImageDraw.Draw(im)
        rng = random.Random(3)
        for i in range(60): d.point((rng.randint(0, W), rng.randint(0, H)), fill=rng.choice([(255, 255, 255), (180, 200, 255)]))
        for k in range(5):                 # pixel clouds
            x, y = rng.randint(0, W - 30), rng.randint(10, 150)
            for (dx, dy, w2, h2) in ((4, 0, 14, 4), (0, 4, 24, 5), (8, -3, 8, 3)): d.rectangle((x + dx, y + dy, x + dx + w2, y + dy + h2), fill=(240, 240, 255))
        for k in range(9):                 # floating stone blocks, some with a gem in
            x, y = rng.randint(0, W - 12) // 8 * 8, rng.randint(40, 230) // 8 * 8
            d.rectangle((x, y, x + 7, y + 7), fill=(120, 124, 140), outline=(50, 52, 64))
            d.line([(x + 1, y + 1), (x + 6, y + 1)], (180, 184, 200))
            if rng.random() < 0.5: d.rectangle((x + 3, y + 3, x + 4, y + 4), fill=(255, 80, 160))
        for k in range(12): sprite(d, GEM, rng.randint(0, W - 8), rng.randint(20, 250), 1)
        for x in range(0, W, 24):          # pine trees on the hills, and the ground: grass over earth
            d.polygon([(x + 4, 290), (x + 12, 262 - (x * 7 % 14)), (x + 20, 290)], fill=(30, 120, 70), outline=(10, 60, 30))
        d.rectangle((0, 290, W, 293), fill=(90, 200, 70))
        for x in range(0, W, 4): d.point((x + 1, 294), fill=(90, 200, 70))
        d.rectangle((0, 295, W, 319), fill=(120, 80, 50))
        for i in range(60): d.point((rng.randint(0, W), rng.randint(297, 319)), fill=(90, 56, 34))
        sprite(d, HERO, 22, 280, 1)
        big = im.resize((W * 2, H * 2), Image.NEAREST)
        bd = ImageDraw.Draw(big)
        y0 = int(H * 2 * TITLE_Y) - 34
        pixtext(bd, 'PIXEL', (W * 2 - pixw('PIXEL', 4)) // 2, y0, 4, (255, 230, 60), shadow=(120, 40, 0))
        pixtext(bd, 'QUEST', (W * 2 - pixw('QUEST', 4)) // 2, y0 + 34, 4, (255, 255, 255), shadow=(120, 40, 0))
        pixtext(bd, 'PRESS START', (W * 2 - pixw('PRESS START', 2)) // 2, y0 + 72, 2, (255, 255, 255))
        return L.flat_to_table(np.asarray(big)).astype(np.float32) / 255

    def wall_texture(self, L, base):
        y, x = np.mgrid[0:L.H, 0:L.W]
        mortar = ((y % 6) == 0) | (((x + (y // 6) % 2 * 5) % 10) == 0)
        out = base.copy()
        out[mortar] *= 0.55
        return out

    def panel(self, w, h):
        im = Image.new('RGB', (w // 2, h // 2), (20, 30, 110))
        d = ImageDraw.Draw(im)
        rng = random.Random(8)
        for i in range(30): d.point((rng.randint(0, w // 2), rng.randint(0, 80)), fill=(255, 255, 255))
        d.rectangle((0, 74, w // 2, 76), fill=(90, 200, 70))
        d.rectangle((0, 77, w // 2, 90), fill=(120, 80, 50))
        sprite(d, HERO, 10, 64, 1)
        for k in range(4): sprite(d, GEM, 32 + k * 14, 46, 1)
        d.rectangle((88, 52, 95, 59), fill=(120, 124, 140), outline=(50, 52, 64))
        im = im.resize((w, h), Image.NEAREST)
        d = ImageDraw.Draw(im)
        d.rectangle((0, 168, w, h), fill=(0, 0, 0))
        pixtext(d, 'PIXEL', (w - pixw('PIXEL', 5)) // 2, 8, 5, (255, 230, 60), shadow=(120, 40, 0))
        pixtext(d, 'QUEST', (w - pixw('QUEST', 5)) // 2, 50, 5, (255, 255, 255), shadow=(120, 40, 0))
        return im


# ------------------------------------------------------------------------ Christmas Eve Express
class Xmas(Theme):
    ID, TITLE = 'XMAS', 'Christmas Eve Express'
    back = (6, 10, 30)
    wall = (240, 240, 245); wall2 = (210, 30, 40)
    edge = (90, 10, 20)
    hole = (6, 8, 20)
    lights = [(255, 40, 40), (40, 220, 80), (255, 210, 60), (80, 160, 255), (255, 255, 255)]
    flipper = (250, 250, 250); flipper2 = (210, 30, 40)
    bumper = (30, 140, 60); bumper_cap = (255, 210, 60)
    target = (230, 30, 40)
    metal = (220, 200, 120)
    ball = (240, 200, 80)
    digit = (255, 70, 60)

    def field(self, L):
        W, H = 360, 640
        im = Image.new('RGB', (W, H))
        d = ImageDraw.Draw(im)
        for y in range(H):
            t = y / H
            d.line([(0, y), (W, y)], (int(10 + 30 * t), int(16 + 40 * t), int(50 + 70 * t)))
        rng = random.Random(12)
        rgba = im.convert('RGBA')
        d = ImageDraw.Draw(rgba)
        d.ellipse((260, 40, 320, 100), fill=(250, 248, 230))
        d.ellipse((276, 36, 330, 92), fill=(14, 22, 60))
        # snowy hills, trees with lights, a little train of presents
        d.polygon([(x, H * 0.72 - 24 * math.sin(x / 60.0)) for x in range(0, W + 8, 8)] + [(W, H), (0, H)], fill=(196, 212, 236))
        for tx, ty, s in ((40, 0.70, 1.0), (300, 0.69, 1.2), (110, 0.74, 0.7), (250, 0.76, 0.8)):
            ty = H * ty
            for k in range(3):
                w2 = (40 - k * 10) * s; y0 = ty - k * 24 * s
                d.polygon([(tx - w2, y0), (tx + w2, y0), (tx, y0 - 34 * s)], fill=(30, 120, 60))
            d.rectangle((tx - 5 * s, ty, tx + 5 * s, ty + 12 * s), fill=(110, 60, 30))
            d.polygon(star(tx, ty - 80 * s, 9 * s), fill=(255, 220, 60))
            for i in range(10):
                bx, by = tx + rng.uniform(-30, 30) * s, ty - rng.uniform(4, 70) * s
                d.ellipse((bx - 2.5, by - 2.5, bx + 2.5, by + 2.5), fill=rng.choice(self.lights))
        for k in range(5):
            col, rib = [((210, 30, 40), (255, 220, 60)), ((40, 150, 70), (250, 250, 250)), ((60, 110, 220), (255, 220, 60))][k % 3]
            bx, by, s2 = 70 + k * 46, H * 0.86, 30
            d.rectangle((bx, by, bx + s2, by + s2 * 0.8), fill=col, outline=(40, 10, 10))
            d.rectangle((bx + s2 / 2 - 3, by, bx + s2 / 2 + 3, by + s2 * 0.8), fill=rib)
            d.ellipse((bx + 6, by - 8, bx + s2 / 2, by + 2), outline=rib, width=3); d.ellipse((bx + s2 / 2, by - 8, bx + s2 - 6, by + 2), outline=rib, width=3)
            if k: d.line([(bx - 16, by + s2 * 0.6), (bx, by + s2 * 0.6)], (60, 40, 30), 3)
        for i in range(160):
            r = rng.choice((1, 1, 1.5, 2)); x2, y2 = rng.uniform(0, W), rng.uniform(0, H * 0.8)
            d.ellipse((x2 - r, y2 - r, x2 + r, y2 + r), fill=(255, 255, 255, 220))
        for k in range(6):
            fx, fy, fr = rng.uniform(30, W - 30), rng.uniform(140, 380), rng.uniform(10, 18)
            for a in range(0, 180, 30):
                dx, dy = fr * math.cos(math.radians(a)), fr * math.sin(math.radians(a))
                d.line([(fx - dx, fy - dy), (fx + dx, fy + dy)], (220, 235, 255, 200), 2)
        t1 = text_img('Christmas Eve', font(BOLD, 30), (255, 250, 240), stroke=2, stroke_fill=(150, 10, 20), glow=(255, 220, 120), glow_r=4)
        t2 = text_img('EXPRESS', font(BOLD, 22), (255, 220, 70), stroke=2, stroke_fill=(120, 20, 10))
        paste(rgba, t1, W / 2, H * (TITLE_Y - 0.022)); paste(rgba, t2, W / 2, H * (TITLE_Y + 0.03))
        return L.flat_to_table(np.asarray(rgba.convert('RGB'))).astype(np.float32) / 255

    def wall_texture(self, L, base):
        # candy-cane stripes along the raised parts
        y, x = np.mgrid[0:L.H, 0:L.W].astype(np.float32)
        s = ((x + y) / 9.0) % 2 < 1
        red = F((215, 30, 40))
        out = base.copy()
        lum = base.mean(2, keepdims=True) / max(1e-3, float(np.mean(F(self.wall))))
        out[s] = (red * lum[s])
        return out

    def panel(self, w, h):
        im = Image.new('RGB', (w, h))
        d = ImageDraw.Draw(im)
        for y in range(h):
            t = min(1, y / 170)
            d.line([(0, y), (w, y)], (int(8 + 30 * t), int(14 + 40 * t), int(46 + 70 * t)))
        rgba = im.convert('RGBA')
        d = ImageDraw.Draw(rgba)
        d.polygon([(x, 150 - 10 * math.sin(x / 25.0)) for x in range(0, w + 6, 6)] + [(w, 176), (0, 176)], fill=(235, 240, 250))
        rng = random.Random(2)
        for k in range(4):              # houses with lit windows
            hx = 10 + k * 48
            d.rectangle((hx, 128, hx + 34, 152), fill=(120, 50, 40))
            d.polygon([(hx - 4, 128), (hx + 17, 112), (hx + 38, 128)], fill=(245, 245, 250))
            d.rectangle((hx + 6, 134, hx + 14, 142), fill=(255, 220, 120)); d.rectangle((hx + 20, 134, hx + 28, 142), fill=(255, 220, 120))
        for i in range(70):
            x2, y2 = rng.uniform(0, w), rng.uniform(0, 170)
            d.ellipse((x2 - 1, y2 - 1, x2 + 1, y2 + 1), fill=(255, 255, 255))
        d.polygon(star(w - 26, 22, 12), fill=(255, 220, 60))
        paste(rgba, text_img('Christmas Eve', font(BOLD, 28), (255, 250, 240), stroke=2, stroke_fill=(150, 10, 20)), w / 2, 48)
        paste(rgba, text_img('EXPRESS', font(BOLD, 24), (255, 220, 70), stroke=2, stroke_fill=(120, 20, 10)), w / 2, 84)
        return rgba.convert('RGB')


THEMES = [Grid(), Aero(), Guard(), Pixel(), Xmas()]


# ======================================================================== painting a table
def paint_table(L, th):
    H, W = L.H, L.W
    hg = L.hgt
    hs = cv2.GaussianBlur(hg, (0, 0), 1.0)
    lam, spec = normals(hs, 9.0)
    raised = smooth(0.18, 0.4, hg) * L.mask
    hole = smooth(-0.3, -0.55, hg) * L.mask
    gm = np.hypot(cv2.Sobel(hg, cv2.CV_32F, 1, 0), cv2.Sobel(hg, cv2.CV_32F, 0, 1))
    edge = smooth(0.6, 1.6, gm) * L.mask
    fld = th.field(L)
    # the raised parts: the wall colour (a gradient along the table), lit from the top left
    t = (np.arange(H, dtype=np.float32) / H)[:, None, None]
    wc = lerp(F(th.wall), F(th.wall2 or th.wall), t) * np.ones((1, W, 1), np.float32)
    wc = th.wall_texture(L, wc)
    wall = wc * (0.42 + 0.78 * lam[:, :, None]) + spec[:, :, None] * 0.5
    img = lerp(fld, wall, raised[:, :, None])
    img = lerp(img, F(th.hole) * (0.6 + 0.4 * lam[:, :, None]), hole[:, :, None])
    e = F(th.edge)
    img = lerp(img, e * np.ones_like(img), (edge * (0.75 if th.edge_glow else 0.6))[:, :, None])
    if th.edge_glow:
        g = cv2.GaussianBlur(edge, (0, 0), 2.2)
        img = img + e * g[:, :, None] * th.edge_glow
    img[~L.mask] = F(th.back)
    # the unlit lights, painted where each one sits
    for p in L.parts:
        if not p.parent.startswith('lite') or p.frame: continue
        x0, y0 = p.x - L.TX, p.y - L.TY
        if x0 < 0 or y0 < 0 or x0 + p.w > W or y0 + p.h > H: continue
        sh = p.shape.astype(np.float32)
        inner = cv2.erode(p.shape.astype(np.uint8), np.ones((3, 3), np.uint8)).astype(np.float32)
        c = F(th.light_color(light_number(p.parent)))
        reg = img[y0:y0 + p.h, x0:x0 + p.w]
        unlit = c * 0.30 + 0.03
        rim = F(th.edge) * 0.5 if not th.edge_glow else c * 0.5
        a = (sh - inner)[:, :, None]
        reg[:] = lerp(reg, rim * np.ones_like(reg), a)
        reg[:] = lerp(reg, unlit * np.ones_like(reg), inner[:, :, None])
    img = th.decorate(L, img)
    return np.clip(img, 0, 1)


def part_kind(n):
    for k in ('a_flip', 'a_bump', 'a_targ', 'v_rebo', 'v_bloc', 'v_gate', 'a_kick', 'a_flag', 'plunger', 'a_roll', 'literoll', 'lite'):
        if n.startswith(k): return k
    return 'other'


def paint_part(L, th, p):
    """one picture of a part: RGB float, and its shape"""
    h, w = p.h, p.w
    sh = p.shape
    k = part_kind(p.parent)
    if p.z is not None:
        z = p.z.copy()
        zv = z[sh]
        if zv.size:
            z[~sh] = zv.max()
            hz = (zv.max() - z) / max(1.0, float(zv.max() - zv.min()))
        else: hz = np.zeros_like(z)
    else:
        hz = np.zeros((h, w), np.float32)
    dist = cv2.distanceTransform(sh.astype(np.uint8), cv2.DIST_L2, 3)
    dn = dist / max(1.0, float(dist.max()))
    hz = np.maximum(hz.astype(np.float32), dn * 0.6)
    lam, spec = normals(cv2.GaussianBlur(hz, (0, 0), 0.7), 3.0)
    inner = cv2.erode(sh.astype(np.uint8), np.ones((3, 3), np.uint8)).astype(bool)
    rimm = sh & ~inner
    if k in ('lite', 'literoll'):
        c = F(th.light_color(light_number(p.parent)))
        core = np.clip(dn * 1.6, 0, 1)[:, :, None]
        img = lerp(c * 0.85, np.float32([1, 1, 1]) * 0.6 + c * 0.4, core ** 1.5)
        img[rimm] = c * 0.75
        return np.clip(img, 0, 1), sh
    if k == 'a_flip':
        base = F(th.flipper)
        img = base * (0.5 + 0.65 * lam[:, :, None]) + spec[:, :, None] * 0.5
        stripe = (dn > 0.35) & (dn < 0.6)
        img[stripe] = F(th.flipper2) * (0.6 + 0.5 * lam[stripe][:, None])
        img[rimm] = F(th.flipper2) * 0.45
        return np.clip(img, 0, 1), sh
    if k == 'a_bump':
        level, hit = p.frame // 2, p.frame % 2
        base = F(th.bumper)
        img = base * (0.45 + 0.7 * lam[:, :, None]) + spec[:, :, None] * 0.6
        cap = dn > 0.45
        cc = lerp(F(th.bumper_cap) * 0.55, F(th.bumper_cap), min(1, level / 3.0))
        if hit: cc = lerp(cc, np.float32([1, 1, 1]), 0.5)
        img[cap] = cc * (0.7 + 0.45 * lam[cap][:, None])
        ring = (dn > 0.3) & (dn <= 0.45)
        img[ring] = F(th.metal) * (0.5 + 0.6 * lam[ring][:, None])
        img[rimm] = base * 0.35
        return np.clip(img, 0, 1), sh
    col = {'a_targ': th.target, 'v_rebo': th.metal, 'v_bloc': th.metal, 'v_gate': th.metal, 'a_kick': th.target,
           'a_flag': th.target, 'plunger': th.metal, 'a_roll': th.metal}.get(k, th.metal)
    base = F(col)
    img = base * (0.45 + 0.7 * lam[:, :, None]) + spec[:, :, None] * 0.6
    if k == 'v_rebo':                    # the slingshots' rubber
        img[rimm] = np.float32([0.95, 0.95, 0.95]) if th.ID != 'GRID' else F(th.edge)
    else:
        img[rimm] = base * 0.35
    return np.clip(img, 0, 1), sh


def paint_ball(th, b):
    h, w = b.h, b.w
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    cx, cy, r = (w - 1) / 2, (h - 1) / 2, w / 2
    nx, ny = (x - cx) / r, (y - cy) / r
    nz = np.sqrt(np.clip(1 - nx * nx - ny * ny, 0, 1))
    L = np.float32([-0.5, -0.6, 0.62]); L /= np.linalg.norm(L)
    lam = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, 1)
    spec = lam ** 30
    env = (0.55 + 0.25 * (ny < 0))[:, :, None]   # a hint of reflected sky and floor
    img = F(th.ball) * (0.25 + 0.7 * lam[:, :, None]) * env + spec[:, :, None] * 0.9
    return np.clip(img, 0, 1), b.shape


SEG = {0: 'abcdef', 1: 'bc', 2: 'abged', 3: 'abgcd', 4: 'fgbc', 5: 'afgcd', 6: 'afgedc', 7: 'abc', 8: 'abcdefg', 9: 'abcdfg'}


def paint_digit(th, n, w, h):
    im = Image.new('RGB', (w * 4, h * 4), (0, 0, 0))
    d = ImageDraw.Draw(im)
    W4, H4 = w * 4, h * 4
    x0, x1, y0, ym, y1, t = 10, W4 - 10, 8, H4 // 2, H4 - 8, 7
    segs = {'a': ((x0 + 4, y0), (x1 - 4, y0)), 'g': ((x0 + 4, ym), (x1 - 4, ym)), 'd': ((x0 + 4, y1), (x1 - 4, y1)),
            'f': ((x0, y0 + 4), (x0, ym - 4)), 'b': ((x1, y0 + 4), (x1, ym - 4)), 'e': ((x0, ym + 4), (x0, y1 - 4)), 'c': ((x1, ym + 4), (x1, y1 - 4))}
    dim = tuple(int(v * 0.12) for v in th.digit)
    for s, (a, b) in segs.items():
        d.line([a, b], dim, t)
    for s in SEG[n]:
        a, b = segs[s]
        d.line([a, b], th.digit, t)
    im = im.filter(ImageFilter.GaussianBlur(1.5)).resize((w, h), Image.LANCZOS)
    return F(im)


def panel_boxes(L, im):
    """the boxes the game writes in: the ball count, the player, the score, and the two message boxes"""
    d = ImageDraw.Draw(im)
    px, py = L.panel.x, L.panel.y
    boxes = [(553, 152, 15, 22), (403, 197, 15, 22), (433, 197, 135, 22), (405, 239, 165, 44), (405, 303, 165, 88)]
    for (x, y, w, h) in boxes:
        x -= px; y -= py
        d.rectangle((x - 4, y - 4, x + w + 3, y + h + 3), fill=(70, 74, 86))
        d.line([(x - 4, y + h + 3), (x + w + 3, y + h + 3), (x + w + 3, y - 4)], (200, 204, 214), 1)
        d.line([(x - 4, y + h + 3), (x - 4, y - 4), (x + w + 3, y - 4)], (30, 32, 40), 1)
        d.rectangle((x - 1, y - 1, x + w, y + h), fill=(0, 0, 0))
    bx, by = 553 - px, 152 - py
    t = text_img('BALL', font(BOLD, 15), (255, 255, 255), stroke=1, stroke_fill=(0, 0, 0))
    im.paste(t, (int(bx - 10 - t.width), int(by + 11 - t.height / 2)), t)
    return im


# ======================================================================== one palette for everything
def build(L, th, outdir):
    os.makedirs(outdir, exist_ok=True)
    table = paint_table(L, th)
    pw, ph = L.panel.w, L.panel.h
    panel = panel_boxes(L, th.panel(pw, ph).convert('RGB'))
    panel = F(panel)
    parts = [(p,) + paint_part(L, th, p) for p in L.parts]
    balls = [(b,) + paint_ball(th, b) for b in L.balls]
    digits = [(f, paint_digit(th, i % 10, f.w, f.h), np.ones((f.h, f.w), bool)) for i, f in enumerate(L.fonts)]
    # the palette: 176 colours for the table and panel, 60 for the parts, balls and digits
    big = (np.vstack([table.reshape(-1, 3), panel.reshape(-1, 3)]) * 255).astype(np.uint8)
    small = (np.vstack([im[sh] for _, im, sh in parts + balls + digits]) * 255).astype(np.uint8)
    def palette(px, n):
        side = int(math.ceil(math.sqrt(len(px))))
        a = np.zeros((side * side, 3), np.uint8); a[:len(px)] = px; a[len(px):] = px[0]
        q = Image.fromarray(a.reshape(side, side, 3)).quantize(n, method=Image.Quantize.MEDIANCUT, kmeans=1)
        return np.array(q.getpalette()[:n * 3], np.uint8).reshape(-1, 3)
    # the game's message font draws with palette entries 48, 55 and 100 (its colour, its shadow, its shine):
    # those three are the table's text colours, and the rest fill in around them
    free = np.vstack([palette(big, 174), palette(small, 59)])
    dg = np.float32(th.digit)
    fixed = {48: dg, 55: dg * 0.3, 100: dg + (255 - dg) * 0.55}
    pal = np.zeros((236, 3), np.uint8); k = 0
    for i in range(236):
        if 10 + i in fixed: pal[i] = np.clip(fixed[10 + i], 0, 255)
        else: pal[i] = free[k]; k += 1
    assert k == len(free)
    pimg = Image.new('P', (1, 1)); pimg.putpalette(list(pal.reshape(-1)) + [0] * (768 - 708))
    def index(rgb, dither):
        im = Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8))
        q = im.quantize(palette=pimg, dither=Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE)
        return np.asarray(q, np.uint8) + 10
    D = L.D
    G = D['groups']
    def put(bm, idx):
        G[bm.g][bm.e][1] = bm.pack(idx)
    ti = index(table, True)
    put(L.table, ti)
    pi = index(panel, True)
    put(L.panel, pi)
    for bm, im, sh in parts + balls + digits:
        idx = index(im, False)
        idx[~sh] = 0
        put(bm, idx)
    # the palette entry (BGRx), 10..245 ours
    g, e = L.pal_at
    old = bytearray(G[g][e][1])
    for i, (r, gg, b) in enumerate(pal):
        old[(10 + i) * 4:(10 + i) * 4 + 4] = bytes((int(b), int(gg), int(r), 0))
    G[g][e][1] = bytes(old)
    D['desc'] = th.TITLE.encode('latin1')[:99].ljust(100, b'\0')
    for k, (t, b) in enumerate(G[0]):
        if t == 9: G[0][k][1] = ('3D-Pinball: %s table, copyright 2003 ApexSoft' % th.TITLE).encode('latin1') + b'\0'
    save(D, os.path.join(outdir, 'PINBALL.DAT'))
    # a picture of the whole screen, as the game draws it (for the launcher and to check the art)
    P = np.zeros((256, 3), np.uint8); P[10:246] = pal; P[255] = 255
    screen = np.zeros((416, 600, 3), np.uint8)
    def blit(idx, x, y):
        h, w = idx.shape
        x0, y0 = max(0, x), max(0, y); x1, y1 = min(600, x + w), min(416, y + h)
        if x1 <= x0 or y1 <= y0: return
        sub = idx[y0 - y:y1 - y, x0 - x:x1 - x]
        m = sub != 0
        screen[y0:y1, x0:x1][m] = P[sub[m]]
    tx = 0                                 # the table is drawn at the left of the screen, the panel at its own place
    blit(ti, tx, 0)
    blit(pi, L.panel.x - 0, L.panel.y)
    for bm, im, sh in parts:
        if bm.frame == 0 and not bm.parent.startswith('lite') or (bm.parent.startswith('lite') and light_number(bm.parent) % 3 == 0 and bm.frame == 0):
            idx = index(im, False); idx[~sh] = 0
            blit(idx, bm.x - L.TX + tx, bm.y - L.TY)
    b0 = L.balls[0]
    bi = index(balls[0][1], False); bi[~balls[0][2]] = 0
    blit(bi, 300, 200)
    for k in range(9):
        f = digits[(k * 3 + 1) % 10]
        di = index(f[1], False)
        blit(di, 433 + k * 15, 197)
    Image.fromarray(screen).save(os.path.join(outdir, 'SCREEN.PNG'))
    Image.fromarray(screen).crop((0, 0, 380, 416)).resize((190, 208), Image.LANCZOS).convert('RGB').save(os.path.join(outdir, 'PREVIEW.JPG'), quality=88)
    return screen


# ======================================================================== sounds
LENGTHS = {1: 5.02, 3: 2.06, 4: 1.48, 5: 0.27, 7: 2.39, 8: 0.18, 9: 1.81, 12: 0.38, 13: 0.71, 14: 0.26, 16: 0.08, 17: 0.18, 18: 0.35,
           19: 0.46, 20: 0.77, 21: 0.82, 22: 0.66, 24: 1.09, 25: 2.32, 26: 0.65, 27: 1.82, 28: 0.77, 29: 0.93, 30: 2.03, 34: 0.13,
           35: 1.76, 36: 3.06, 38: 1.17, 39: 2.55, 42: 2.63, 43: 2.05, 45: 0.87, 49: 0.16, 50: 1.08, 52: 0.96, 54: 1.64, 55: 1.97,
           57: 2.75, 58: 0.29, 104: 0.1, 105: 0.17, 108: 0.68, 131: 0.1}
SR = 11025


def wav(path, x):
    x = np.clip(x, -1, 1)
    d = (x * 110 + 128).astype(np.uint8)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(1); w.setframerate(SR); w.writeframes(d.tobytes())


def osc(kind, f, t):
    ph = (f * t) % 1.0 if np.isscalar(f) else np.cumsum(f / SR) % 1.0
    if kind == 'square': return np.where(ph < 0.5, 0.7, -0.7)
    if kind == 'saw': return ph * 2 - 1
    if kind == 'tri': return 1 - 4 * np.abs(ph - 0.5)
    if kind == 'bell':
        return np.sin(2 * np.pi * ph) + 0.4 * np.sin(2 * np.pi * ((f * 2.76 * t) % 1.0 if np.isscalar(f) else ph * 2.76))
    return np.sin(2 * np.pi * ph)


VOICE = {'GRID': ('saw', 'square'), 'AERO': ('bell', 'sine'), 'GUARD': ('saw', 'tri'), 'PIXEL': ('square', 'square'), 'XMAS': ('bell', 'tri')}
SCALES = {'GRID': [0, 3, 5, 7, 10], 'AERO': [0, 2, 4, 7, 9], 'GUARD': [0, 2, 3, 7, 8], 'PIXEL': [0, 4, 7, 12, 9], 'XMAS': [0, 2, 4, 5, 7, 9]}


def make_sound(th, num, name):
    rng = random.Random(hash((th.ID, name)) & 0xFFFFFFFF)
    dur = LENGTHS.get(num, 0.5)
    n = max(1, int(dur * SR))
    t = np.arange(n) / SR
    lead, low = VOICE[th.ID]
    sc = SCALES[th.ID]
    root = 220 * 2 ** (rng.choice([0, 2, 3, 5, 7]) / 12)
    x = np.zeros(n)
    if dur < 0.15:                                   # a click, a tick, a thump
        f = rng.uniform(150, 900)
        sweep = f * np.exp(-t * 40)
        x = osc(low, sweep + 40, t) * np.exp(-t * 60)
        x += np.random.RandomState(num).uniform(-1, 1, n) * np.exp(-t * 120) * (0.6 if th.ID in ('GRID', 'PIXEL') else 0.35)
    elif dur < 0.5:                                  # a blip or a ding
        a, b = rng.choice(sc), rng.choice(sc) + 12
        f = np.where(t < dur / 2, root * 2 ** (a / 12), root * 2 ** (b / 12))
        x = osc(lead, f, t) * np.exp(-t * (8 / dur))
        if th.ID == 'XMAS':
            x += np.random.RandomState(num).uniform(-1, 1, n) * (np.sin(2 * np.pi * 18 * t) > 0.6) * np.exp(-t * 6) * 0.25
    elif dur < 1.6:                                  # a sweep up or down, or a run of notes
        if rng.random() < 0.5:
            up = rng.random() < 0.6
            f0, f1 = (root, root * 4) if up else (root * 4, root * 0.7)
            f = f0 * (f1 / f0) ** (t / dur)
            x = osc(lead, f, t) * np.minimum(1, (dur - t) / 0.1) * np.minimum(1, t / 0.01) * 0.8
            if th.ID == 'GRID': x += osc('square', f * 0.5, t) * 0.3 * np.minimum(1, (dur - t) / 0.1)
        else:
            k = rng.randint(3, 6); step = dur / k
            notes = sorted(rng.sample(sc, min(len(sc), k)) + [12] * max(0, k - len(sc)))
            for i, s in enumerate(notes):
                a = int(i * step * SR); b = min(n, a + int(step * SR * 1.4))
                tt = np.arange(b - a) / SR
                x[a:b] += osc(lead, root * 2 ** (s / 12) * 2, tt) * np.exp(-tt * 6) * 0.7
    else:                                            # a jingle: a short tune with a bass
        beats = max(4, int(dur / 0.18))
        step = dur / beats
        prog = [0, rng.choice([5, 7]), rng.choice([3, 4, 9]), 7]
        for i in range(beats):
            a = int(i * step * SR)
            if a >= n: break
            s = rng.choice(sc) + (12 if rng.random() < 0.35 else 0)
            if i == beats - 1: s = 12
            b = min(n, a + int(step * SR * (2.5 if i == beats - 1 else 1.2)))
            tt = np.arange(b - a) / SR
            x[a:b] += osc(lead, root * 2 ** (s / 12) * 2, tt) * np.exp(-tt * (3 if i == beats - 1 else 7)) * 0.55
            if i % 2 == 0:
                c = prog[(i // 2) % 4]
                x[a:b] += osc(low, root * 2 ** (c / 12) / 2, tt) * np.exp(-tt * 4) * 0.4
        x *= np.minimum(1, (dur - t) / 0.3)
    m = np.abs(x).max() or 1
    return x / m * 0.9


def sounds(L, th, outdir):
    names = set()
    for g in L.D['groups']:
        for t, b in g:
            if t == 9:
                s = b.split(b'\0')[0].decode('latin1')
                if s.lower().startswith('sound') and s.lower().endswith('.wav'): names.add(s.upper())
    for num in LENGTHS: names.add('SOUND%d.WAV' % num)
    for nm in sorted(names):
        num = int(''.join(c for c in nm[5:-4] if c.isdigit()) or 0)
        wav(os.path.join(outdir, nm), make_sound(th, num, nm))


# ======================================================================== music: a MIDI song for each table
SONGS = {
    #          tempo  lead  bass  pad   key  scale                         chords (degrees)        drums
    'GRID':  (132, 81, 38, 89, 2, [0, 2, 3, 5, 7, 8, 10], [0, 5, 3, 6], 'four'),
    'AERO':  (100, 11, 33, 88, 5, [0, 2, 4, 5, 7, 9, 11], [0, 4, 5, 3], 'soft'),
    'GUARD': (120, 61, 34, 48, 0, [0, 2, 3, 5, 7, 8, 10], [0, 5, 6, 4], 'rock'),
    'PIXEL': (144, 80, 81, 80, 7, [0, 2, 4, 5, 7, 9, 11], [0, 5, 3, 4], 'chip'),
    'XMAS':  (112, 14, 32, 49, 0, [0, 2, 4, 5, 7, 9, 11], [0, 3, 4, 0, 5, 1, 4, 0], 'bells'),
}


def vlq(v):
    b = [v & 0x7F]
    v >>= 7
    while v: b.insert(0, (v & 0x7F) | 0x80); v >>= 7
    return bytes(b)


def midi(th, path):
    tempo, lead, bass, pad, key, scale, chords, drums = SONGS[th.ID]
    rng = random.Random(th.ID)
    TPB = 96
    ev = []                                           # (tick, bytes)
    def note(ch, tick, dur, n, vel):
        ev.append((tick, bytes((0x90 | ch, n, vel)))); ev.append((tick + dur, bytes((0x80 | ch, n, 0))))
    for ch, prog in ((0, lead), (1, bass), (2, pad)): ev.append((0, bytes((0xC0 | ch, prog))))
    ev.append((0, bytes((0xB0 | 2, 7, 70)))); ev.append((0, bytes((0xB0 | 0, 7, 100))))
    def deg(d, octave):
        return 60 + key + scale[d % 7] + 12 * (d // 7) + 12 * octave
    bars = len(chords) * 4
    motif = [rng.choice([0, 2, 4, 7, 4, 2, 9, 7]) for _ in range(8)]
    rhythm = [rng.choice([1, 1, 2, 2, 1, 3]) for _ in range(8)]
    tick = 0
    for bar in range(bars):
        c = chords[bar % len(chords)]
        sec = bar // len(chords)
        for k in range(3): note(2, tick, TPB * 4 - 4, deg(c + 2 * k, -1), 50)                 # the pad: the chord
        for b in range(8):                                                                    # the bass: eighths
            n = deg(c, -2) + (12 if (b % 4 == 3 and th.ID in ('GRID', 'PIXEL')) else 0)
            if th.ID == 'AERO' and b % 2: continue
            note(1, tick + b * TPB // 2, TPB // 2 - 6, n, 90)
        t2 = tick
        if sec != 2 or th.ID == 'XMAS':                                                       # the melody (rests in the third section)
            for i in range(8):
                ln = rhythm[(i + bar) % 8] * TPB // 2
                if t2 + ln > tick + TPB * 4: ln = tick + TPB * 4 - t2
                if ln <= 0: break
                d = c + motif[(i + sec * 3) % 8] + (7 if sec == 3 and i % 2 else 0)
                note(0, t2, ln - 8, deg(d, 0), 100)
                t2 += ln
        # drums
        for b in range(16):
            tk = tick + b * TPB // 4
            if drums in ('four', 'chip', 'rock') and b % 4 == 0: note(9, tk, 20, 36, 110)
            if drums in ('four', 'rock', 'chip') and b % 8 == 4: note(9, tk, 20, 38, 100)
            if drums in ('four', 'chip') and b % 2 == 0: note(9, tk, 10, 42, 60)
            if drums == 'rock' and b % 2 == 0: note(9, tk, 10, 42, 70)
            if drums == 'soft' and b % 8 == 0: note(9, tk, 20, 36, 70)
            if drums == 'soft' and b % 4 == 2: note(9, tk, 10, 42, 40)
            if drums == 'bells' and b % 4 == 0: note(9, tk, 10, 81 if b % 8 == 0 else 80, 70)
            if drums == 'bells' and b % 8 == 4: note(9, tk, 10, 54, 80)
        tick += TPB * 4
    ev.sort(key=lambda e: (e[0], e[1][0] & 0xF0 == 0x90))
    trk = b'\x00\xff\x51\x03' + struct.pack('>I', 60000000 // tempo)[1:]
    last = 0
    for tk, b in ev:
        trk += vlq(tk - last) + b; last = tk
    trk += b'\x00\xff\x2f\x00'
    open(path, 'wb').write(b'MThd' + struct.pack('>IHHH', 6, 0, 1, TPB) + b'MTrk' + struct.pack('>I', len(trk)) + trk)


# ======================================================================== icons for the launcher
def table_icon(th, s):
    """a little picture of the table (s pixels, RGBA): its colours in a tilted playfield, a bumper, flippers and the ball"""
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    lw = max(1, s // 48)
    q = [(s * 0.28, s * 0.05), (s * 0.72, s * 0.05), (s * 0.97, s * 0.95), (s * 0.03, s * 0.95)]
    d.polygon(q, fill=th.wall, outline=(0, 0, 0), width=lw)
    q2 = [(s * 0.33, s * 0.12), (s * 0.67, s * 0.12), (s * 0.87, s * 0.88), (s * 0.13, s * 0.88)]
    inner = {'GRID': (8, 20, 50), 'AERO': (90, 170, 240), 'GUARD': (24, 20, 60), 'PIXEL': (30, 40, 140), 'XMAS': (20, 34, 90)}[th.ID]
    d.polygon(q2, fill=inner)
    if th.ID == 'GRID':
        for k in range(1, 6): d.line([(s * (0.33 - 0.04 * k), s * (0.12 + 0.13 * k)), (s * (0.67 + 0.04 * k), s * (0.12 + 0.13 * k))], th.edge, lw)
    d.ellipse((s * 0.38, s * 0.26, s * 0.62, s * 0.5), fill=th.bumper, outline=(0, 0, 0), width=lw)
    d.ellipse((s * 0.43, s * 0.31, s * 0.57, s * 0.45), fill=th.bumper_cap)
    d.line([(s * 0.27, s * 0.78), (s * 0.45, s * 0.85)], th.flipper2, max(2, int(s * 0.07)))
    d.line([(s * 0.73, s * 0.78), (s * 0.55, s * 0.85)], th.flipper2, max(2, int(s * 0.07)))
    d.ellipse((s * 0.45, s * 0.58, s * 0.58, s * 0.71), fill=th.ball, outline=(0, 0, 0), width=lw)
    d.ellipse((s * 0.47, s * 0.6, s * 0.52, s * 0.65), fill=(255, 255, 255))
    return im


def main():
    src, out = sys.argv[1], sys.argv[2]
    want = [a.upper() for a in sys.argv[3:]]
    for th in THEMES:
        if want and th.ID not in want: continue
        L = Layout(src)                        # a fresh copy for each table
        d = os.path.join(out, th.ID)
        build(L, th, d)
        sounds(L, th, d)
        midi(th, os.path.join(d, 'PINBALL.MID'))
        print('mkpintables: %s (%s)' % (th.ID, th.TITLE))


if __name__ == '__main__':
    main()
