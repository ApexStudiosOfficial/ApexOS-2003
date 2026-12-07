"""mklogo.py - the ApexOS logo (Milestone 22): one mark (a peak like an A: two legs, a crossbar and a star at the summit, in four
colours like Windows' flag) drawn in each theme family's style:

  Aero (like Windows 7)        the mark on a dark glass orb      SYSTEM32\\ORB.AIM, ORBHOT.AIM, ORBBIG.AIM
  Fluent (like Windows 11)     a flat blue gradient              SYSTEM32\\LOGOS\\FLUENT.AIM
  Metro (like Windows 10)      flat white                        SYSTEM32\\LOGOS\\METRO.AIM
  Kid's Toy (like Windows XP)  glossy colours, a soft shadow     SYSTEM32\\LOGOS\\LUNA.AIM
  Classic (like Windows 95)    16 x 16 pixel art                 SYSTEM32\\LOGOS\\CLASSIC.AIM
  the plain colourful mark (boot screens, wallpapers)            SYSTEM32\\LOGO.AIM
  black (Fluent Light, Setup)                                    LOGOS\\FLUENTB.AIM, SYSTEM32\\LOGOBLK.AIM
"""
import numpy as np, math
from PIL import Image, ImageDraw, ImageFilter

BLUE, GREEN, GOLD, RED = (0x1E, 0x88, 0xE5), (0x3D, 0xB0, 0x4A), (0xF9, 0xB8, 0x1E), (0xEF, 0x45, 0x3A)

def parts(S, ox=0.0, oy=0.0, sc=1.0):
    """the four pieces as polygons in an S x S box (unit coordinates, then scaled)"""
    P = lambda pts: [((ox + x * sc) * S, (oy + y * sc) * S) for x, y in pts]
    left = P([(0.05, 0.95), (0.445, 0.20), (0.50, 0.31), (0.27, 0.95)])
    right = P([(0.555, 0.20), (0.95, 0.95), (0.73, 0.95), (0.50, 0.31)])
    bar = P([(0.22, 0.66), (0.80, 0.585), (0.83, 0.70), (0.19, 0.78)])
    star = P([(0.50, 0.00), (0.565, 0.095), (0.50, 0.19), (0.435, 0.095)])
    return [(bar, GOLD), (left, BLUE), (right, GREEN), (star, RED)]       # the bar behind the legs

def mask(S, poly):
    m = Image.new('L', (S, S), 0); ImageDraw.Draw(m).polygon(poly, fill=255); return np.asarray(m).astype(np.float32) / 255

def over(dst, rgb, a):
    a = a[..., None]; dst[..., :3] = dst[..., :3] * (1 - a) + np.array(rgb, np.float32)[None, None] / 255 * a; dst[..., 3] = dst[..., 3] * (1 - a[..., 0]) + a[..., 0]

def finish(img, size):
    pm = img.copy(); pm[..., :3] *= pm[..., 3:4]
    im = Image.fromarray((np.clip(pm, 0, 1) * 255).astype(np.uint8), 'RGBA').resize((size, size), Image.LANCZOS)
    a = np.asarray(im).astype(np.float32) / 255
    out = a.copy(); out[..., :3] = np.where(a[..., 3:4] > 0, a[..., :3] / np.maximum(a[..., 3:4], 1e-6), 0)
    return np.clip(out, 0, 1)

def shade(S, poly, rgb, light=0.25, dark=0.25):
    """a facet with a top-left light and bottom-right shade (XP / 7 style)"""
    m = mask(S, poly)
    y, x = np.mgrid[0:S, 0:S].astype(np.float32) / S
    xs = [p[0] / S for p in poly]; ys = [p[1] / S for p in poly]
    t = np.clip(((x - min(xs)) / max(1e-3, max(xs) - min(xs)) * 0.4 + (y - min(ys)) / max(1e-3, max(ys) - min(ys)) * 0.6), 0, 1)
    c = np.array(rgb, np.float32) / 255
    col = (c * (1 + light) * (1 - t)[..., None] + c * (1 - dark) * t[..., None])
    return m, np.clip(col, 0, 1)

def flat(size, colorful=True, mono=None, grad=None):
    """Fluent (grad: a blue gradient), Metro (mono: one colour), the plain colourful mark"""
    S = size * 4
    img = np.zeros((S, S, 4), np.float32)
    y = np.mgrid[0:S, 0:S][0].astype(np.float32) / S
    for poly, rgb in parts(S):
        m = mask(S, poly)
        if mono is not None: over(img, mono, m)
        elif grad is not None:
            c0, c1 = np.array(grad[0], np.float32) / 255, np.array(grad[1], np.float32) / 255
            col = c0[None, None] * (1 - y[..., None]) + c1[None, None] * y[..., None]
            img[..., :3] = img[..., :3] * (1 - m[..., None]) + col * m[..., None]; img[..., 3] = np.maximum(img[..., 3], m)
        else: over(img, rgb, m)
    return finish(img, size)

def luna(size):
    """Kid's Toy (XP): glossy colourful facets with a soft drop shadow"""
    S = size * 4
    img = np.zeros((S, S, 4), np.float32)
    sh = np.zeros((S, S), np.float32)
    for poly, rgb in parts(S, 0.03, 0.04, 0.9): sh = np.maximum(sh, mask(S, poly))
    sh = np.asarray(Image.fromarray((sh * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(S / 40))).astype(np.float32) / 255
    over(img, (0, 30, 0), sh * 0.45)
    for poly, rgb in parts(S, 0.0, 0.0, 0.9):
        m, col = shade(S, poly, rgb, 0.45, 0.2)
        img[..., :3] = img[..., :3] * (1 - m[..., None]) + col * m[..., None]; img[..., 3] = np.maximum(img[..., 3], m)
        # a glossy top edge on each facet
        e = np.clip(m - np.roll(m, S // 40, axis=0), 0, 1)
        over(img, (255, 255, 255), e * 0.5)
    return finish(img, size)

def aero(size, hover=False):
    """Aero (7): the colourful mark on a dark glass orb, with gloss"""
    S = size * 4
    y, x = np.mgrid[0:S, 0:S].astype(np.float32)
    c = (S - 1) / 2; r0 = S / 2 - 1.5 * 4
    nx, ny = (x - c) / r0, (y - c) / r0; r = np.sqrt(nx * nx + ny * ny)
    inside = np.clip((1 - r) * r0 / 4 + 0.5, 0, 1)
    img = np.zeros((S, S, 4), np.float32)
    t = np.clip((ny + 1) / 2, 0, 1)[..., None]
    col = np.array([0.02, 0.10, 0.26]) * (1 - t) + np.array([0.04, 0.32, 0.62]) * t
    col = col + np.array([0.3, 0.75, 1.0]) * np.exp(-((nx / 0.8) ** 2 + ((ny - 0.85) / 0.4) ** 2))[..., None] * (0.55 if not hover else 0.85)
    if hover: col = col * 1.15 + 0.03
    img[..., :3] = np.clip(col, 0, 1); img[..., 3] = inside
    glow = np.zeros((S, S), np.float32)
    for poly, rgb in parts(S, 0.17, 0.15, 0.66): glow = np.maximum(glow, mask(S, poly))
    glow = np.asarray(Image.fromarray((glow * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(S / 22))).astype(np.float32) / 255
    over(img, (190, 235, 255), glow * 0.55 * inside)
    for poly, rgb in parts(S, 0.17, 0.15, 0.66):
        m, cc = shade(S, poly, rgb, 0.5, 0.1)
        m = m * inside
        img[..., :3] = img[..., :3] * (1 - m[..., None]) + cc * m[..., None]
    gy, gx = (ny + 0.45) / 0.5, nx / 0.8
    ga = np.clip((1 - np.sqrt(gx * gx + gy * gy)) * 6, 0, 1) * np.clip(0.7 - (ny + 0.95) * 0.7, 0.04, 0.7)
    over(img, (255, 255, 255), ga * inside * 0.85)
    ring = np.clip(1 - np.abs(r - 1) * r0 / (1.2 * 4), 0, 1)
    over(img, (10, 30, 60), ring * 0.7)
    return finish(img, size)

def classic(size=16):
    """Classic (95): pixel art, four colours with black outlines, no smoothing"""
    S = 64
    pieces = parts(S, 0.02, 0.0, 0.96)
    lab = np.zeros((S, S), np.int32)
    for i, (poly, rgb) in enumerate(pieces): lab[mask(S, poly) > 0.5] = i + 1
    small = Image.fromarray(lab.astype(np.uint8)).resize((size, size), Image.NEAREST)
    L = np.asarray(small)
    img = np.zeros((size, size, 4), np.float32)
    pal = {1: (255, 200, 0), 2: (0, 0, 255), 3: (0, 160, 0), 4: (255, 0, 0)}
    for k, rgb in pal.items():
        m = L == k; img[m, :3] = np.array(rgb) / 255; img[m, 3] = 1
    # black outline (right and bottom, like 95's flag shadow)
    filled = L > 0
    out = np.zeros_like(filled)
    out[1:, :] |= filled[:-1, :]; out[:, 1:] |= filled[:, :-1]
    edge = out & ~filled
    img[edge, :3] = 0; img[edge, 3] = 1
    return img


def make_all(root, save_apxi):
    """root: the disc's APEX folder; save_apxi(rgba, path) from mkassets"""
    import os
    s32 = os.path.join(root, 'SYSTEM32'); logos = os.path.join(s32, 'LOGOS')
    os.makedirs(logos, exist_ok=True)
    save_apxi(aero(40), os.path.join(s32, 'ORB.AIM'))
    save_apxi(aero(40, True), os.path.join(s32, 'ORBHOT.AIM'))
    save_apxi(aero(128), os.path.join(s32, 'ORBBIG.AIM'))
    save_apxi(matte(128), os.path.join(s32, 'LOGO.AIM'))       # ApexOS 2003: the mark in matte plastic, like XP's flag
    fl = ((0x5F, 0xC8, 0xFF), (0x00, 0x5F, 0xD8))
    save_apxi(flat(48, grad=fl), os.path.join(logos, 'FLUENT.AIM'))
    save_apxi(flat(48, grad=((0x8A, 0xDA, 0xFF), (0x1A, 0x80, 0xF0))), os.path.join(logos, 'FLUENTH.AIM'))
    # black, for Fluent Light and Setup (the user's request): the Windows 11-style mark in black
    save_apxi(flat(48, mono=(24, 24, 28)), os.path.join(logos, 'FLUENTB.AIM'))
    save_apxi(flat(48, mono=(70, 74, 82)), os.path.join(logos, 'FLUENTBH.AIM'))
    save_apxi(flat(128, mono=(16, 16, 20)), os.path.join(s32, 'LOGOBLK.AIM'))
    save_apxi(flat(48, mono=(255, 255, 255)), os.path.join(logos, 'METRO.AIM'))
    save_apxi(flat(48, mono=(160, 220, 255)), os.path.join(logos, 'METROH.AIM'))
    save_apxi(matte(48, shadow=False), os.path.join(logos, 'LUNA.AIM'))
    save_apxi(classic(16), os.path.join(logos, 'CLASSIC.AIM'))


def apex97(size=128):
    """Apex99's logo, as Apex97 drew it on its start-up screen: the mark with a black outline, tilted a little,
       with a trail of outlined diamonds (orange, blue, green and gold) streaking away to its left"""
    S = size * 4
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    trail = [(255, 120, 40), (40, 160, 255), (40, 200, 90), (255, 210, 40)]
    k4 = S / 136 * 0.98                         # Apex97's 136-pixel mark, made this size
    mx, my = S * 0.30, S * 0.06
    for row in range(4):                        # smaller and fewer away from the mark
        for k in range(7 - row):
            sz = (7 - k) * k4
            if 7 - k < 2: continue
            cx, cy = mx + (18 - k * 15 - row * 4) * k4, my + (46 + row * 16 + k * 2) * k4
            if cx - sz < 0: continue
            d.polygon([(cx, cy - sz), (cx + sz, cy), (cx, cy + sz), (cx - sz, cy)], fill=(0, 0, 0, 255))
            e = 2 * k4
            d.polygon([(cx, cy - sz + e), (cx + sz - e, cy), (cx, cy + sz - e), (cx - sz + e, cy)], fill=trail[(row + k) % 4] + (255,))
    mk = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    md = ImageDraw.Draw(mk)
    M = S * 0.62
    def draw(ox, oy, colour=None):
        P = lambda pts: [(ox + x * M, oy + y * M) for x, y in pts]
        for poly, rgb in [(P([(0.22, 0.66), (0.80, 0.585), (0.83, 0.70), (0.19, 0.78)]), GOLD),
                          (P([(0.05, 0.95), (0.445, 0.20), (0.50, 0.31), (0.27, 0.95)]), BLUE),
                          (P([(0.555, 0.20), (0.95, 0.95), (0.73, 0.95), (0.50, 0.31)]), GREEN),
                          (P([(0.50, 0.00), (0.565, 0.095), (0.50, 0.19), (0.435, 0.095)]), RED)]:
            md.polygon(poly, fill=(colour or rgb) + (255,))
    bx, by, o = S * 0.34, S * 0.08, S * 0.016
    for dx, dy in [(-o, 0), (o, 0), (0, -o), (0, o), (-o, -o), (o, o), (-o, o), (o, -o)]:
        draw(bx + dx, by + dy, (0, 0, 0))
    draw(bx, by)
    mk = mk.rotate(-8, resample=Image.BICUBIC, center=(bx + M / 2, by + M / 2))
    im.alpha_composite(mk)
    a = np.asarray(im.resize((size, size), Image.LANCZOS)).astype(np.float32) / 255
    return a


def matte(size=128, shadow=True):
    """ApexOS 2003's logo: the four-piece mark moulded in matte plastic, like XP's flag is made of - softly rounded
       pieces lit from the top left with no shine, a gentle wave through them, a soft shadow under them and
       nothing behind (no box, no orb)"""
    from scipy import ndimage
    S = size * 4
    img = np.zeros((S, S, 4), np.float32)
    y, x = np.mgrid[0:S, 0:S].astype(np.float32) / S
    pieces = parts(S, 0.06, 0.05, 0.88)
    if shadow:
        sh = np.zeros((S, S), np.float32)
        for poly, rgb in parts(S, 0.075, 0.085, 0.88): sh = np.maximum(sh, mask(S, poly))
        sh = ndimage.gaussian_filter(sh, S / 45)
        over(img, (10, 20, 40), sh * 0.38)
    for poly, rgb in pieces:
        m = mask(S, poly)
        m = np.clip((ndimage.gaussian_filter(m, S / 90) - 0.5) * 6 + 0.5, 0, 1)       # softly rounded corners
        h = ndimage.gaussian_filter(m, S / 55)                                         # a moulded, pillowed surface
        gy, gx = np.gradient(h)
        k = S / 6.0
        nx, ny, nz = -gx * k, -gy * k, np.ones_like(h)
        nl = np.sqrt(nx * nx + ny * ny + nz * nz)
        lx, ly, lz = -0.45, -0.6, 0.66                                                 # light from the top left
        diff = np.clip((nx * lx + ny * ly + nz * lz) / nl, 0, 1)
        wave = 0.06 * np.sin((x * 1.6 + y * 0.9) * math.pi * 2)                       # the gentle wave of a flag
        c = np.array(rgb, np.float32) / 255
        shade_ = 0.62 + 0.42 * diff + wave
        shade_ = shade_ - 0.10 * y                                                     # darker towards the bottom
        col = np.clip(c[None, None] * shade_[..., None], 0, 1)
        grain = (np.random.RandomState(7).rand(S, S).astype(np.float32) - 0.5) * 0.025  # a fine matte grain
        col = np.clip(col + grain[..., None], 0, 1)
        img[..., :3] = img[..., :3] * (1 - m[..., None]) + col * m[..., None]
        img[..., 3] = np.maximum(img[..., 3], m)
    return finish(img, size)
