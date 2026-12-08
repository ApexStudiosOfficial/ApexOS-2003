#!/usr/bin/env python3
"""
mkassets.py - generates ApexOS boot-time resources.

  Fonts      -> APXF files (anti-aliased glyph atlases)
  Wallpaper  -> 24-bit BMP ("Aurora")
  Images     -> APXI files (premultiplied BGRA, used for cursor and start orb)
  Sounds     -> 16-bit PCM WAV (startup chime, click)

usage: mkassets.py <out-root>   (writes into <out-root>/APEX/...)
"""
import os, sys, math, struct, random
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

FONTDIR = '/usr/share/fonts/opentype/inter/'
MONOFONT = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'

EXTRA_CP = [0xA9, 0xAE, 0xB0, 0xB7, 0xD7, 0x2013, 0x2014, 0x2022, 0x2026,
            0x2190, 0x2191, 0x2192, 0x2193, 0x203A, 0x2713, 0x25B2, 0x25BC]


# ---------------------------------------------------------------- fonts
# the console and Notepad also want Latin-1 letters and the box-drawing lines used by "tree"
MONO_EXTRA_CP = list(range(0xA0, 0x100)) + [0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x251C, 0x2524,
                                            0x252C, 0x2534, 0x253C, 0x2550, 0x2551, 0x2588, 0x2591, 0x2592, 0x2593]


def make_font(path, size, out, extra=(), only=None):
    font = ImageFont.truetype(path, size)
    ascent, descent = font.getmetrics()
    cps = list(only) if only else list(range(32, 127))
    for cp in ([] if only else sorted(set(EXTRA_CP) | set(extra))):
        try:
            if font.getmask(chr(cp)).getbbox() is not None:
                cps.append(cp)
        except Exception:
            pass
    entries = []
    blob = bytearray()
    for cp in cps:
        ch = chr(cp)
        adv = int(round(font.getlength(ch) * 16))
        x0, y0, x1, y1 = font.getbbox(ch, anchor='ls')
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        off = len(blob)
        if w and h:
            im = Image.new('L', (w, h), 0)
            ImageDraw.Draw(im).text((-x0, -y0), ch, font=font, fill=255, anchor='ls')
            blob += im.tobytes()
        else:
            w = h = 0
        entries.append((cp, adv, x0, y0, w, h, off))
    hdr = struct.pack('<4sHHhhhH', b'APXF', 1, len(entries), ascent, descent,
                      ascent + descent + max(2, size // 6), size)
    tab = b''.join(struct.pack('<IhhhHHI', cp, adv, x0, y0, w, h, off)
                   for cp, adv, x0, y0, w, h, off in entries)
    with open(out, 'wb') as f:
        f.write(hdr + tab + bytes(blob))


# ---------------------------------------------------------------- images
def save_apxi(rgba, out, hot=(0, 0)):
    """rgba: float array HxWx4 straight alpha 0..1 -> premultiplied BGRA"""
    h, w = rgba.shape[:2]
    a = np.clip(rgba[..., 3], 0, 1)
    rgb = np.clip(rgba[..., :3], 0, 1) * a[..., None]
    bgra = np.zeros((h, w, 4), np.uint8)
    bgra[..., 0] = np.round(rgb[..., 2] * 255)
    bgra[..., 1] = np.round(rgb[..., 1] * 255)
    bgra[..., 2] = np.round(rgb[..., 0] * 255)
    bgra[..., 3] = np.round(a * 255)
    with open(out, 'wb') as f:
        f.write(struct.pack('<4sHHhh', b'APXI', w, h, hot[0], hot[1]))
        f.write(bgra.tobytes())


def pil_to_float(im):
    return np.asarray(im.convert('RGBA')).astype(np.float32) / 255.0


def over(dst, src):
    """straight-alpha 'over' compositing of float RGBA arrays"""
    sa = src[..., 3:4]
    da = dst[..., 3:4]
    oa = sa + da * (1 - sa)
    oc = (src[..., :3] * sa + dst[..., :3] * da * (1 - sa)) / np.maximum(oa, 1e-6)
    return np.concatenate([oc, oa], axis=-1)


def make_family_cursor(out, family):
    """Milestone 27: an arrow for each theme family (the shapes are ApexOS's own):
       fluent  rounder tip and corners, a wide soft shadow
       metro   crisp, flat white, no shadow
       luna    white with a firm grey drop shadow down and right
       classic 1-bit: no smoothing, no shadow, like a 90s pointer"""
    S = 4
    N = 32 * S
    if family == 'classic':
        img = np.zeros((32, 32, 4), np.float32)
        # draw the arrow at 1x with no anti-aliasing: outline black, fill white
        m = Image.new('L', (32, 32), 0)
        ImageDraw.Draw(m).polygon([(0, 0), (0, 16), (4, 12), (7, 19), (9, 18), (6, 11), (11, 11)], fill=255, outline=128)
        a = np.asarray(m)
        img[a > 0, 3] = 1.0
        img[a == 255, 0:3] = 1.0
        save_apxi(img, out, hot=(0, 0))
        return
    if family == 'fluent':
        pts = [(1, 1), (1, 20.5), (5.8, 16.2), (9.2, 23.6), (12.2, 22.3), (9.0, 15.2), (15.0, 15.0)]
    else:
        pts = [(1, 1), (1, 21), (5.6, 16.6), (9, 24.2), (12.4, 22.8), (9.2, 15.4), (15.6, 15.4)]
    pts = [((x + 0.5) * S, (y + 0.5) * S) for x, y in pts]
    shape = Image.new('L', (N, N), 0)
    ImageDraw.Draw(shape).polygon(pts, fill=255)
    if family == 'fluent':
        shape = shape.filter(ImageFilter.GaussianBlur(1.6 * S / 2)).point(lambda v: 255 if v > 110 else int(v * 255 / 110))
    outline = shape.filter(ImageFilter.MaxFilter(2 * S + 1 if family != 'fluent' else 2 * S + 3))
    small_fill = np.asarray(shape.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
    small_out = np.asarray(outline.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
    img = np.zeros((32, 32, 4), np.float32)
    if family == 'fluent':
        sh = outline.resize((32, 32), Image.LANCZOS)
        sh = Image.fromarray(np.roll(np.roll(np.asarray(sh), 2, 0), 1, 1)).filter(ImageFilter.GaussianBlur(2.4))
        img[..., 3] = np.asarray(sh).astype(np.float32) / 255 * 0.40
    elif family == 'luna':
        sh = Image.fromarray(np.roll(np.roll(np.asarray(outline.resize((32, 32), Image.LANCZOS)), 2, 0), 2, 1))
        img[..., 3] = np.asarray(sh).astype(np.float32) / 255 * 0.55
    border = np.zeros_like(img); border[..., 3] = np.clip(small_out, 0, 1)
    img = over(img, border)
    fill = np.zeros_like(img)
    fill[..., 0:3] = 1.0
    fill[..., 3] = np.clip(small_fill, 0, 1)
    img = over(img, fill)
    save_apxi(img, out, hot=(1, 1))


def make_cursor(out):
    S = 4
    N = 32 * S
    pts = [(1, 1), (1, 21), (5.6, 16.6), (9, 24.2), (12.4, 22.8), (9.2, 15.4), (15.6, 15.4)]
    pts = [((x + 0.5) * S, (y + 0.5) * S) for x, y in pts]
    shape = Image.new('L', (N, N), 0)
    ImageDraw.Draw(shape).polygon(pts, fill=255)
    outline = shape.filter(ImageFilter.MaxFilter(2 * S + 1))
    small_fill = np.asarray(shape.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
    small_out = np.asarray(outline.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
    shadow = outline.resize((32, 32), Image.LANCZOS)
    shadow = Image.fromarray(np.roll(np.roll(np.asarray(shadow), 2, 0), 1, 1))
    shadow = np.asarray(shadow.filter(ImageFilter.GaussianBlur(1.6))).astype(np.float32) / 255

    img = np.zeros((32, 32, 4), np.float32)
    img[..., 3] = shadow * 0.45                      # soft drop shadow
    border = np.zeros_like(img); border[..., 3] = small_out
    img = over(img, border)                          # black outline
    fill = np.zeros_like(img)
    yy = np.linspace(0, 1, 32)[:, None]
    fill[..., 0] = 1.0 - 0.06 * yy
    fill[..., 1] = 1.0 - 0.04 * yy
    fill[..., 2] = 1.0
    fill[..., 3] = np.clip(small_fill, 0, 1)
    img = over(img, fill)
    save_apxi(img, out, hot=(1, 1))


def make_orb(size, out, hover=False):
    S = 4
    N = size * S
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    cx = cy = (N - 1) / 2
    r0 = N / 2 - 1.5 * S
    nx = (x - cx) / r0
    ny = (y - cy) / r0
    r = np.sqrt(nx * nx + ny * ny)
    inside = np.clip((1.0 - r) * r0 / S + 0.5, 0, 1)

    deep = np.array([0.02, 0.20, 0.48])
    mid = np.array([0.05, 0.50, 0.85])
    t = np.clip((ny + 1) / 2, 0, 1)[..., None]
    col = deep * (1 - t) + mid * t
    glow_c = np.array([0.42, 1.0, 0.78]) if not hover else np.array([0.6, 1.0, 0.9])
    glow = np.exp(-((nx / 0.75) ** 2 + ((ny - 0.75) / 0.45) ** 2))[..., None]
    col = col + glow_c * glow * (0.85 if not hover else 1.15)
    col = col * (1 - 0.35 * np.clip((r - 0.75) / 0.25, 0, 1)[..., None])  # rim darkening
    if hover:
        col = col * 1.12 + 0.04
    img = np.zeros((N, N, 4), np.float32)
    img[..., :3] = np.clip(col, 0, 1)
    img[..., 3] = inside

    # Apex peak logo
    logo = Image.new('L', (N, N), 0)
    d = ImageDraw.Draw(logo)
    s = N / 40.0
    w = 3.4 * s
    peak = [(cx - 9.5 * s, cy + 7.5 * s), (cx, cy - 9 * s), (cx + 9.5 * s, cy + 7.5 * s)]
    d.line(peak, fill=255, width=int(w), joint='curve')
    d.line([(cx - 5.6 * s, cy + 2.6 * s), (cx + 5.6 * s, cy + 2.6 * s)], fill=255, width=int(w * 0.8))
    for p in (peak[0], peak[2]):
        d.ellipse([p[0] - w / 2, p[1] - w / 2, p[0] + w / 2, p[1] + w / 2], fill=255)
    logo_glow = np.asarray(logo.filter(ImageFilter.GaussianBlur(2.2 * s))).astype(np.float32) / 255
    logo = np.asarray(logo).astype(np.float32) / 255
    g = np.zeros_like(img); g[..., :3] = [0.75, 1.0, 1.0]; g[..., 3] = logo_glow * 0.7 * inside
    img = over(img, g)
    l = np.zeros_like(img); l[..., :3] = 1.0; l[..., 3] = logo * 0.97 * inside
    img = over(img, l)

    # top gloss
    gy = (ny + 0.42) / 0.52
    gx = nx / 0.80
    gr = np.sqrt(gx * gx + gy * gy)
    gloss_a = np.clip((1 - gr) * 6, 0, 1) * np.clip(0.75 - (ny + 0.95) * 0.75, 0.05, 0.75)
    gl = np.zeros_like(img); gl[..., :3] = 1.0; gl[..., 3] = gloss_a * inside
    img = over(img, gl)

    # thin outer ring
    ring = np.clip(1 - np.abs(r - 1.0) * r0 / (1.2 * S), 0, 1)
    rg = np.zeros_like(img); rg[..., :3] = [0.0, 0.10, 0.25]; rg[..., 3] = ring * 0.65
    img = over(img, rg)

    im = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8), 'RGBA')
    # premultiply before downscale to avoid dark fringes
    arr = np.asarray(im).astype(np.float32) / 255
    pm = arr.copy(); pm[..., :3] *= pm[..., 3:4]
    pm_im = Image.fromarray((pm * 255).astype(np.uint8), 'RGBA').resize((size, size), Image.LANCZOS)
    pm = np.asarray(pm_im).astype(np.float32) / 255
    a = pm[..., 3:4]
    straight = pm.copy()
    straight[..., :3] = np.where(a > 0, pm[..., :3] / np.maximum(a, 1e-6), 0)
    save_apxi(straight, out)



# ---------------------------------------------------------------- shell icons
ICON_SETS = False      # Milestone 29: also write the icon in each era's style (iconsets.py)


def _finish_icon(im, size, out):
    """im: RGBA PIL image at high resolution (straight alpha) -> APXI at size"""
    if ICON_SETS:
        import iconsets
        iconsets.write_variants(im, size, out, save_apxi)
    arr = np.asarray(im).astype(np.float32) / 255
    pm = arr.copy(); pm[..., :3] *= pm[..., 3:4]
    pm_im = Image.fromarray((pm * 255 + 0.5).astype(np.uint8), 'RGBA').resize((size, size), Image.LANCZOS)
    pm = np.asarray(pm_im).astype(np.float32) / 255
    a = pm[..., 3:4]
    st = pm.copy()
    st[..., :3] = np.where(a > 0, pm[..., :3] / np.maximum(a, 1e-6), 0)
    save_apxi(np.clip(st, 0, 1), out)


def _grad_fill(size, box, c0, c1, mask):
    """vertical gradient c0->c1 over box, cut by mask (L image)"""
    x0, y0, x1, y1 = box
    g = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(g)
    for y in range(int(y0), int(y1) + 1):
        t = (y - y0) / max(1, (y1 - y0))
        c = tuple(int(c0[i] + (c1[i] - c0[i]) * t) for i in range(4))
        d.line([(x0, y), (x1, y)], fill=c)
    out = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    out.paste(g, (0, 0), mask)
    return out


def _shadow(mask, size, off=(0, 3), blur=4, alpha=90):
    sh = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    m = mask.filter(ImageFilter.GaussianBlur(blur)).point(lambda v: v * alpha // 255)
    sh.paste((0, 0, 0, 255), (off[0], off[1]), m)
    return sh


def icon_folder(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    back = Image.new('L', (N, N), 0); d = ImageDraw.Draw(back)
    d.rounded_rectangle([3*s, 9*s, 45*s, 41*s], radius=3*s, fill=255)
    d.rounded_rectangle([3*s, 6*s, 20*s, 14*s], radius=2.5*s, fill=255)
    im = Image.alpha_composite(im, _shadow(back, N, (0, int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 6*s, 45*s, 41*s), (232, 178, 60, 255), (198, 140, 32, 255), back))
    paper = Image.new('L', (N, N), 0); ImageDraw.Draw(paper).rectangle([7*s, 11*s, 41*s, 30*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (7*s, 11*s, 41*s, 30*s), (255, 255, 255, 255), (232, 236, 240, 255), paper))
    front = Image.new('L', (N, N), 0)
    ImageDraw.Draw(front).polygon([(3*s, 18*s), (45*s, 18*s), (43.5*s, 41*s), (4.5*s, 41*s)], fill=255)
    front = front.filter(ImageFilter.GaussianBlur(s * 0.3))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 18*s, 45*s, 41*s), (255, 230, 140, 255), (244, 190, 70, 255), front))
    hl = Image.new('L', (N, N), 0); ImageDraw.Draw(hl).line([(4*s, 19*s), (44*s, 19*s)], fill=200, width=max(1, int(s)))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 230, 255), (255, 255, 230, 255), hl))
    return im


def icon_zip(N=256):
    """a compressed folder (Milestone 33): the folder, zipped down the front, with its pull tab"""
    im = icon_folder(N)
    s = N / 48
    z = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(z)
    x = 24 * s
    d.rectangle([x - 2.2*s, 18.5*s, x + 2.2*s, 41*s], fill=(70, 74, 82, 235))
    y = 19.5 * s
    k = 0
    while y < 40.5 * s:
        off = -1.6*s if k % 2 == 0 else 0.2*s
        d.rectangle([x + off, y, x + off + 1.4*s, y + 1.0*s], fill=(205, 210, 218, 255))
        y += 1.6 * s
        k += 1
    d.rounded_rectangle([x - 3.2*s, 20*s, x + 3.2*s, 29*s], radius=1.4*s, fill=(150, 156, 166, 255), outline=(60, 64, 72, 255), width=max(1, int(0.6*s)))
    d.rounded_rectangle([x - 2.0*s, 21.2*s, x + 2.0*s, 24.5*s], radius=0.8*s, fill=(236, 240, 246, 255))
    d.ellipse([x - 1.0*s, 25.5*s, x + 1.0*s, 27.5*s], fill=(60, 64, 72, 255))
    return Image.alpha_composite(im, z)


def icon_vpc(N=256):
    """Apex Internal PC (Milestone 34): a computer whose screen holds a window with another PC running in it"""
    im = icon_computer(N)
    s = N / 48
    w = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(w)
    # the window: a title bar and a dark screen
    d.rounded_rectangle([10*s, 10.5*s, 38*s, 29.5*s], radius=1.2*s, fill=(236, 240, 246, 255), outline=(30, 50, 80, 255), width=max(1, int(0.5*s)))
    d.rectangle([10.6*s, 11.1*s, 37.4*s, 14*s], fill=(40, 110, 200, 255))
    d.rectangle([12*s, 15*s, 36*s, 28*s], fill=(14, 18, 26, 255))
    # the PC inside it, small: its own monitor and stand
    d.rounded_rectangle([18*s, 16.5*s, 30*s, 24.2*s], radius=0.8*s, fill=(120, 128, 140, 255))
    d.rectangle([19*s, 17.4*s, 29*s, 23.3*s], fill=(250, 170, 40, 255))
    d.rectangle([20*s, 18.6*s, 24*s, 19.6*s], fill=(255, 240, 200, 255))
    d.rectangle([20*s, 20.6*s, 27*s, 21.4*s], fill=(255, 220, 150, 255))
    d.rectangle([22.8*s, 24.2*s, 25.2*s, 25.6*s], fill=(120, 128, 140, 255))
    d.rectangle([20.5*s, 25.6*s, 27.5*s, 26.6*s], fill=(150, 158, 170, 255))
    return Image.alpha_composite(im, w)


def icon_clock(N=256):
    """Date and Time (Milestone 36): a round clock face with a small calendar page behind it"""
    s = N / 48
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # the calendar page, top left
    d.rounded_rectangle([3*s, 4*s, 27*s, 28*s], radius=2*s, fill=(250, 252, 255, 255), outline=(120, 130, 150, 255), width=max(1, int(0.6*s)))
    d.rounded_rectangle([3*s, 4*s, 27*s, 10*s], radius=2*s, fill=(214, 60, 52, 255))
    d.rectangle([3*s, 8*s, 27*s, 10*s], fill=(214, 60, 52, 255))
    for r in range(3):
        for c in range(4):
            d.rectangle([6*s + c*5*s, 13*s + r*4.5*s, 8.6*s + c*5*s, 15.4*s + r*4.5*s], fill=(150, 160, 178, 255))
    # the clock, bottom right
    face = Image.new('L', (N, N), 0)
    ImageDraw.Draw(face).ellipse([15*s, 15*s, 45*s, 45*s], fill=255)
    im = Image.alpha_composite(im, _shadow(face, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (15*s, 15*s, 45*s, 45*s), (70, 150, 235, 255), (24, 90, 180, 255), face))
    d = ImageDraw.Draw(im)
    d.ellipse([18*s, 18*s, 42*s, 42*s], fill=(252, 253, 255, 255))
    cx, cy = 30*s, 30*s
    import math
    for k in range(12):
        a = k * math.pi / 6
        r0, r1 = (8.6 if k % 3 else 7.6) * s, 10.4 * s
        d.line([(cx + r0*math.sin(a), cy - r0*math.cos(a)), (cx + r1*math.sin(a), cy - r1*math.cos(a))],
               fill=(60, 70, 90, 255), width=max(1, int(0.8*s)))
    d.line([(cx, cy), (cx + 4.8*s, cy - 3.2*s)], fill=(30, 36, 48, 255), width=max(1, int(1.6*s)))
    d.line([(cx, cy), (cx - 1.2*s, cy - 8.4*s)], fill=(30, 36, 48, 255), width=max(1, int(1.1*s)))
    d.ellipse([cx - 1.2*s, cy - 1.2*s, cx + 1.2*s, cy + 1.2*s], fill=(214, 60, 52, 255))
    return im


def icon_ease(N=256):
    """Ease of Access (Milestone 37): a person, arms and legs out, in a blue circle"""
    s = N / 48
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    disc = Image.new('L', (N, N), 0)
    ImageDraw.Draw(disc).ellipse([3*s, 3*s, 45*s, 45*s], fill=255)
    im = Image.alpha_composite(im, _shadow(disc, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 3*s, 45*s, 45*s), (60, 150, 240, 255), (16, 84, 176, 255), disc))
    d = ImageDraw.Draw(im)
    w = (255, 255, 255, 255)
    d.ellipse([20.5*s, 8*s, 27.5*s, 15*s], fill=w)                                   # the head
    d.line([(11*s, 19*s), (37*s, 19*s)], fill=w, width=int(3.2*s))                  # the arms
    d.rectangle([21.4*s, 18*s, 26.6*s, 29*s], fill=w)                               # the body
    d.line([(22.5*s, 28*s), (16.5*s, 39.5*s)], fill=w, width=int(3.4*s))            # the legs
    d.line([(25.5*s, 28*s), (31.5*s, 39.5*s)], fill=w, width=int(3.4*s))
    return im


def icon_special_folder(kind, N=256):
    """a user folder: the folder with an emblem on its front (Desktop, Downloads, Documents...)"""
    im = icon_folder(N)
    s = N / 48
    cx, cy = 24 * s, 30 * s
    em = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(em)
    w = max(1, int(1.6 * s))
    if kind == 'desktop':
        d.rounded_rectangle([cx - 9*s, cy - 7*s, cx + 9*s, cy + 5*s], radius=1.5*s, fill=(50, 60, 80, 255))
        d.rectangle([cx - 7.5*s, cy - 5.5*s, cx + 7.5*s, cy + 3.5*s], fill=(80, 170, 250, 255))
        d.rectangle([cx - 1.5*s, cy + 5*s, cx + 1.5*s, cy + 8*s], fill=(60, 70, 90, 255))
        d.rectangle([cx - 5*s, cy + 8*s, cx + 5*s, cy + 9.5*s], fill=(60, 70, 90, 255))
    elif kind == 'downloads':
        d.ellipse([cx - 9*s, cy - 9*s, cx + 9*s, cy + 9*s], fill=(40, 160, 80, 255), outline=(20, 110, 50, 255), width=w)
        d.rectangle([cx - 2*s, cy - 6*s, cx + 2*s, cy + 1*s], fill=(255, 255, 255, 255))
        d.polygon([(cx - 6*s, cy), (cx + 6*s, cy), (cx, cy + 6.5*s)], fill=(255, 255, 255, 255))
    elif kind == 'documents':
        d.polygon([(cx - 7*s, cy - 10*s), (cx + 4*s, cy - 10*s), (cx + 8*s, cy - 6*s), (cx + 8*s, cy + 10*s), (cx - 7*s, cy + 10*s)],
                  fill=(255, 255, 255, 255), outline=(110, 130, 160, 255))
        for i in range(5):
            y = cy - 5*s + i * 3.2*s
            d.line([(cx - 4.5*s, y), (cx + 5.5*s, y)], fill=(90, 130, 200, 255), width=max(1, int(s)))
    elif kind == 'music':
        d.ellipse([cx - 9*s, cy + 2*s, cx - 2*s, cy + 8*s], fill=(40, 90, 200, 255))
        d.ellipse([cx + 2*s, cy - 1*s, cx + 9*s, cy + 5*s], fill=(40, 90, 200, 255))
        d.rectangle([cx - 3.6*s, cy - 9*s, cx - 2*s, cy + 5*s], fill=(40, 90, 200, 255))
        d.rectangle([cx + 7.4*s, cy - 12*s, cx + 9*s, cy + 2*s], fill=(40, 90, 200, 255))
        d.polygon([(cx - 3.6*s, cy - 9*s), (cx + 9*s, cy - 12*s), (cx + 9*s, cy - 8*s), (cx - 3.6*s, cy - 5*s)], fill=(40, 90, 200, 255))
    elif kind == 'pictures':
        d.rectangle([cx - 10*s, cy - 8*s, cx + 10*s, cy + 9*s], fill=(255, 255, 255, 255), outline=(120, 130, 150, 255))
        d.rectangle([cx - 8*s, cy - 6*s, cx + 8*s, cy + 7*s], fill=(120, 200, 250, 255))
        d.polygon([(cx - 8*s, cy + 7*s), (cx - 2*s, cy - 1*s), (cx + 3*s, cy + 4*s), (cx + 5*s, cy + 2*s), (cx + 8*s, cy + 7*s)], fill=(60, 160, 70, 255))
        d.ellipse([cx + 2*s, cy - 5*s, cx + 6*s, cy - 1*s], fill=(255, 210, 60, 255))
    elif kind == 'videos':
        d.rectangle([cx - 10*s, cy - 8*s, cx + 10*s, cy + 8*s], fill=(40, 44, 56, 255))
        for i in range(5):
            x = cx - 8.5*s + i * 4.2*s
            d.rectangle([x, cy - 7*s, x + 2*s, cy - 5.5*s], fill=(230, 230, 235, 255))
            d.rectangle([x, cy + 5.5*s, x + 2*s, cy + 7*s], fill=(230, 230, 235, 255))
        d.polygon([(cx - 3*s, cy - 4*s), (cx + 5*s, cy), (cx - 3*s, cy + 4*s)], fill=(255, 255, 255, 255))
    sh = em.split()[3]
    im = Image.alpha_composite(im, _shadow(sh, N, (0, int(1*s)), int(1.2*s), 90))
    return Image.alpha_composite(im, em)


def icon_document(N=256, lines=False):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    page = Image.new('L', (N, N), 0)
    ImageDraw.Draw(page).polygon([(10*s, 3*s), (31*s, 3*s), (39*s, 11*s), (39*s, 45*s), (10*s, 45*s)], fill=255)
    im = Image.alpha_composite(im, _shadow(page, N, (int(s), int(2*s)), int(2*s), 70))
    im = Image.alpha_composite(im, _grad_fill(N, (10*s, 3*s, 39*s, 45*s), (255, 255, 255, 255), (236, 240, 245, 255), page))
    d = ImageDraw.Draw(im)
    d.line([(10*s, 3*s), (31*s, 3*s), (39*s, 11*s), (39*s, 45*s), (10*s, 45*s), (10*s, 3*s)], fill=(150, 160, 175, 255), width=max(1, int(s * 0.8)))
    d.polygon([(31*s, 3*s), (31*s, 11*s), (39*s, 11*s)], fill=(214, 222, 232, 255), outline=(150, 160, 175, 255))
    if lines:
        for i, y in enumerate(range(17, 41, 4)):
            w = 23 if i % 3 != 2 else 15
            d.rounded_rectangle([14*s, y*s, (14 + w)*s, (y + 1.4)*s], radius=0.7*s, fill=(120, 150, 190, 255))
    return im


def icon_drive(N=256, cd=False):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    body = Image.new('L', (N, N), 0)
    ImageDraw.Draw(body).rounded_rectangle([3*s, 24*s, 45*s, 40*s], radius=3*s, fill=255)
    im = Image.alpha_composite(im, _shadow(body, N, (0, int(2*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 24*s, 45*s, 40*s), (236, 240, 244, 255), (160, 170, 182, 255), body))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([3*s, 24*s, 45*s, 40*s], radius=3*s, outline=(110, 120, 132, 255), width=max(1, int(s * 0.8)))
    d.rounded_rectangle([6*s, 33*s, 30*s, 36.5*s], radius=1.5*s, fill=(70, 80, 92, 255))
    d.ellipse([37*s, 32*s, 41*s, 36*s], fill=(40, 220, 120, 255) if not cd else (60, 170, 255, 255))
    if cd:
        disc = Image.new('L', (N, N), 0)
        ImageDraw.Draw(disc).ellipse([9*s, 2*s, 39*s, 32*s], fill=255)
        yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
        ang = np.arctan2(yy - 17*s, xx - 24*s)
        rgb = np.stack([0.75 + 0.25*np.sin(ang*2), 0.78 + 0.22*np.sin(ang*2 + 2.1), 0.85 + 0.15*np.sin(ang*2 + 4.2)], -1)
        rad = np.sqrt((yy - 17*s)**2 + (xx - 24*s)**2)
        a = (np.asarray(disc) / 255.0) * (rad > 3*s)
        layer = np.zeros((N, N, 4), np.float32); layer[..., :3] = rgb; layer[..., 3] = a
        im = Image.alpha_composite(im, Image.fromarray((layer * 255).astype(np.uint8), 'RGBA'))
        d = ImageDraw.Draw(im)
        d.ellipse([9*s, 2*s, 39*s, 32*s], outline=(140, 150, 165, 255), width=max(1, int(s * 0.7)))
        d.ellipse([21*s, 14*s, 27*s, 20*s], outline=(150, 160, 170, 255), width=max(1, int(s * 0.7)))
    return im


def icon_computer(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    mon = Image.new('L', (N, N), 0)
    ImageDraw.Draw(mon).rounded_rectangle([3*s, 5*s, 45*s, 35*s], radius=2.5*s, fill=255)
    im = Image.alpha_composite(im, _shadow(mon, N, (0, int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 5*s, 45*s, 35*s), (70, 76, 86, 255), (24, 28, 34, 255), mon))
    scr = Image.new('L', (N, N), 0); ImageDraw.Draw(scr).rectangle([6*s, 8*s, 42*s, 31*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (6*s, 8*s, 42*s, 31*s), (20, 90, 180, 255), (60, 200, 235, 255), scr))
    d = ImageDraw.Draw(im)
    d.arc([0*s, 14*s, 48*s, 44*s], 200, 340, fill=(140, 255, 220, 255), width=max(1, int(s * 1.2)))
    d.polygon([(19*s, 35*s), (29*s, 35*s), (31*s, 41*s), (17*s, 41*s)], fill=(120, 128, 140, 255))
    d.rounded_rectangle([12*s, 41*s, 36*s, 44*s], radius=1.5*s, fill=(150, 158, 170, 255))
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).polygon([(6*s, 8*s), (42*s, 8*s), (42*s, 14*s), (6*s, 22*s)], fill=70)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))
    return im


def icon_notepad(N=256):
    """a spiral-bound notepad with ruled lines and a pencil, like the classic Notepad icon"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    pad = Image.new('L', (N, N), 0)
    ImageDraw.Draw(pad).rounded_rectangle([8*s, 6*s, 38*s, 44*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(pad, N, (int(s), int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (8*s, 6*s, 38*s, 44*s), (255, 255, 255, 255), (232, 238, 246, 255), pad))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([8*s, 6*s, 38*s, 44*s], radius=2*s, outline=(130, 146, 168, 255), width=max(1, int(s * 0.8)))
    top = Image.new('L', (N, N), 0)
    ImageDraw.Draw(top).rounded_rectangle([8*s, 6*s, 38*s, 13*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (8*s, 6*s, 38*s, 13*s), (110, 180, 245, 255), (30, 100, 200, 255), top))
    d = ImageDraw.Draw(im)
    for i, y in enumerate(range(18, 42, 4)):
        d.line([(11*s, y*s), (35*s, y*s)], fill=(150, 185, 225, 255), width=max(1, int(s * 0.7)))
    d.line([(14*s, 14*s), (14*s, 43*s)], fill=(235, 140, 140, 255), width=max(1, int(s * 0.6)))
    for x in range(11, 37, 5):                     # spiral rings
        d.rounded_rectangle([x*s, 3.5*s, (x + 2)*s, 9.5*s], radius=1*s, fill=(170, 178, 190, 255), outline=(90, 98, 110, 255))
    # pencil, diagonal across the lower right
    pen = Image.new('RGBA', (N, N), (0, 0, 0, 0)); pd = ImageDraw.Draw(pen)
    pd.polygon([(30*s, 20*s), (34*s, 20*s), (34*s, 38*s), (32*s, 43*s), (30*s, 38*s)], fill=(250, 200, 50, 255),
               outline=(150, 100, 0, 255))
    pd.polygon([(30*s, 38*s), (34*s, 38*s), (32*s, 43*s)], fill=(240, 210, 170, 255), outline=(150, 100, 0, 255))
    pd.polygon([(31.3*s, 41.5*s), (32.7*s, 41.5*s), (32*s, 43*s)], fill=(40, 40, 40, 255))
    pd.rectangle([30*s, 17*s, 34*s, 20*s], fill=(230, 120, 140, 255), outline=(150, 70, 80, 255))
    pen = pen.rotate(-35, resample=Image.BICUBIC, center=(32*s, 30*s))
    im = Image.alpha_composite(im, pen)
    return im


def icon_cmd(N=256):
    """a console window: glass title strip, black screen, a prompt and a cursor"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    win = Image.new('L', (N, N), 0)
    ImageDraw.Draw(win).rounded_rectangle([3*s, 7*s, 45*s, 41*s], radius=2.5*s, fill=255)
    im = Image.alpha_composite(im, _shadow(win, N, (0, int(2*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 7*s, 45*s, 41*s), (120, 170, 220, 255), (40, 80, 140, 255), win))
    scr = Image.new('L', (N, N), 0); ImageDraw.Draw(scr).rectangle([6*s, 13*s, 42*s, 38*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (6*s, 13*s, 42*s, 38*s), (28, 30, 34, 255), (8, 8, 10, 255), scr))
    d = ImageDraw.Draw(im)
    w = max(1, int(s * 1.6))
    d.line([(10*s, 18*s), (15*s, 22*s), (10*s, 26*s)], fill=(210, 215, 222, 255), width=w, joint='curve')
    d.rectangle([18*s, 25*s, 26*s, 26.6*s], fill=(210, 215, 222, 255))
    d.rounded_rectangle([6*s, 8.5*s, 42*s, 11.5*s], radius=1*s, fill=(255, 255, 255, 70))
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).polygon([(6*s, 13*s), (42*s, 13*s), (42*s, 17*s), (6*s, 24*s)], fill=40)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))
    return im


def icon_mine(N=256):
    """a round black mine with spikes and a glossy highlight"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    cx, cy, r = 24*s, 25*s, 12*s
    spikes = Image.new('L', (N, N), 0); d = ImageDraw.Draw(spikes)
    for k in range(8):
        a = k * math.pi / 4
        x0, y0 = cx + math.cos(a) * 6*s, cy + math.sin(a) * 6*s
        x1, y1 = cx + math.cos(a) * 19*s, cy + math.sin(a) * 19*s
        d.line([(x0, y0), (x1, y1)], fill=255, width=int(3.2*s))
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
    im = Image.alpha_composite(im, _shadow(spikes, N, (0, int(2*s)), int(2*s), 90))
    body = _grad_fill(N, (0, cy - 19*s, N, cy + 19*s), (70, 74, 82, 255), (6, 6, 8, 255), spikes)
    im = Image.alpha_composite(im, body)
    hl = Image.new('L', (N, N), 0)
    ImageDraw.Draw(hl).ellipse([cx - 8*s, cy - 9*s, cx - 1*s, cy - 3*s], fill=220)
    hl = hl.filter(ImageFilter.GaussianBlur(1.2*s))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), hl))
    return im


def icon_setup(N=256):
    """Setup: a shiny disc dropping into a hard drive, with a green arrow"""
    im = icon_drive(N, cd=False)
    s = N / 48
    disc = Image.new('L', (N, N), 0)
    ImageDraw.Draw(disc).ellipse([10*s, 0*s, 34*s, 24*s], fill=255)
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    ang = np.arctan2(yy - 12*s, xx - 22*s)
    rgb = np.stack([0.75 + 0.25*np.sin(ang*2), 0.78 + 0.22*np.sin(ang*2 + 2.1), 0.85 + 0.15*np.sin(ang*2 + 4.2)], -1)
    rad = np.sqrt((yy - 12*s)**2 + (xx - 22*s)**2)
    a = (np.asarray(disc) / 255.0) * (rad > 2.5*s)
    layer = np.zeros((N, N, 4), np.float32); layer[..., :3] = rgb; layer[..., 3] = a
    im = Image.alpha_composite(im, _shadow(disc, N, (0, int(1.5*s)), int(1.5*s), 70))
    im = Image.alpha_composite(im, Image.fromarray((layer * 255).astype(np.uint8), 'RGBA'))
    d = ImageDraw.Draw(im)
    d.ellipse([10*s, 0*s, 34*s, 24*s], outline=(140, 150, 165, 255), width=max(1, int(s * 0.7)))
    arrow = [(36*s, 6*s), (42*s, 6*s), (42*s, 15*s), (46*s, 15*s), (39*s, 23*s), (32*s, 15*s), (36*s, 15*s)]
    d.polygon(arrow, fill=(60, 190, 70, 255), outline=(20, 110, 30, 255))
    return im


def icon_speaker(N=256):
    """a glossy loudspeaker with sound waves"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    body = Image.new('L', (N, N), 0)
    d = ImageDraw.Draw(body)
    d.rounded_rectangle([5*s, 17*s, 15*s, 31*s], radius=1.5*s, fill=255)
    d.polygon([(13*s, 17*s), (26*s, 7*s), (26*s, 41*s), (13*s, 31*s)], fill=255)
    im = Image.alpha_composite(im, _shadow(body, N, (0, int(2*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (5*s, 7*s, 26*s, 41*s), (150, 165, 185, 255), (60, 70, 88, 255), body))
    d = ImageDraw.Draw(im)
    hl = Image.new('L', (N, N), 0)
    ImageDraw.Draw(hl).polygon([(14*s, 18*s), (25*s, 9.5*s), (25*s, 22*s), (14*s, 24*s)], fill=90)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), hl))
    d = ImageDraw.Draw(im)
    for k, r in enumerate((7, 12, 17)):
        d.arc([26*s - r*s, 24*s - r*s, 26*s + r*s, 24*s + r*s], -50, 50, fill=(40, 150, 235, 255 - k * 40), width=int(2.6*s))
    return im


def icon_copy(N=256):
    """two pages with a green arrow from one to the other"""
    a = icon_document(N, lines=True)
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    small = a.resize((int(N * 0.72), int(N * 0.72)), Image.LANCZOS)
    im.alpha_composite(small, (0, 0))
    im.alpha_composite(small, (int(N * 0.28), int(N * 0.28)))
    d = ImageDraw.Draw(im)
    arrow = [(6*s, 30*s), (14*s, 30*s), (14*s, 26*s), (22*s, 33*s), (14*s, 40*s), (14*s, 36*s), (6*s, 36*s)]
    d.polygon(arrow, fill=(60, 190, 70, 255), outline=(20, 110, 30, 255))
    return im


def icon_msg(kind, N=256):
    """message box icons: error, warning, information, question"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 32
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    if kind == 'warn':
        tri = Image.new('L', (N, N), 0)
        ImageDraw.Draw(tri).polygon([(16*s, 1.5*s), (31*s, 29.5*s), (1*s, 29.5*s)], fill=255)
        tri = tri.filter(ImageFilter.GaussianBlur(s * 0.3))
        im = Image.alpha_composite(im, _shadow(tri, N, (0, int(s)), int(s), 70))
        im = Image.alpha_composite(im, _grad_fill(N, (0, 1.5*s, N, 29.5*s), (255, 232, 110, 255), (240, 165, 10, 255), tri))
        d = ImageDraw.Draw(im)
        d.polygon([(16*s, 1.5*s), (31*s, 29.5*s), (1*s, 29.5*s)], outline=(180, 110, 0, 255), width=int(s * 0.9))
        d.rounded_rectangle([14.4*s, 10*s, 17.6*s, 21*s], radius=1.4*s, fill=(40, 30, 0, 255))
        d.ellipse([14.3*s, 23*s, 17.7*s, 26.4*s], fill=(40, 30, 0, 255))
        return im
    top, bot = {'error': ((255, 120, 100), (190, 20, 10)), 'info': ((120, 180, 250), (20, 80, 200)),
                'question': ((120, 180, 250), (20, 80, 200))}[kind]
    circ = Image.new('L', (N, N), 0)
    ImageDraw.Draw(circ).ellipse([1*s, 1*s, 31*s, 31*s], fill=255)
    im = Image.alpha_composite(im, _shadow(circ, N, (0, int(s)), int(s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 1*s, N, 31*s), top + (255,), bot + (255,), circ))
    gl = Image.new('L', (N, N), 0)
    ImageDraw.Draw(gl).ellipse([5*s, 2.5*s, 27*s, 16*s], fill=120)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 2.5*s, N, 16*s), (255, 255, 255, 255), (255, 255, 255, 0), gl))
    d = ImageDraw.Draw(im)
    d.ellipse([1*s, 1*s, 31*s, 31*s], outline=tuple(int(c * 0.7) for c in bot) + (255,), width=int(s * 0.8))
    white = (255, 255, 255, 255)
    if kind == 'error':
        w = int(3.4 * s)
        d.line([(10.5*s, 10.5*s), (21.5*s, 21.5*s)], fill=white, width=w)
        d.line([(21.5*s, 10.5*s), (10.5*s, 21.5*s)], fill=white, width=w)
    elif kind == 'info':
        d.ellipse([14.2*s, 6.5*s, 17.8*s, 10.1*s], fill=white)
        d.rounded_rectangle([14.3*s, 12.5*s, 17.7*s, 25*s], radius=1*s, fill=white)
    else:
        font = ImageFont.truetype(FONTDIR + 'Inter-SemiBold.otf', int(22 * s))
        bb = d.textbbox((0, 0), '?', font=font)
        d.text((16*s - (bb[0] + bb[2]) / 2, 16.5*s - (bb[1] + bb[3]) / 2), '?', font=font, fill=white)
    return im


def _monitor(N, screen):
    """the computer icon's monitor with `screen(img, s, box)` painting the display area"""
    im = icon_computer(N)
    s = N / 48
    box = (6*s, 8*s, 42*s, 31*s)
    im = screen(im, s, box)
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).polygon([(6*s, 8*s), (42*s, 8*s), (42*s, 14*s), (6*s, 22*s)], fill=50)
    return Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))


def icon_display(N=256):
    def scr(im, s, b):
        d = ImageDraw.Draw(im)
        w = max(1, int(1.6 * s)); c = (255, 255, 255, 255)
        cx, cy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2
        d.line([(b[0] + 4*s, cy), (b[2] - 4*s, cy)], fill=c, width=w)
        d.line([(cx, b[1] + 3*s), (cx, b[3] - 3*s)], fill=c, width=w)
        for (x, y, dx, dy) in ((b[0] + 4*s, cy, 1, 0), (b[2] - 4*s, cy, -1, 0), (cx, b[1] + 3*s, 0, 1), (cx, b[3] - 3*s, 0, -1)):
            a = 3*s
            d.polygon([(x, y), (x + dx*a + dy*a, y + dy*a + dx*a), (x + dx*a - dy*a, y + dy*a - dx*a)], fill=c)
        return im
    return _monitor(N, scr)


def icon_scrsave(N=256):
    def scr(im, s, b):
        layer = Image.new('L', (N, N), 0); ImageDraw.Draw(layer).rectangle(b, fill=255)
        im = Image.alpha_composite(im, _grad_fill(N, b, (8, 12, 40, 255), (20, 40, 90, 255), layer))
        d = ImageDraw.Draw(im)
        rng = random.Random(4)
        for i in range(14):
            x = rng.uniform(b[0] + s, b[2] - s); y = rng.uniform(b[1] + s, b[3] - s); r = rng.uniform(0.4, 1.0) * s
            d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 255, 255, 230))
        d.ellipse([22*s, 12*s, 34*s, 24*s], outline=(150, 230, 255, 255), width=max(1, int(s)))
        return im
    return _monitor(N, scr)


def icon_taskbar(N=256):
    def scr(im, s, b):
        layer = Image.new('L', (N, N), 0); ImageDraw.Draw(layer).rectangle((b[0], b[3] - 6*s, b[2], b[3]), fill=255)
        im = Image.alpha_composite(im, _grad_fill(N, (b[0], b[3] - 6*s, b[2], b[3]), (40, 70, 110, 255), (10, 24, 44, 255), layer))
        d = ImageDraw.Draw(im)
        d.ellipse([b[0] + 1*s, b[3] - 5.5*s, b[0] + 6*s, b[3] - 0.5*s], fill=(80, 190, 255, 255), outline=(255, 255, 255, 255))
        for k in range(3):
            x = b[0] + 8*s + k * 7*s
            d.rounded_rectangle([x, b[3] - 5*s, x + 6*s, b[3] - 1*s], radius=0.8*s, fill=(255, 255, 255, 90))
        d.rounded_rectangle([b[0] + 8*s, b[1] + 3*s, b[0] + 26*s, b[1] + 14*s], radius=s, fill=(240, 246, 255, 230))
        return im
    return _monitor(N, scr)


def icon_palette(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    pal = Image.new('L', (N, N), 0); d = ImageDraw.Draw(pal)
    d.ellipse([3*s, 8*s, 45*s, 42*s], fill=255)
    d.ellipse([26*s, 28*s, 36*s, 38*s], fill=0)                 # the thumb hole
    im = Image.alpha_composite(im, _shadow(pal, N, (0, int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 8*s, 45*s, 42*s), (240, 214, 170, 255), (196, 150, 96, 255), pal))
    d = ImageDraw.Draw(im)
    for (x, y), c in zip(((11, 18), (19, 13), (29, 13), (37, 19), (12, 29)),
                         ((230, 40, 40), (250, 200, 30), (60, 180, 70), (40, 120, 230), (160, 60, 200))):
        d.ellipse([(x - 3.6)*s, (y - 3.6)*s, (x + 3.6)*s, (y + 3.6)*s], fill=c + (255,), outline=tuple(v // 2 for v in c) + (255,))
    return im


def icon_picture(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    fr = Image.new('L', (N, N), 0); ImageDraw.Draw(fr).rounded_rectangle([3*s, 7*s, 45*s, 41*s], radius=1.5*s, fill=255)
    im = Image.alpha_composite(im, _shadow(fr, N, (0, int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (3*s, 7*s, 45*s, 41*s), (250, 250, 250, 255), (215, 220, 228, 255), fr))
    sky = Image.new('L', (N, N), 0); ImageDraw.Draw(sky).rectangle([6*s, 10*s, 42*s, 38*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (6*s, 10*s, 42*s, 38*s), (40, 120, 220, 255), (150, 210, 250, 255), sky))
    d = ImageDraw.Draw(im)
    d.ellipse([32*s, 13*s, 38*s, 19*s], fill=(255, 236, 140, 255))
    hill = Image.new('L', (N, N), 0)
    ImageDraw.Draw(hill).polygon([(6*s, 38*s), (6*s, 29*s), (16*s, 23*s), (27*s, 30*s), (34*s, 26*s), (42*s, 31*s), (42*s, 38*s)], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (6*s, 23*s, 42*s, 38*s), (120, 210, 80, 255), (40, 130, 40, 255), hill))
    return im


def icon_taskmgr(N=256):
    def scr(im, s, b):
        layer = Image.new('L', (N, N), 0); ImageDraw.Draw(layer).rectangle(b, fill=255)
        im = Image.alpha_composite(im, _grad_fill(N, b, (0, 18, 0, 255), (0, 8, 0, 255), layer))
        d = ImageDraw.Draw(im)
        for gx in range(int(b[0]), int(b[2]), int(6 * s)):
            d.line([(gx, b[1]), (gx, b[3])], fill=(0, 90, 40, 255), width=max(1, int(s * 0.4)))
        for gy in range(int(b[1]), int(b[3]), int(6 * s)):
            d.line([(b[0], gy), (b[2], gy)], fill=(0, 90, 40, 255), width=max(1, int(s * 0.4)))
        pts = [(b[0] + 1*s, b[3] - 6*s), (b[0] + 8*s, b[3] - 10*s), (b[0] + 14*s, b[3] - 7*s), (b[0] + 21*s, b[3] - 17*s),
               (b[0] + 28*s, b[3] - 12*s), (b[2] - 1*s, b[3] - 19*s)]
        d.line(pts, fill=(60, 255, 60, 255), width=int(1.8 * s), joint='curve')
        return im
    return _monitor(N, scr)


def icon_users(N=256):
    """two people, the back one smaller: User Accounts"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    def person(im, cx, top, k, c0, c1):
        m = Image.new('L', (N, N), 0); d = ImageDraw.Draw(m)
        d.ellipse([(cx - 7*k)*s, top*s, (cx + 7*k)*s, (top + 14*k)*s], fill=255)
        d.rounded_rectangle([(cx - 12*k)*s, (top + 15*k)*s, (cx + 12*k)*s, (top + 34*k)*s], radius=9*k*s, fill=255)
        im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 70))
        return Image.alpha_composite(im, _grad_fill(N, (0, top*s, N, (top + 34*k)*s), c0, c1, m))
    im = person(im, 31, 6, 0.85, (150, 210, 120, 255), (40, 130, 40, 255))
    im = person(im, 19, 12, 1.0, (120, 190, 255, 255), (20, 80, 180, 255))
    return im


def icon_shield(N=256):
    """the administrator shield: blue and yellow quarters"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    pts = [(24*s, 3*s), (42*s, 9*s), (40*s, 28*s), (24*s, 45*s), (8*s, 28*s), (6*s, 9*s)]
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).polygon(pts, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 80))
    body = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(body)
    d.rectangle([0, 0, 24*s, 24*s], fill=(40, 110, 220, 255)); d.rectangle([24*s, 24*s, N, N], fill=(40, 110, 220, 255))
    d.rectangle([24*s, 0, N, 24*s], fill=(250, 200, 40, 255)); d.rectangle([0, 24*s, 24*s, N], fill=(250, 200, 40, 255))
    body.putalpha(m)
    im = Image.alpha_composite(im, body)
    ImageDraw.Draw(im).polygon(pts, outline=(30, 40, 70, 255), width=max(1, int(s)))
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).polygon([(24*s, 5*s), (40*s, 10*s), (39*s, 20*s), (8*s, 20*s), (8*s, 10*s)], fill=70)
    return Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))


def icon_garbage(full, N=256):
    """the Garbage Bin: a ribbed green can with a lid; full = paper peeking out"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    body = [(11*s, 14*s), (37*s, 14*s), (34*s, 44*s), (14*s, 44*s)]
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).polygon(body, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    if full:
        d = ImageDraw.Draw(im)
        d.polygon([(15*s, 15*s), (19*s, 4*s), (27*s, 7*s), (24*s, 16*s)], fill=(250, 250, 245, 255), outline=(150, 150, 140, 255))
        d.polygon([(22*s, 15*s), (29*s, 5*s), (35*s, 10*s), (31*s, 16*s)], fill=(235, 240, 250, 255), outline=(130, 140, 160, 255))
        d.ellipse([12*s, 8*s, 21*s, 16*s], fill=(245, 225, 160, 255), outline=(170, 140, 80, 255))
    # the can: left-to-right shading like a cylinder
    can = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    arr = np.zeros((N, N, 4), np.float32)
    xs = np.linspace(0, 1, N)[None, :]
    shade = 0.55 + 0.45 * np.sin(np.clip((xs * N - 11 * s) / (26 * s), 0, 1) * math.pi) ** 0.6
    base = np.array([60, 170, 110], np.float32)
    arr[..., :3] = base * shade[..., None] + (1 - shade[..., None]) * np.array([10, 60, 40])
    arr[..., 3] = 255
    can = Image.fromarray(arr.clip(0, 255).astype(np.uint8), 'RGBA')
    can.putalpha(m)
    im = Image.alpha_composite(im, can)
    d = ImageDraw.Draw(im)
    for k in range(5):                                  # ribs
        x0 = 15 + k * 4.5
        d.line([(x0*s, 18*s), ((x0 - 0.6 + k * 0.3)*s, 41*s)], fill=(20, 90, 55, 200), width=max(1, int(1.1*s)))
        d.line([((x0 + 1.1)*s, 18*s), ((x0 + 0.5 + k * 0.3)*s, 41*s)], fill=(150, 230, 180, 140), width=max(1, int(0.7*s)))
    d.polygon(body, outline=(15, 70, 45, 255))
    if not full:
        lid = [9*s, 10*s, 39*s, 15.5*s]
        d.rounded_rectangle(lid, radius=2*s, fill=(80, 190, 130, 255), outline=(15, 70, 45, 255), width=max(1, int(0.8*s)))
        d.rounded_rectangle([20*s, 7*s, 28*s, 11*s], radius=1.5*s, outline=(15, 70, 45, 255), width=max(1, int(1.2*s)))
        d.line([(11*s, 11.5*s), (37*s, 11.5*s)], fill=(190, 255, 215, 200), width=max(1, int(0.8*s)))
    else:
        d.rounded_rectangle([10*s, 13*s, 38*s, 16*s], radius=1.5*s, fill=(70, 180, 120, 255), outline=(15, 70, 45, 255))
    return im


def icon_paint(N=256):
    """a painter's palette with a brush"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); d = ImageDraw.Draw(m)
    d.ellipse([4*s, 8*s, 42*s, 42*s], fill=255)
    d.ellipse([22*s, 28*s, 32*s, 38*s], fill=0)             # thumb hole
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 8*s, N, 42*s), (240, 210, 160, 255), (190, 140, 80, 255), m))
    d = ImageDraw.Draw(im)
    for (x, y), c in zip(((12, 18), (20, 13), (30, 14), (36, 22), (11, 28)),
                         ((230, 40, 40), (250, 200, 30), (40, 170, 60), (40, 110, 230), (160, 60, 200))):
        d.ellipse([(x - 3.5)*s, (y - 3.5)*s, (x + 3.5)*s, (y + 3.5)*s], fill=c + (255,), outline=(90, 60, 30, 200))
    # the brush
    d.line([(26*s, 30*s), (44*s, 4*s)], fill=(150, 90, 40, 255), width=int(3*s))
    d.polygon([(23*s, 36*s), (25*s, 28*s), (29*s, 31*s)], fill=(40, 110, 230, 255))
    d.line([(25.5*s, 29*s), (28.5*s, 31.5*s)], fill=(200, 200, 210, 255), width=int(1.5*s))
    return im


def icon_cards(N=256):
    """two fanned playing cards: an ace of spades over a red back"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    def card(angle, face):
        c = Image.new('RGBA', (N, N), (0, 0, 0, 0))
        m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([12*s, 6*s, 36*s, 42*s], radius=3*s, fill=255)
        sh = _shadow(m, N, (int(1*s), int(1.5*s)), int(1.5*s), 90)
        if face:
            body = _grad_fill(N, (0, 6*s, N, 42*s), (255, 255, 255, 255), (235, 235, 230, 255), m)
        else:
            body = _grad_fill(N, (0, 6*s, N, 42*s), (220, 60, 60, 255), (150, 20, 30, 255), m)
        c = Image.alpha_composite(Image.alpha_composite(c, sh), body)
        d = ImageDraw.Draw(c)
        d.rounded_rectangle([12*s, 6*s, 36*s, 42*s], radius=3*s, outline=(60, 60, 70, 255), width=max(1, int(0.8*s)))
        if face:
            d.ellipse([17*s, 20*s, 25*s, 28*s], fill=(20, 20, 24, 255)); d.ellipse([23*s, 20*s, 31*s, 28*s], fill=(20, 20, 24, 255))
            d.polygon([(24*s, 12*s), (17.5*s, 23*s), (30.5*s, 23*s)], fill=(20, 20, 24, 255))
            d.polygon([(24*s, 25*s), (21*s, 33*s), (27*s, 33*s)], fill=(20, 20, 24, 255))
            d.text((14*s, 7*s), "A", fill=(20, 20, 24, 255))
        else:
            for k in range(-6, 10):
                d.line([((12 + k * 3)*s, 8*s), ((24 + k * 3)*s, 40*s)], fill=(255, 200, 200, 90), width=max(1, int(0.6*s)))
        return c.rotate(angle, resample=Image.BICUBIC, center=(24*s, 40*s))
    im = Image.alpha_composite(im, card(18, False))
    im = Image.alpha_composite(im, card(-8, True))
    return im


def icon_media(N=256):
    """Media Player: a glossy blue disc with a play triangle"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).ellipse([4*s, 4*s, 44*s, 44*s], fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 4*s, N, 44*s), (90, 190, 255, 255), (10, 60, 170, 255), m))
    d = ImageDraw.Draw(im)
    d.ellipse([4*s, 4*s, 44*s, 44*s], outline=(10, 40, 110, 255), width=max(1, int(1*s)))
    d.ellipse([9*s, 9*s, 39*s, 39*s], outline=(170, 225, 255, 120), width=max(1, int(1.2*s)))
    d.polygon([(19*s, 14*s), (35*s, 24*s), (19*s, 34*s)], fill=(255, 255, 255, 255))
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).ellipse([8*s, 6*s, 40*s, 24*s], fill=80)
    return Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))


def icon_pinball(N=256):
    """a silver ball in front of a red flipper and a blue bumper"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([4*s, 4*s, 44*s, 44*s], radius=7*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 4*s, N, 44*s), (60, 30, 120, 255), (12, 8, 40, 255), m))
    d = ImageDraw.Draw(im)
    for x, y in ((12, 10), (37, 14), (30, 8), (9, 30)): d.ellipse([x*s, y*s, (x + 1.2)*s, (y + 1.2)*s], fill=(255, 255, 255, 220))
    d.ellipse([22*s, 9*s, 36*s, 23*s], fill=(60, 150, 255, 255), outline=(200, 230, 255, 255), width=max(1, int(1*s)))
    d.ellipse([26*s, 12*s, 32*s, 17*s], fill=(230, 245, 255, 255))
    d.line([(8*s, 36*s), (24*s, 40*s)], fill=(230, 40, 60, 255), width=int(5*s))
    d.ellipse([6*s, 33.5*s, 11*s, 38.5*s], fill=(255, 210, 90, 255))
    b = Image.new('L', (N, N), 0); ImageDraw.Draw(b).ellipse([16*s, 20*s, 30*s, 34*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 20*s, N, 34*s), (250, 250, 255, 255), (110, 115, 130, 255), b))
    ImageDraw.Draw(im).ellipse([18.5*s, 22*s, 23*s, 26*s], fill=(255, 255, 255, 230))
    return im


def icon_photos(N=256):
    """Photos: a tilted photo print with mountains and a sun"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    card = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([6*s, 9*s, 42*s, 39*s], radius=2*s, fill=255)
    card = Image.alpha_composite(card, _shadow(m, N, (int(1*s), int(1.5*s)), int(2*s), 100))
    card = Image.alpha_composite(card, _grad_fill(N, (0, 9*s, N, 39*s), (255, 255, 255, 255), (230, 230, 235, 255), m))
    p = Image.new('L', (N, N), 0); ImageDraw.Draw(p).rectangle([9*s, 12*s, 39*s, 33*s], fill=255)
    card = Image.alpha_composite(card, _grad_fill(N, (0, 12*s, N, 33*s), (70, 160, 250, 255), (180, 225, 255, 255), p))
    d = ImageDraw.Draw(card)
    d.ellipse([29*s, 14*s, 35*s, 20*s], fill=(255, 220, 80, 255))
    d.polygon([(9*s, 33*s), (18*s, 21*s), (25*s, 29*s), (30*s, 24*s), (39*s, 33*s)], fill=(50, 140, 80, 255))
    d.polygon([(18*s, 21*s), (16*s, 24*s), (20*s, 24*s)], fill=(255, 255, 255, 255))
    return Image.alpha_composite(im, card.rotate(-8, resample=Image.BICUBIC, center=(24*s, 24*s)))


def icon_floppy(N=256):
    """a 3.5-inch floppy disk"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0)
    ImageDraw.Draw(m).polygon([(7*s, 7*s), (37*s, 7*s), (41*s, 11*s), (41*s, 41*s), (7*s, 41*s)], fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 7*s, N, 41*s), (70, 90, 130, 255), (30, 40, 70, 255), m))
    d = ImageDraw.Draw(im)
    d.polygon([(7*s, 7*s), (37*s, 7*s), (41*s, 11*s), (41*s, 41*s), (7*s, 41*s)], outline=(15, 20, 40, 255))
    d.rectangle([14*s, 7*s, 32*s, 18*s], fill=(205, 210, 220, 255), outline=(120, 125, 140, 255))
    d.rectangle([26*s, 9*s, 30*s, 16*s], fill=(60, 70, 90, 255))
    d.rectangle([11*s, 24*s, 37*s, 41*s], fill=(250, 250, 245, 255), outline=(170, 170, 160, 255))
    for k in range(3): d.line([(14*s, (29 + k * 4)*s), (34*s, (29 + k * 4)*s)], fill=(120, 150, 210, 255), width=max(1, int(0.8*s)))
    return im


def icon_usb(N=256):
    """a USB flash drive"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    body = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([16*s, 14*s, 32*s, 44*s], radius=3*s, fill=255)
    body = Image.alpha_composite(body, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    body = Image.alpha_composite(body, _grad_fill(N, (0, 14*s, N, 44*s), (90, 200, 120, 255), (30, 120, 60, 255), m))
    d = ImageDraw.Draw(body)
    d.rectangle([18*s, 3*s, 30*s, 14*s], fill=(215, 220, 228, 255), outline=(130, 135, 150, 255))
    d.rectangle([20.5*s, 6*s, 23*s, 9*s], fill=(80, 85, 100, 255)); d.rectangle([25*s, 6*s, 27.5*s, 9*s], fill=(80, 85, 100, 255))
    d.ellipse([22*s, 36*s, 26*s, 40*s], fill=(255, 210, 80, 255))
    return Image.alpha_composite(im, body.rotate(-30, resample=Image.BICUBIC, center=(24*s, 24*s)))


def icon_mouse(N=256):
    """a two-button mouse with its cable (Milestone 27's Mouse settings)"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([13*s, 12*s, 35*s, 44*s], radius=11*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 12*s, N, 44*s), (250, 251, 253, 255), (190, 196, 208, 255), m))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([13*s, 12*s, 35*s, 44*s], radius=11*s, outline=(90, 98, 115, 255), width=max(1, int(0.8*s)))
    d.line([(13*s, 25*s), (35*s, 25*s)], fill=(120, 128, 145, 255), width=max(1, int(0.7*s)))
    d.line([(24*s, 12*s), (24*s, 25*s)], fill=(120, 128, 145, 255), width=max(1, int(0.7*s)))
    d.rounded_rectangle([22.5*s, 15*s, 25.5*s, 21*s], radius=1.5*s, fill=(60, 120, 210, 255))
    d.line([(24*s, 12*s), (24*s, 7*s), (30*s, 3*s), (38*s, 4*s)], fill=(70, 78, 95, 255), width=max(1, int(1.2*s)))
    return im


def icon_cpanel(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    pn = Image.new('L', (N, N), 0); ImageDraw.Draw(pn).rounded_rectangle([4*s, 5*s, 44*s, 43*s], radius=4*s, fill=255)
    im = Image.alpha_composite(im, _shadow(pn, N, (0, int(2*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (4*s, 5*s, 44*s, 43*s), (110, 180, 245, 255), (20, 80, 170, 255), pn))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([4*s, 5*s, 44*s, 43*s], radius=4*s, outline=(10, 50, 120, 255), width=max(1, int(s * 0.8)))
    for k, (y, kx) in enumerate(((14, 30), (24, 16), (34, 26))):
        d.rounded_rectangle([10*s, (y - 1)*s, 38*s, (y + 1)*s], radius=s, fill=(10, 40, 90, 255))
        d.ellipse([(kx - 4)*s, (y - 4)*s, (kx + 4)*s, (y + 4)*s], fill=(250, 250, 250, 255), outline=(60, 90, 140, 255),
                  width=max(1, int(s * 0.7)))
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).rounded_rectangle([6*s, 6.5*s, 42*s, 20*s], radius=3*s, fill=70)
    return Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))


def icon_browser(N=256):
    """Apex Thundershock (Milestone 30): a storm-blue disc with a bolt of yellow lightning
    crackling across it"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    g = Image.new('L', (N, N), 0); ImageDraw.Draw(g).ellipse([5*s, 5*s, 43*s, 43*s], fill=255)
    im = Image.alpha_composite(im, _shadow(g, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 5*s, N, 43*s), (70, 92, 220, 255), (24, 20, 92, 255), g))
    # a ring of electric light round the rim
    ring = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    ImageDraw.Draw(ring).ellipse([6*s, 6*s, 42*s, 42*s], outline=(140, 200, 255, 200), width=max(1, int(1.2*s)))
    im = Image.alpha_composite(im, ring)
    # clouds of glow behind the bolt
    glow = Image.new('L', (N, N), 0); ImageDraw.Draw(glow).ellipse([14*s, 12*s, 36*s, 38*s], fill=150)
    glow = glow.filter(ImageFilter.GaussianBlur(5*s))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 230, 120, 255), (255, 230, 120, 255), glow))
    bolt = [(27*s, 6*s), (14*s, 26*s), (22.5*s, 26*s), (17*s, 43*s), (35*s, 19*s), (25.5*s, 19*s), (31*s, 6*s)]
    bm = Image.new('L', (N, N), 0); ImageDraw.Draw(bm).polygon(bolt, fill=255)
    im = Image.alpha_composite(im, _shadow(bm, N, (int(0.8*s), int(1.2*s)), int(1.2*s), 120))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 6*s, N, 43*s), (255, 248, 170, 255), (255, 170, 0, 255), bm))
    ImageDraw.Draw(im).line(bolt + [bolt[0]], fill=(150, 80, 0, 255), width=max(1, int(0.8*s)), joint='curve')
    sh = Image.new('L', (N, N), 0); ImageDraw.Draw(sh).polygon([(26*s, 8*s), (17*s, 24*s), (20*s, 24*s), (28.5*s, 8*s)], fill=150)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), sh))
    return im


def icon_network(N=256):
    """Network: a monitor with a globe badge"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([4*s, 7*s, 38*s, 31*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 7*s, N, 31*s), (90, 95, 110, 255), (40, 44, 55, 255), m))
    sc = Image.new('L', (N, N), 0); ImageDraw.Draw(sc).rectangle([7*s, 10*s, 35*s, 28*s], fill=255)
    im = Image.alpha_composite(im, _grad_fill(N, (0, 10*s, N, 28*s), (110, 200, 255, 255), (30, 110, 210, 255), sc))
    d = ImageDraw.Draw(im)
    d.rectangle([18*s, 31*s, 24*s, 36*s], fill=(80, 85, 100, 255))
    d.rounded_rectangle([12*s, 36*s, 30*s, 39*s], radius=s, fill=(70, 75, 90, 255))
    g = Image.new('L', (N, N), 0); ImageDraw.Draw(g).ellipse([26*s, 24*s, 46*s, 44*s], fill=255)
    im = Image.alpha_composite(im, _shadow(g, N, (0, int(1*s)), int(1.5*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 24*s, N, 44*s), (120, 220, 120, 255), (20, 130, 60, 255), g))
    d = ImageDraw.Draw(im)
    w = max(1, int(1*s))
    d.ellipse([26*s, 24*s, 46*s, 44*s], outline=(230, 255, 230, 200), width=w)
    d.ellipse([31*s, 24*s, 41*s, 44*s], outline=(230, 255, 230, 170), width=w)
    d.line([(26*s, 34*s), (46*s, 34*s)], fill=(230, 255, 230, 170), width=w)
    return im


def icon_admin(N=256):
    """Administrative Tools: a gear with a spanner across it"""
    import math
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    cx, cy = 20*s, 22*s
    pts = []
    for i in range(16):
        a = i * math.pi / 8
        r = 17*s if i % 2 == 0 else 12.5*s
        for da in (-0.17, 0.17):
            pts.append((cx + r * math.cos(a + da), cy + r * math.sin(a + da)))
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).polygon(pts, fill=255)
    ImageDraw.Draw(m).ellipse([cx - 5*s, cy - 5*s, cx + 5*s, cy + 5*s], fill=0)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 4*s, N, 40*s), (190, 200, 215, 255), (95, 105, 125, 255), m))
    d = ImageDraw.Draw(im)
    d.polygon(pts, outline=(60, 66, 80, 255), width=max(1, int(s)))
    # the spanner: a bar from bottom-right with an open jaw at the top-left end
    w = Image.new('L', (N, N), 0); dw = ImageDraw.Draw(w)
    dw.line([(24*s, 26*s), (43*s, 45*s)], fill=255, width=int(6*s))
    dw.ellipse([17*s, 17*s, 31*s, 31*s], fill=255)
    dw.polygon([(19*s, 19*s), (23*s, 15*s), (27*s, 19*s), (23*s, 23*s)], fill=0)
    im = Image.alpha_composite(im, _shadow(w, N, (0, int(1*s)), int(1.5*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 17*s, N, 45*s), (255, 190, 70, 255), (200, 110, 20, 255), w))
    return im


def icon_events(N=256):
    """Event Viewer: a log book with a warning triangle"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([7*s, 4*s, 37*s, 42*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 4*s, N, 42*s), (90, 130, 200, 255), (40, 70, 140, 255), m))
    d = ImageDraw.Draw(im)
    d.rectangle([11*s, 7*s, 35*s, 39*s], fill=(250, 250, 246, 255))
    for i in range(7):
        y = (11 + i * 4) * s
        d.rectangle([14*s, y, 32*s, y + 1.2*s], fill=(150, 160, 180, 255))
        d.ellipse([12*s, y - 0.4*s, 13.6*s, y + 1.6*s], fill=(80, 120, 190, 255))
    tri = [(33*s, 24*s), (45*s, 45*s), (21*s, 45*s)]
    tm = Image.new('L', (N, N), 0); ImageDraw.Draw(tm).polygon(tri, fill=255)
    im = Image.alpha_composite(im, _shadow(tm, N, (0, int(1*s)), int(1.5*s), 110))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 24*s, N, 45*s), (255, 225, 80, 255), (235, 160, 10, 255), tm))
    d = ImageDraw.Draw(im)
    d.polygon(tri, outline=(150, 90, 0, 255), width=max(1, int(s)))
    d.rectangle([32*s, 30*s, 34*s, 39*s], fill=(40, 30, 10, 255))
    d.rectangle([32*s, 41*s, 34*s, 43*s], fill=(40, 30, 10, 255))
    return im


def icon_security(N=256):
    """Apex Security: a green shield with a white tick"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    pts = [(24*s, 3*s), (42*s, 9*s), (40*s, 28*s), (24*s, 45*s), (8*s, 28*s), (6*s, 9*s)]
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).polygon(pts, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 80))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 3*s, N, 45*s), (90, 210, 110, 255), (20, 120, 50, 255), m))
    d = ImageDraw.Draw(im)
    d.polygon(pts, outline=(15, 80, 35, 255), width=max(1, int(s)))
    d.line([(15*s, 24*s), (22*s, 31*s), (34*s, 16*s)], fill=(255, 255, 255, 255), width=int(4.5*s), joint='curve')
    gl = Image.new('L', (N, N), 0); ImageDraw.Draw(gl).polygon([(24*s, 5*s), (40*s, 10*s), (39*s, 19*s), (8*s, 19*s), (8*s, 10*s)], fill=60)
    return Image.alpha_composite(im, _grad_fill(N, (0, 0, N, N), (255, 255, 255, 255), (255, 255, 255, 255), gl))


def _tower(im, N, s, x0, y0, x1, y1):
    """a server tower: a dark case with drive bays and status lights"""
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([x0, y0, x1, y1], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, y0, N, y1), (92, 104, 124, 255), (38, 44, 58, 255), m))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([x0, y0, x1, y1], radius=2*s, outline=(20, 24, 32, 255), width=max(1, int(s)))
    bh = (y1 - y0) / 7
    for i in range(3):
        by = y0 + bh * (0.8 + i * 1.25)
        d.rounded_rectangle([x0 + 2.5*s, by, x1 - 2.5*s, by + bh * 0.85], radius=max(1, int(s * 0.6)), fill=(26, 30, 40, 255))
        d.ellipse([x1 - 5.5*s, by + bh * 0.25, x1 - 3.8*s, by + bh * 0.25 + 1.7*s], fill=(80, 230, 120, 255) if i != 1 else (90, 180, 255, 255))
        d.rectangle([x0 + 4*s, by + bh * 0.38, x0 + 4*s + (x1 - x0) * 0.4, by + bh * 0.38 + 0.9*s], fill=(110, 120, 140, 255))
    for i in range(3):
        gy = y1 - (5 - i * 1.4) * s
        d.line([(x0 + 3*s, gy), (x1 - 3*s, gy)], fill=(70, 80, 98, 255), width=max(1, int(0.7*s)))
    return im


def icon_server(N=256):
    """Server Manager: a server tower with a blue badge"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    im = _tower(im, N, s, 11*s, 3*s, 33*s, 44*s)
    b = Image.new('L', (N, N), 0); ImageDraw.Draw(b).ellipse([27*s, 27*s, 45*s, 45*s], fill=255)
    im = Image.alpha_composite(im, _shadow(b, N, (0, int(1*s)), int(1.5*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 27*s, N, 45*s), (90, 180, 255, 255), (20, 90, 200, 255), b))
    d = ImageDraw.Draw(im)
    w = max(1, int(1.6*s))
    for k in range(3):
        y = (32 + k * 4) * s
        d.line([(31*s, y), (41*s, y)], fill=(255, 255, 255, 235), width=w)
    return im


def icon_sysadmin(N=256):
    """SysAdmin Console: a monitor showing a prompt, and a small tower beside it"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    im = _tower(im, N, s, 31*s, 8*s, 45*s, 42*s)
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([2*s, 10*s, 34*s, 34*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 10*s, N, 34*s), (200, 206, 216, 255), (120, 128, 142, 255), m))
    d = ImageDraw.Draw(im)
    d.rectangle([4.5*s, 12.5*s, 31.5*s, 31.5*s], fill=(14, 22, 36, 255))
    w = max(1, int(1.6*s))
    d.line([(8*s, 17*s), (12*s, 20*s), (8*s, 23*s)], fill=(90, 230, 140, 255), width=w)
    d.line([(14*s, 24*s), (21*s, 24*s)], fill=(90, 230, 140, 255), width=w)
    d.rectangle([15*s, 34*s, 21*s, 38*s], fill=(90, 96, 110, 255))
    d.rounded_rectangle([10*s, 38*s, 26*s, 41*s], radius=s, fill=(80, 86, 100, 255))
    return im


def icon_connect(N=256):
    """Apex Server Connect: a folder in front of a tower, joined by a green link"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    im = _tower(im, N, s, 26*s, 3*s, 44*s, 36*s)
    m = Image.new('L', (N, N), 0)
    dm = ImageDraw.Draw(m)
    dm.rounded_rectangle([3*s, 20*s, 14*s, 26*s], radius=s, fill=255)
    dm.rounded_rectangle([3*s, 23*s, 30*s, 44*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 20*s, N, 44*s), (255, 216, 110, 255), (230, 160, 40, 255), m))
    d = ImageDraw.Draw(im)
    w = max(1, int(2.2*s))
    d.line([(22*s, 33*s), (34*s, 33*s), (34*s, 37*s)], fill=(40, 170, 80, 255), width=w)
    d.ellipse([19*s, 30*s, 25*s, 36*s], fill=(60, 200, 100, 255), outline=(20, 110, 50, 255), width=max(1, int(s)))
    return im


def icon_pos(N=256):
    """Theater POS (Milestone 38): a cinema ticket, red with a torn stub, in front of a small till"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    # the till behind, top right
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([20*s, 6*s, 44*s, 30*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 6*s, N, 30*s), (110, 118, 134, 255), (54, 60, 74, 255), m))
    d = ImageDraw.Draw(im)
    d.rectangle([24*s, 10*s, 40*s, 17*s], fill=(120, 220, 150, 255))
    for k in range(3):
        d.rectangle([24*s + k*6*s, 20*s, 28*s + k*6*s, 23*s], fill=(200, 206, 216, 255))
    # the ticket
    m = Image.new('L', (N, N), 0)
    dm = ImageDraw.Draw(m)
    dm.rounded_rectangle([3*s, 18*s, 36*s, 42*s], radius=2*s, fill=255)
    for cy in (30*s,):
        dm.ellipse([0.5*s, cy - 3*s, 6*s, cy + 3*s], fill=0)
        dm.ellipse([33*s, cy - 3*s, 39*s, cy + 3*s], fill=0)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 18*s, N, 42*s), (236, 70, 70, 255), (170, 24, 40, 255), m))
    d = ImageDraw.Draw(im)
    for y in range(int(19*s), int(42*s), max(1, int(2.6*s))):     # the perforation
        d.rectangle([26*s, y, 26.8*s, y + 1.2*s], fill=(255, 230, 230, 255))
    d.rounded_rectangle([8*s, 24*s, 22*s, 27*s], radius=s, fill=(255, 240, 240, 255))
    d.rounded_rectangle([8*s, 31*s, 19*s, 33.5*s], radius=s, fill=(255, 200, 200, 255))
    d.rounded_rectangle([8*s, 36*s, 21*s, 38.5*s], radius=s, fill=(255, 200, 200, 255))
    d.polygon([(29*s, 26*s), (34*s, 30*s), (29*s, 34*s)], fill=(255, 235, 235, 255))   # a play mark on the stub
    return im


def icon_rdp(N=256):
    """Remote Desktop Connection (Milestone 38): two screens, the far one small, joined by a blue arrow"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    def screen(im, x0, y0, x1, y1, top, bottom):
        m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([x0, y0, x1, y1], radius=2*s, fill=255)
        im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
        im = Image.alpha_composite(im, _grad_fill(N, (0, y0, N, y1), (210, 216, 226, 255), (130, 138, 152, 255), m))
        d = ImageDraw.Draw(im)
        d.rectangle([x0 + 2*s, y0 + 2*s, x1 - 2*s, y1 - 2*s], fill=top)
        d.rectangle([x0 + 2*s, (y0 + y1) / 2, x1 - 2*s, y1 - 2*s], fill=bottom)
        return im
    im = screen(im, 22*s, 3*s, 45*s, 21*s, (90, 170, 240, 255), (40, 110, 200, 255))
    im = screen(im, 2*s, 18*s, 32*s, 41*s, (90, 170, 240, 255), (30, 90, 180, 255))
    d = ImageDraw.Draw(im)
    d.rectangle([14*s, 41*s, 20*s, 44*s], fill=(120, 128, 142, 255))
    d.rounded_rectangle([9*s, 44*s, 25*s, 46*s], radius=s, fill=(100, 108, 122, 255))
    w = max(1, int(2.4*s))
    d.line([(26*s, 26*s), (36*s, 26*s), (36*s, 22*s)], fill=(255, 255, 255, 255), width=w + int(1.6*s))
    d.line([(26*s, 26*s), (36*s, 26*s), (36*s, 22*s)], fill=(40, 200, 120, 255), width=w)
    d.polygon([(32*s, 23*s), (36*s, 18*s), (40*s, 23*s)], fill=(40, 200, 120, 255))
    return im


def icon_inventory(N=256):
    """System Inventory (Milestone 38): a clipboard with a checklist in front of a small computer"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([9*s, 5*s, 39*s, 44*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 5*s, N, 44*s), (196, 150, 96, 255), (140, 96, 50, 255), m))
    d = ImageDraw.Draw(im)
    d.rectangle([12*s, 10*s, 36*s, 41*s], fill=(252, 252, 248, 255))
    d.rounded_rectangle([17*s, 3*s, 31*s, 9*s], radius=s, fill=(150, 158, 172, 255), outline=(90, 96, 110, 255), width=max(1, int(0.6*s)))
    for k in range(4):
        y = 15*s + k*6.5*s
        d.rectangle([15*s, y, 18.5*s, y + 3.5*s], outline=(60, 120, 200, 255), width=max(1, int(0.7*s)))
        d.line([(15.6*s, y + 1.8*s), (16.8*s, y + 3*s), (18.6*s, y)], fill=(30, 160, 70, 255), width=max(1, int(0.9*s)))
        d.rectangle([21*s, y + 1*s, (33 - 3*(k % 2))*s, y + 2.4*s], fill=(150, 160, 176, 255))
    return im


def icon_policy(N=256):
    """Policy Editor (Milestone 38): a document with a blue shield and a tick on it"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([6*s, 3*s, 34*s, 42*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 90))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 3*s, N, 42*s), (255, 255, 255, 255), (222, 228, 236, 255), m))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([6*s, 3*s, 34*s, 42*s], radius=2*s, outline=(130, 140, 156, 255), width=max(1, int(0.7*s)))
    for k in range(5):
        d.rectangle([10*s, (9 + k*5)*s, (28 - 4*(k % 2))*s, (10.6 + k*5)*s], fill=(170, 180, 196, 255))
    m = Image.new('L', (N, N), 0)
    ImageDraw.Draw(m).polygon([(32*s, 20*s), (45*s, 24*s), (44*s, 34*s), (32*s, 45*s), (20*s, 34*s), (19*s, 24*s)], fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 110))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 20*s, N, 45*s), (80, 150, 240, 255), (30, 80, 180, 255), m))
    d = ImageDraw.Draw(im)
    d.line([(25.5*s, 32*s), (30*s, 37*s), (38.5*s, 27*s)], fill=(255, 255, 255, 255), width=max(1, int(2.4*s)))
    return im


def icon_classroom(N=256):
    """Classroom (Milestone 39): a green chalkboard with a mortarboard, over three small screens"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([3*s, 4*s, 45*s, 30*s], radius=2*s, fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 100))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 4*s, N, 30*s), (176, 120, 64, 255), (120, 76, 36, 255), m))
    d = ImageDraw.Draw(im)
    d.rectangle([5.5*s, 6.5*s, 42.5*s, 27.5*s], fill=(34, 98, 66, 255))
    # the mortarboard, in chalk
    w = max(1, int(1.1*s))
    d.polygon([(24*s, 9*s), (34*s, 13*s), (24*s, 17*s), (14*s, 13*s)], outline=(236, 240, 232, 255), width=w)
    d.line([(18*s, 15*s), (18*s, 20*s), (24*s, 23*s), (30*s, 20*s), (30*s, 15*s)], fill=(236, 240, 232, 255), width=w)
    d.line([(34*s, 13*s), (34*s, 20*s)], fill=(236, 240, 232, 255), width=w)
    # three screens
    for k in range(3):
        x0 = (4 + k * 14.5) * s
        m = Image.new('L', (N, N), 0); ImageDraw.Draw(m).rounded_rectangle([x0, 31*s, x0 + 12*s, 43*s], radius=1.5*s, fill=255)
        im = Image.alpha_composite(im, _shadow(m, N, (0, int(1*s)), int(1.5*s), 90))
        im = Image.alpha_composite(im, _grad_fill(N, (0, 31*s, N, 43*s), (210, 216, 226, 255), (130, 138, 152, 255), m))
        d = ImageDraw.Draw(im)
        d.rectangle([x0 + 1.5*s, 32.5*s, x0 + 10.5*s, 40*s], fill=(70, 150, 235, 255) if k != 1 else (230, 90, 70, 255))
        d.rectangle([x0 + 4.5*s, 43*s, x0 + 7.5*s, 45*s], fill=(110, 118, 132, 255))
    return im


def icon_mediacenter(N=256):
    """Apex Media Center: a round green button with a white play mark, like Media Center's"""
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    s = N / 48
    m = Image.new('L', (N, N), 0)
    ImageDraw.Draw(m).ellipse([3*s, 3*s, 45*s, 45*s], fill=255)
    im = Image.alpha_composite(im, _shadow(m, N, (0, int(1.5*s)), int(2*s), 110))
    im = Image.alpha_composite(im, _grad_fill(N, (0, 3*s, N, 45*s), (120, 220, 90, 255), (20, 120, 40, 255), m))
    g = Image.new('L', (N, N), 0)
    ImageDraw.Draw(g).ellipse([8*s, 5*s, 40*s, 24*s], fill=110)
    im = Image.alpha_composite(im, Image.merge('RGBA', (Image.new('L', (N, N), 255),) * 3 + (g,)))
    d = ImageDraw.Draw(im)
    d.ellipse([3*s, 3*s, 45*s, 45*s], outline=(15, 90, 30, 255), width=max(1, int(1.2*s)))
    d.polygon([(19*s, 14*s), (19*s, 34*s), (35*s, 24*s)], fill=(255, 255, 255, 255))
    return im


# ---------------------------------------------------------------- Apex99's own shell icons (Windows 2000's era)
# A beige computer with a CRT, a manila folder, a wire-mesh bin...: drawn at 48 units, shaded softly
# from the top left, dark edges - the look of their time. make_icons uses these for Apex99.
def _w2k_box(d, s, box, top, bottom, edge=(60, 60, 60, 255), r=0.0):
    x0, y0, x1, y1 = [v * s for v in box]
    n = max(1, int(y1 - y0))
    for i in range(n):
        t = i / max(1, n - 1)
        c = tuple(int(top[k] + (bottom[k] - top[k]) * t) for k in range(3)) + (255,)
        d.line([(x0, y0 + i), (x1, y0 + i)], fill=c)
    d.rectangle([x0, y0, x1, y1], outline=edge, width=max(1, int(s * 0.7)))


def w2k_computer(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im); s = N / 48
    # the case, behind, and the CRT in front
    _w2k_box(d, s, (27, 14, 45, 42), (236, 232, 214), (186, 180, 158))
    for k in range(3): d.line([(30*s, (32 + k * 2.2)*s), (42*s, (32 + k * 2.2)*s)], fill=(140, 134, 112, 255), width=max(1, int(s * 0.6)))
    d.rectangle([30*s, 18*s, 42*s, 20*s], fill=(120, 116, 100, 255))
    _w2k_box(d, s, (3, 6, 33, 32), (240, 236, 220), (192, 186, 164))
    _w2k_box(d, s, (6, 9, 30, 27), (30, 70, 140), (0, 128, 128), edge=(40, 40, 40, 255))
    d.polygon([(7*s, 10*s), (20*s, 10*s), (7*s, 18*s)], fill=(120, 170, 220, 120))
    d.polygon([(12*s, 32*s), (24*s, 32*s), (27*s, 36*s), (9*s, 36*s)], fill=(196, 190, 168, 255), outline=(60, 60, 60, 255))
    _w2k_box(d, s, (4, 37, 30, 42), (226, 222, 204), (176, 170, 148))
    d.ellipse([39*s, 38*s, 41*s, 40*s], fill=(40, 200, 60, 255))
    return im


def w2k_folder(N=256, page=False):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im); s = N / 48
    e = (90, 70, 10, 255); w = max(1, int(s * 0.7))
    d.polygon([(4*s, 10*s), (17*s, 10*s), (20*s, 13*s), (42*s, 13*s), (42*s, 38*s), (4*s, 38*s)], fill=(214, 172, 60, 255), outline=e)
    if page:
        _w2k_box(d, s, (10, 7, 36, 30), (255, 255, 255), (232, 232, 232), edge=(100, 100, 100, 255))
        for k in range(5): d.line([(13*s, (11 + k * 3.5)*s), (33*s, (11 + k * 3.5)*s)], fill=(60, 80, 160, 255), width=w)
    n = int(24 * s)
    for i in range(n):
        t = i / n
        y = 17*s + i
        x0 = 4*s - (t * 0) ; c = (int(255 - 20 * t), int(226 - 40 * t), int(120 - 50 * t), 255)
        d.line([(6*s + (1 - t) * -1.5*s, y), (46*s - t * 4*s, y)], fill=c)
    d.polygon([(4.5*s, 17*s), (46*s, 17*s), (42*s, 41*s), (3*s, 41*s)], outline=e, width=w)
    d.line([(6*s, 18.5*s), (44.5*s, 18.5*s)], fill=(255, 248, 200, 255), width=w)
    return im


def w2k_bin(N=256, full=False):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im); s = N / 48
    w = max(1, int(s * 0.7)); e = (50, 60, 70, 255)
    if full:
        for k, (x, y, c) in enumerate([(14, 6, (255, 255, 255)), (22, 4, (230, 230, 200)), (29, 7, (250, 250, 250)), (18, 9, (200, 220, 255))]):
            d.polygon([(x*s, y*s), ((x + 9)*s, (y - 1)*s), ((x + 10)*s, (y + 7)*s), ((x + 1)*s, (y + 8)*s)], fill=c + (255,), outline=(120, 120, 120, 255))
    d.ellipse([10*s, 9*s, 38*s, 15*s], fill=(150, 162, 176, 255), outline=e, width=w)
    d.polygon([(10*s, 12*s), (38*s, 12*s), (34*s, 43*s), (14*s, 43*s)], fill=(190, 200, 212, 140), outline=e)
    for k in range(9):
        x = 12*s + k * 3*s
        d.line([(x, 13*s), (14*s + k * 2.5*s, 43*s)], fill=(90, 104, 120, 255), width=w)
    for k in range(5):
        y = 17*s + k * 5.5*s
        t = (y / s - 12) / 31
        d.line([((10 + 4 * t)*s, y), ((38 - 4 * t)*s, y)], fill=(90, 104, 120, 255), width=w)
    d.ellipse([14*s, 41*s, 34*s, 45*s], outline=e, width=w)
    return im


def w2k_drive(N=256, kind='hdd'):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im); s = N / 48
    if kind == 'floppy':
        _w2k_box(d, s, (8, 6, 40, 42), (70, 70, 80), (30, 30, 36), edge=(0, 0, 0, 255))
        _w2k_box(d, s, (14, 6, 34, 18), (210, 214, 220), (160, 166, 176), edge=(40, 40, 40, 255))
        d.rectangle([27*s, 8*s, 31*s, 16*s], fill=(40, 40, 40, 255))
        _w2k_box(d, s, (12, 24, 36, 42), (250, 250, 250), (220, 220, 220), edge=(80, 80, 80, 255))
        for k in range(3): d.line([(15*s, (29 + k * 4)*s), (33*s, (29 + k * 4)*s)], fill=(60, 80, 160, 255), width=max(1, int(s * 0.6)))
        return im
    _w2k_box(d, s, (3, 22, 45, 38), (226, 222, 210), (170, 166, 150))
    d.line([(4*s, 23*s), (44*s, 23*s)], fill=(250, 248, 240, 255), width=max(1, int(s * 0.7)))
    if kind == 'cd':
        d.rectangle([7*s, 27*s, 33*s, 30*s], fill=(110, 106, 92, 255))
        d.ellipse([10*s, 4*s, 34*s, 28*s], fill=(214, 220, 232, 255), outline=(90, 96, 110, 255), width=max(1, int(s * 0.7)))
        for k, c in enumerate([(240, 160, 200), (160, 220, 240), (230, 230, 150)]):
            d.arc([(13 + k * 2)*s, (7 + k * 2)*s, (31 - k * 2)*s, (25 - k * 2)*s], 200, 300, fill=c + (255,), width=max(1, int(s)))
        d.ellipse([19.5*s, 13.5*s, 24.5*s, 18.5*s], fill=(250, 250, 250, 255), outline=(90, 96, 110, 255))
    else:
        d.rectangle([7*s, 30*s, 30*s, 33*s], fill=(110, 106, 92, 255))
    d.ellipse([38*s, 30*s, 41*s, 33*s], fill=(40, 200, 60, 255))
    return im


def w2k_network(N=256):
    im = w2k_computer(N).resize((N * 2 // 3, N * 2 // 3), Image.LANCZOS)
    out = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(out); s = N / 48
    d.ellipse([22*s, 2*s, 46*s, 26*s], fill=(40, 110, 200, 255), outline=(20, 40, 90, 255), width=max(1, int(s * 0.7)))
    for poly in ([(27, 9), (33, 6), (36, 11), (31, 16), (27, 14)], [(36, 16), (42, 14), (43, 20), (38, 23)]):
        d.polygon([(x*s, y*s) for x, y in poly], fill=(60, 170, 70, 255))
    d.line([(16*s, 34*s), (16*s, 44*s), (40*s, 44*s), (40*s, 26*s)], fill=(30, 30, 30, 255), width=max(1, int(s)))
    out.alpha_composite(im, (0, N // 3 - N // 16))
    return out


def w2k_cpanel(N=256):
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im); s = N / 48
    base = w2k_folder(N)
    im.alpha_composite(base)
    d = ImageDraw.Draw(im)
    _w2k_box(d, s, (12, 20, 26, 36), (240, 236, 220), (190, 184, 162))
    _w2k_box(d, s, (14, 22, 24, 30), (30, 70, 140), (0, 128, 128), edge=(40, 40, 40, 255))
    d.ellipse([28*s, 22*s, 40*s, 34*s], fill=(200, 60, 50, 255), outline=(60, 20, 20, 255), width=max(1, int(s * 0.7)))
    d.line([(34*s, 24*s), (34*s, 28*s)], fill=(255, 255, 255, 255), width=max(1, int(s)))
    d.polygon([(30*s, 36*s), (38*s, 30*s), (42*s, 34*s), (34*s, 40*s)], fill=(230, 200, 60, 255), outline=(80, 60, 10, 255))
    return im


W2K_ICONS = {'PC': w2k_computer, 'FOLDER': w2k_folder, 'FDOCS': lambda: w2k_folder(page=True), 'GARBAGE': w2k_bin,
             'GARBFULL': lambda: w2k_bin(full=True), 'HDD': w2k_drive, 'CD': lambda: w2k_drive(kind='cd'),
             'FLOPPY': lambda: w2k_drive(kind='floppy'), 'NETWORK': w2k_network, 'CPANEL': w2k_cpanel}


def make_icons(root):
    """Apex99's icons: every one its own drawing (w2kicons.py), at 48 and 16 pixels (the message box's at 32),
       written as the base and as the 256- and 16-colour sets"""
    global ICON_SETS
    import iconsets, w2kicons
    ICON_SETS = True
    iconsets.NATIVE = True
    os.makedirs(root, exist_ok=True)
    pairs = [('FOLDER', 'FOLDER16'), ('DOC', 'DOC16'), ('TXT', 'TXT16'), ('HDD', 'HDD16'), ('CD', 'CD16'), ('PC', 'PC16'),
             ('NOTE', 'NOTE16'), ('CMD', 'CMD16'), ('MINE', 'MINE16'), ('SETUP', 'SETUP16'), ('SPEAKER', 'SPEA16'),
             ('COPY', 'COPY16'), ('DISPLAY', 'DISP16'), ('SCRSAVE', 'SCRS16'), ('TASKBAR', 'TASK16'), ('PALETTE', 'PALE16'),
             ('PICTURE', 'PICT16'), ('CPANEL', 'CPAN16'), ('TASKMGR', 'TMGR16'), ('USERS', 'USERS16'), ('GARBAGE', 'GARB16'),
             ('GARBFULL', 'GARBF16'), ('PAINT', 'PAINT16'), ('CARDS', 'CARDS16'), ('MEDIA', 'MEDIA16'), ('PINBALL', 'PINB16'),
             ('PHOTOS', 'PHOT16'), ('FLOPPY', 'FLOP16'), ('USBDRV', 'USB16'), ('BROWSER', 'BROW16'), ('NETWORK', 'NET16'),
             ('ADMIN', 'ADMIN16'), ('EVENTS', 'EVENT16'), ('SECURE', 'SECUR16'), ('SERVER', 'SERV16'), ('SYSADMIN', 'SYSA16'),
             ('CONNECT', 'CONN16'), ('MEDIACTR', 'MCTR16'), ('MOUSE', 'MOUSE16'), ('ZIP', 'ZIP16'), ('VPC', 'VPC16'),
             ('DATETIME', 'DATE16'), ('EASE', 'EASE16'), ('POS', 'POS16'), ('RDP', 'RDP16'), ('INVENT', 'INVEN16'),
             ('POLICY', 'POLIC16'), ('CLASS', 'CLASS16'), ('FDESK', 'FDESK16'), ('FDOWN', 'FDOWN16'), ('FDOCS', 'FDOCS16'),
             ('FMUSIC', 'FMUS16'), ('FPICS', 'FPICS16'), ('FVIDS', 'FVIDS16'), ('SHIELD', 'SHLD16'),
             # Apex99: the applets that had none of their own
             ('KEYBD', 'KEYB16'), ('FONTS', 'FONTS16'), ('PRINTER', 'PRNT16'), ('GAMECTL', 'GAME16'), ('HARDWR', 'HARD16'),
             ('MAIL', 'MAIL16'), ('THEMES', 'THEM16'), ('SYSTEM', 'SYST16'), ('FOLDOPT', 'FOPT16')]
    # ApexOS 2003: the base icons are XP's style (xpicons.py, Kid's Toy's); the W2K sets (Classic Y2K's) are
    # still Apex99's drawings (w2kicons.py)
    import xpicons
    def both(name, size, leaf):
        out = os.path.join(root, leaf + '.AIM')
        iconsets.write_variants(w2kicons.draw(name, size), size, out, save_apxi)
        global ICON_SETS
        ICON_SETS = False
        _finish_icon(xpicons.draw(name, size), size, out)
        ICON_SETS = True
    for big, small in pairs:
        both(big, 48, big)
        both(big, 16, small)
    for name in ('MBERROR', 'MBWARN', 'MBINFO', 'MBQUEST'):
        both(name, 32, name)
    iconsets.NATIVE = False


# ---------------------------------------------------------------- wallpaper
def make_wallpaper(out, W=1024, H=768):
    rng = np.random.default_rng(7)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u = x / W
    v = y / H

    stops = [(0.00, (0.020, 0.090, 0.250)),
             (0.40, (0.030, 0.290, 0.600)),
             (0.72, (0.090, 0.560, 0.820)),
             (1.00, (0.330, 0.830, 0.930))]
    img = np.zeros((H, W, 3), np.float32)
    for i in range(len(stops) - 1):
        a0, c0 = stops[i]; a1, c1 = stops[i + 1]
        m = (v >= a0) & (v <= a1)
        t = ((v - a0) / (a1 - a0))[m][:, None]
        t = t * t * (3 - 2 * t)
        img[m] = np.array(c0) * (1 - t) + np.array(c1) * t

    def screen(base, add):
        return 1 - (1 - base) * (1 - np.clip(add, 0, 1))

    # sun bloom, upper right
    d = np.sqrt(((u - 0.80) * 1.33) ** 2 + (v - 0.10) ** 2)
    img = screen(img, np.exp(-(d / 0.30) ** 2)[..., None] * np.array([0.55, 0.85, 1.0]) * 0.55)
    img = screen(img, np.exp(-(d / 0.07) ** 2)[..., None] * np.array([0.9, 1.0, 1.0]) * 0.5)

    # light rays from the bloom
    ang = np.arctan2(v - 0.10, (u - 0.80) * 1.33)
    rays = (np.sin(ang * 23) * 0.5 + 0.5) ** 6 * (np.sin(ang * 7 + 1.3) * 0.5 + 0.5)
    img = screen(img, (rays * np.exp(-d / 0.55) * 0.16)[..., None] * np.array([0.7, 0.95, 1.0]))

    # aurora ribbons
    ribbons = [
        (0.58, 0.060, 2.1, 0.4, 0.025, 5.3, 1.7, 0.050, (0.35, 1.00, 0.80), 0.70),
        (0.63, 0.075, 1.6, 2.2, 0.030, 4.1, 0.3, 0.035, (0.40, 0.92, 1.00), 0.60),
        (0.69, 0.050, 2.6, 4.0, 0.020, 6.7, 2.9, 0.028, (0.85, 1.00, 1.00), 0.45),
        (0.52, 0.045, 1.2, 5.1, 0.015, 3.3, 4.4, 0.060, (0.20, 0.75, 1.00), 0.35),
    ]
    for y0, a1, k1, p1, a2, k2, p2, wdt, col, strength in ribbons:
        curve = y0 + a1 * np.sin(u * k1 * math.pi + p1) + a2 * np.sin(u * k2 * math.pi + p2)
        dd = (v - curve)
        body = np.exp(-(np.maximum(dd, 0) / wdt) ** 2) * np.exp(-(np.minimum(dd, 0) / (wdt * 0.35)) ** 2)
        edge = np.exp(-(dd / 0.0028) ** 2) * 0.9
        fade = np.clip(np.sin(u * math.pi) * 1.3, 0, 1)
        img = screen(img, ((body * strength + edge * strength * 0.8) * fade)[..., None] * np.array(col))

    # glossy hill glow along the bottom
    hill = 0.93 - 0.06 * np.cos((u - 0.3) * math.pi * 1.4)
    hd = v - hill
    img = screen(img, (np.exp(-(np.maximum(-hd, 0) / 0.05) ** 2) * (hd > -0.25))[..., None]
                 * np.array([0.30, 0.95, 0.70]) * 0.55)
    img = np.where((hd > 0)[..., None], img * 0.82 + np.array([0.02, 0.22, 0.20]) * 0.6, img)
    img = screen(img, np.exp(-(hd / 0.004) ** 2)[..., None] * np.array([0.7, 1.0, 0.9]) * 0.55)

    # bubbles
    for _ in range(34):
        bx = rng.uniform(0.02, 0.98) * W
        by = (rng.uniform(0.25, 0.98) ** 0.6) * H
        br = rng.uniform(6, 62) * (0.4 + by / H)
        x0, x1 = int(max(0, bx - br - 4)), int(min(W, bx + br + 4))
        y0_, y1 = int(max(0, by - br - 4)), int(min(H, by + br + 4))
        if x1 <= x0 or y1 <= y0_:
            continue
        sx = x[y0_:y1, x0:x1] - bx
        sy = y[y0_:y1, x0:x1] - by
        r = np.sqrt(sx * sx + sy * sy) / br
        inside = np.clip((1 - r) * br, 0, 1)
        body = inside * (0.05 + 0.20 * r ** 6)
        rim = np.exp(-((r - 0.97) / 0.035) ** 2) * (0.35 + 0.35 * np.clip(sy / br, 0, 1))
        hx, hy = sx / br + 0.38, sy / br + 0.42
        spec = np.exp(-((hx / 0.22) ** 2 + (hy / 0.13) ** 2)) * 0.85 * inside
        a = np.clip(body + rim + spec, 0, 1)[..., None]
        sub = img[y0_:y1, x0:x1]
        tint = np.array([0.85, 1.0, 1.0])
        img[y0_:y1, x0:x1] = screen(sub, a * tint)

    img += rng.normal(0, 0.6 / 255, img.shape)       # dither against banding
    img8 = (np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)
    Image.fromarray(img8, 'RGB').save(out, format='BMP')
    return img8


# ---------------------------------------------------------------- theme wallpapers
def _grad_v(H, W, stops):
    v = (np.arange(H, dtype=np.float32) / H)[:, None] * np.ones((1, W), np.float32)
    img = np.zeros((H, W, 3), np.float32)
    for i in range(len(stops) - 1):
        a0, c0 = stops[i]; a1, c1 = stops[i + 1]
        m = (v >= a0) & (v <= a1)
        t = ((v - a0) / (a1 - a0))[m][:, None]
        t = t * t * (3 - 2 * t)
        img[m] = np.array(c0) * (1 - t) + np.array(c1) * t
    return img


def _screen(base, add):
    return 1 - (1 - base) * (1 - np.clip(add, 0, 1))


def _bubbles(img, rng, count, ymin, tint=(0.85, 1.0, 1.0), rmin=6, rmax=60):
    H, W = img.shape[:2]
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    for _ in range(count):
        bx = rng.uniform(0.02, 0.98) * W
        by = (rng.uniform(ymin, 0.99) ** 0.7) * H
        br = rng.uniform(rmin, rmax) * (0.4 + by / H)
        x0, x1 = int(max(0, bx - br - 4)), int(min(W, bx + br + 4))
        y0, y1 = int(max(0, by - br - 4)), int(min(H, by + br + 4))
        if x1 <= x0 or y1 <= y0:
            continue
        sx = x[y0:y1, x0:x1] - bx; sy = y[y0:y1, x0:x1] - by
        r = np.sqrt(sx * sx + sy * sy) / br
        inside = np.clip((1 - r) * br, 0, 1)
        body = inside * (0.05 + 0.20 * r ** 6)
        rim = np.exp(-((r - 0.97) / 0.035) ** 2) * (0.35 + 0.35 * np.clip(sy / br, 0, 1))
        spec = np.exp(-(((sx / br + 0.38) / 0.22) ** 2 + ((sy / br + 0.42) / 0.13) ** 2)) * 0.85 * inside
        a = np.clip(body + rim + spec, 0, 1)[..., None]
        img[y0:y1, x0:x1] = _screen(img[y0:y1, x0:x1], a * np.array(tint))
    return img


def _save_bmp(img, out):
    img = img + np.random.default_rng(0).normal(0, 0.6 / 255, img.shape)
    Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGB').save(out, format='BMP')


def make_meadow(out, W=1024, H=768):
    """glossy green hills under a bright blue sky with soft clouds"""
    rng = np.random.default_rng(11)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H
    img = _grad_v(H, W, [(0, (0.10, 0.36, 0.80)), (0.45, (0.33, 0.62, 0.95)), (0.75, (0.70, 0.88, 1.0)), (1, (0.85, 0.95, 1.0))])
    # sun
    d = np.sqrt(((u - 0.22) * 1.33) ** 2 + (v - 0.16) ** 2)
    img = _screen(img, np.exp(-(d / 0.20) ** 2)[..., None] * np.array([1.0, 0.98, 0.85]) * 0.75)
    img = _screen(img, np.exp(-(d / 0.04) ** 2)[..., None] * 0.9)
    # clouds: soft blobs
    for _ in range(26):
        cx, cy = rng.uniform(0, 1), rng.uniform(0.08, 0.5)
        for k in range(6):
            ox, oy = cx + rng.normal(0, 0.035), cy + rng.normal(0, 0.012)
            rr = rng.uniform(0.02, 0.05)
            dd = ((u - ox) * 1.33) ** 2 / (rr * 1.9) ** 2 + (v - oy) ** 2 / rr ** 2
            img = _screen(img, np.exp(-dd * 2.2)[..., None] * 0.33)
    # two rolling hills
    for base, amp, k, ph, c_top, c_bot, gloss in (
            (0.66, 0.06, 1.3, 0.4, (0.45, 0.80, 0.22), (0.12, 0.45, 0.08), 0.45),
            (0.78, 0.05, 1.8, 2.6, (0.55, 0.88, 0.28), (0.18, 0.55, 0.10), 0.55)):
        hy = base - amp * np.sin(u * math.pi * k + ph) - 0.03 * np.sin(u * 7 + ph)
        inside = v >= hy
        t = np.clip((v - hy) / 0.35, 0, 1)[..., None]
        col = np.array(c_top) * (1 - t) + np.array(c_bot) * t
        edge = np.clip((v - hy) * H / 1.5, 0, 1)[..., None]
        img = img * (1 - edge) + col * edge
        sheen = np.exp(-((v - hy - 0.03) / 0.025) ** 2) * np.exp(-((u - 0.5 - ph * 0.05) / 0.35) ** 2)
        img = _screen(img, (sheen * gloss * inside)[..., None] * np.array([0.9, 1.0, 0.8]))
    _save_bmp(img, out)


def make_lagoon(out, W=1024, H=768):
    """underwater: teal light rays, caustics, rising bubbles"""
    rng = np.random.default_rng(23)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H
    img = _grad_v(H, W, [(0, (0.35, 0.90, 0.92)), (0.30, (0.05, 0.62, 0.70)), (0.75, (0.02, 0.32, 0.45)), (1, (0.01, 0.18, 0.30))])
    ang = np.arctan2(v + 0.3, u - 0.6)
    rays = (np.sin(ang * 40) * 0.5 + 0.5) ** 8 * (np.sin(ang * 13 + 1) * 0.5 + 0.5)
    img = _screen(img, (rays * np.exp(-v / 0.55) * 0.28)[..., None] * np.array([0.8, 1.0, 0.95]))
    caus = np.zeros((H, W), np.float32)
    for k in range(5):
        caus += np.sin(u * (18 + k * 7) + np.sin(v * (11 + k * 3) + k) * 2.2 + k * 1.7)
    caus = np.clip((caus / 5) ** 2 * 3 - 0.6, 0, 1) * np.exp(-v / 0.35)
    img = _screen(img, caus[..., None] * np.array([0.6, 1.0, 0.9]) * 0.35)
    # sandy glow at the bottom
    img = _screen(img, np.exp(-((1 - v) / 0.12) ** 2)[..., None] * np.array([0.5, 0.8, 0.6]) * 0.35)
    img = _bubbles(img, rng, 48, 0.15, tint=(0.8, 1.0, 1.0), rmin=3, rmax=34)
    _save_bmp(img, out)


def make_sunset(out, W=1024, H=768):
    """warm sky, low sun, glossy wave bands"""
    rng = np.random.default_rng(37)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H
    img = _grad_v(H, W, [(0, (0.20, 0.10, 0.36)), (0.35, (0.75, 0.25, 0.40)), (0.62, (1.0, 0.55, 0.25)), (1, (1.0, 0.82, 0.45))])
    d = np.sqrt(((u - 0.5) * 1.33) ** 2 + (v - 0.70) ** 2)
    img = _screen(img, np.exp(-(d / 0.35) ** 2)[..., None] * np.array([1.0, 0.75, 0.40]) * 0.6)
    img = _screen(img, np.exp(-(d / 0.07) ** 2)[..., None] * np.array([1.0, 0.95, 0.75]))
    for y0, a, k, ph, col, st in ((0.74, 0.03, 2.2, 0.3, (1.0, 0.90, 0.70), 0.55), (0.80, 0.04, 1.7, 1.9, (1.0, 0.70, 0.45), 0.5),
                                  (0.87, 0.03, 2.8, 4.0, (1.0, 0.85, 0.60), 0.45), (0.93, 0.025, 3.3, 2.2, (1.0, 0.95, 0.85), 0.4)):
        curve = y0 + a * np.sin(u * k * math.pi + ph)
        dd = v - curve
        band = np.exp(-(np.maximum(dd, 0) / 0.03) ** 2) * np.exp(-(np.minimum(dd, 0) / 0.006) ** 2)
        img = _screen(img, (band * st)[..., None] * np.array(col))
    img = _bubbles(img, rng, 18, 0.2, tint=(1.0, 0.92, 0.85), rmin=5, rmax=40)
    _save_bmp(img, out)


def make_midnight(out, W=1024, H=768):
    """night sky, stars, violet and green aurora"""
    rng = np.random.default_rng(51)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H
    img = _grad_v(H, W, [(0, (0.01, 0.01, 0.06)), (0.5, (0.04, 0.05, 0.18)), (1, (0.10, 0.08, 0.30))])
    for _ in range(420):
        sx, sy = rng.uniform(0, W), rng.uniform(0, H * 0.85)
        b = rng.uniform(0.2, 1.0) ** 3
        r = 1.2 if b > 0.5 else 0.8
        x0, x1, y0, y1 = int(max(0, sx - 3)), int(min(W, sx + 4)), int(max(0, sy - 3)), int(min(H, sy + 4))
        dd = ((x[y0:y1, x0:x1] - sx) ** 2 + (y[y0:y1, x0:x1] - sy) ** 2) / r ** 2
        img[y0:y1, x0:x1] = _screen(img[y0:y1, x0:x1], (np.exp(-dd) * b)[..., None] * np.array([0.9, 0.95, 1.0]))
    for y0, a1, k1, p1, wdt, col, st in ((0.40, 0.10, 1.4, 0.5, 0.12, (0.30, 1.0, 0.6), 0.55),
                                         (0.33, 0.08, 2.0, 2.0, 0.10, (0.65, 0.40, 1.0), 0.55),
                                         (0.48, 0.06, 2.6, 4.0, 0.06, (0.40, 0.75, 1.0), 0.4)):
        curve = y0 + a1 * np.sin(u * k1 * math.pi + p1)
        dd = v - curve
        curtain = np.exp(-(np.maximum(-dd, 0) / wdt) ** 2) * np.exp(-(np.maximum(dd, 0) / 0.01) ** 2)
        streak = 0.6 + 0.4 * np.sin(u * 140 + np.sin(u * 9) * 3) ** 2
        img = _screen(img, (curtain * streak * st)[..., None] * np.array(col))
    hill = 0.90 - 0.05 * np.cos(u * math.pi * 1.6)
    img = np.where((v > hill)[..., None], img * 0.25 + np.array([0.02, 0.02, 0.06]), img)
    img = _screen(img, np.exp(-((v - hill) / 0.004) ** 2)[..., None] * np.array([0.6, 0.6, 1.0]) * 0.5)
    _save_bmp(img, out)


def _cover(im, w, h):
    """scaled and cropped to fill w x h, like Fill in Desktop Background"""
    sw, sh = im.size
    s = max(w / sw, h / sh)
    im = im.resize((max(w, round(sw * s)), max(h, round(sh * s))), Image.LANCZOS)
    x, y = (im.size[0] - w) // 2, (im.size[1] - h) // 2
    return im.crop((x, y, x + w, y + h))


# the themes' pictures (assets/wallpapers, at most 1920x1080) -> \SystemRoot\WEB\<NAME>.JPG and THUMB<n>.AIM
THEME_WALLS = ['AURORA', 'MEADOW', 'LAGOON', 'SUNSET', 'MIDNIGHT', 'FLUENT', 'FLUENT', 'METROL', 'METROD',
               'LUNAB', 'LUNAG', 'LUNAS', None, 'ECO',        # in the order of ShThemes; None = Classic
               '', '', '', '', '', '', '',                     # 15-21: Apex Plus's (on its disc)
               'METRO15L', 'METRO15D']                         # Milestone 29


def make_theme_wallpapers(web):
    import shutil
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'wallpapers')
    os.makedirs(web, exist_ok=True)
    for i, n in enumerate(THEME_WALLS):
        out = os.path.join(web, 'THUMB%d.AIM' % (i + 1))
        if n == '': continue
        if n is None:
            im = Image.new('RGB', (160, 120), (0, 128, 128))          # Classic: the teal desktop
            d = ImageDraw.Draw(im)
            d.rectangle([24, 30, 136, 100], fill=(192, 192, 192), outline=(255, 255, 255))
            d.rectangle([27, 33, 133, 44], fill=(0, 0, 128))
            d.rectangle([0, 110, 160, 120], fill=(192, 192, 192))
        else:
            shutil.copyfile(os.path.join(src, n + '.jpg'), os.path.join(web, n + '.JPG'))
            im = _cover(Image.open(os.path.join(src, n + '.jpg')).convert('RGB'), 160, 120)
        arr = np.asarray(im).astype(np.float32) / 255
        save_apxi(np.concatenate([arr, np.ones((120, 160, 1), np.float32)], -1), out)
    # the boot screens' copy (a boot module, read before the picture codecs run): a BMP
    _cover(Image.open(os.path.join(src, 'AURORA.jpg')).convert('RGB'), 1024, 768).save(os.path.join(web, 'AURORA.BMP'), format='BMP')
    for old in ('MEADOW', 'LAGOON', 'SUNSET', 'MIDNIGHT', 'BLOOMD', 'BLOOML', 'METROL', 'METROD', 'LUNAB', 'LUNAG', 'LUNAS', 'CLASSIC'):
        q = os.path.join(web, old + '.BMP')
        if os.path.exists(q): os.remove(q)


def make_logon(path, W=2560, H=1600, seed=22):
    from scipy.ndimage import gaussian_filter
    """the Welcome screen's background (Milestone 22), drawn for 16:10 and cropped to fit any screen:
    deep blue, a fan of soft light rays rising from below the middle, a glassy swoosh of light across
    the lower third, a bloom of light behind the account picture, and a scatter of soft bokeh"""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u, v = x / W, y / H                                    # 0..1
    img = np.zeros((H, W, 3), np.float32)
    # base: navy at the top, a brighter cobalt band low in the middle, near black at the bottom
    top, mid, bot = np.array([0.012, 0.055, 0.15]), np.array([0.03, 0.22, 0.48]), np.array([0.008, 0.04, 0.11])
    t = np.clip(v / 0.72, 0, 1)[..., None]
    base = top * (1 - t) + mid * t
    t2 = np.clip((v - 0.72) / 0.28, 0, 1)[..., None]
    base = base * (1 - t2) + bot * t2
    img += base
    # the rays: a fan from a point below the bottom middle
    cx, cy = 0.5 * W, 1.18 * H
    ang = np.arctan2(y - cy, x - cx)                       # -pi..0 above
    dist = np.hypot(x - cx, y - cy) / H
    rays = np.zeros((H, W), np.float32)
    for k in range(34):
        a0 = -math.pi / 2 + rng.uniform(-0.62, 0.62)
        width = rng.uniform(0.004, 0.022)
        g = rng.uniform(0.25, 1.0)
        rays += g * np.exp(-((ang - a0) / width) ** 2)
    fall = np.clip(1.25 - dist, 0, 1) ** 1.6 * np.clip((dist - 0.25) / 0.35, 0, 1)
    # the swoosh: a broad glassy band of light curving across the lower third (the rays rise from it)
    curve = 0.85 - 0.13 * np.sin((u - 0.15) * math.pi * 0.95) + 0.05 * (u - 0.5) ** 2   # below the account controls
    above = 0.18 + 0.82 * np.clip((curve + 0.02 - v) / 0.06, 0, 1)
    rays = gaussian_filter(rays * fall * above, 6)
    img += rays[..., None] * np.array([0.10, 0.32, 0.55]) * 0.6
    d = (v - curve) / 0.045
    band = np.exp(-d ** 2) * (0.35 + 0.65 * np.exp(-((u - 0.62) / 0.42) ** 2))
    edge = np.exp(-((v - curve + 0.03) / 0.006) ** 2) * np.exp(-((u - 0.58) / 0.35) ** 2)   # its bright upper rim
    img += band[..., None] * np.array([0.05, 0.36, 0.60]) * 0.6
    img += edge[..., None] * np.array([0.55, 0.85, 1.0]) * 0.45
    curve2 = curve + 0.085 + 0.02 * np.sin(u * 7)
    band2 = np.exp(-((v - curve2) / 0.03) ** 2) * np.exp(-((u - 0.40) / 0.45) ** 2)
    img += band2[..., None] * np.array([0.02, 0.30, 0.42]) * 0.45
    # the bloom behind the account picture
    r = np.hypot((u - 0.5) * W / H, v - 0.42)
    img += (np.exp(-(r / 0.36) ** 2) * 0.22)[..., None] * np.array([0.25, 0.55, 1.0])
    img += (np.exp(-(r / 0.12) ** 2) * 0.10)[..., None] * np.array([0.6, 0.85, 1.0])
    # bokeh: soft discs, mostly along the swoosh
    bok = np.zeros((H, W, 3), np.float32)
    for k in range(70):
        bx = rng.uniform(0.02, 0.98)
        by = 0.85 - 0.13 * math.sin((bx - 0.15) * math.pi * 0.95) + rng.normal(0, 0.09)
        if rng.uniform() < 0.3: by = rng.uniform(0.05, 0.95)
        rad = rng.uniform(0.004, 0.022) * H
        x0, y0 = int(bx * W), int(by * H)
        R = int(rad * 1.6) + 2
        ys, xs = slice(max(0, y0 - R), min(H, y0 + R)), slice(max(0, x0 - R), min(W, x0 + R))
        dd = np.hypot(x[ys, xs] - x0, y[ys, xs] - y0) / rad
        disc = np.clip(1.15 - dd, 0, 1) ** 0.6 * (0.6 + 0.4 * np.clip(dd, 0, 1))   # a brighter rim
        col = np.array([0.35, 0.7, 1.0]) if rng.uniform() < 0.8 else np.array([0.5, 1.0, 0.95])
        bok[ys, xs] += disc[..., None] * col * rng.uniform(0.04, 0.16)
    img += gaussian_filter(bok, (2.5, 2.5, 0))
    # vignette and a whisper of grain (no banding on big screens)
    vig = 1 - 0.55 * np.clip(np.hypot((u - 0.5) * 1.3, (v - 0.45) * 1.1) - 0.25, 0, 1) ** 1.4
    img *= vig[..., None]
    img += rng.uniform(-0.5, 0.5, img.shape).astype(np.float32) / 255   # dither (no banding on big screens)
    img = 1 - np.exp(-img * 1.35)                          # soft highlights
    Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)).save(path, quality=92, optimize=True)


def make_thumbnail(bmp, out, w=160, h=120):
    im = Image.open(bmp).convert('RGB').resize((w, h), Image.LANCZOS)
    arr = np.asarray(im).astype(np.float32) / 255
    rgba = np.concatenate([arr, np.ones((h, w, 1), np.float32)], -1)
    save_apxi(rgba, out)


def make_resize_cursors(root):
    """double-headed arrows: horizontal, vertical, and both diagonals"""
    S = 4
    N = 32 * S
    base = Image.new('L', (N, N), 0)
    d = ImageDraw.Draw(base)
    c = N / 2
    L, hw, ah, aw = 12.5 * S, 1.6 * S, 5.5 * S, 5.0 * S    # half-length, shaft half-width, arrow head
    d.polygon([(c - L, c), (c - L + ah, c - aw), (c - L + ah, c - hw), (c + L - ah, c - hw), (c + L - ah, c - aw),
               (c + L, c), (c + L - ah, c + aw), (c + L - ah, c + hw), (c - L + ah, c + hw), (c - L + ah, c + aw)], fill=255)
    for name, angle in (('SIZEWE', 0), ('SIZENS', 90), ('SIZENWSE', -45), ('SIZENESW', 45)):
        shape = base.rotate(angle, resample=Image.BICUBIC, center=(c, c))
        outline = shape.filter(ImageFilter.MaxFilter(2 * S + 1))
        fill = np.asarray(shape.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
        ol = np.asarray(outline.resize((32, 32), Image.LANCZOS)).astype(np.float32) / 255
        img = np.zeros((32, 32, 4), np.float32)
        img[..., 3] = ol
        f = np.zeros_like(img); f[..., :3] = 1.0; f[..., 3] = fill
        img = over(img, f)
        save_apxi(img, os.path.join(root, name + '.AIM'), hot=(16, 16))


# ---------------------------------------------------------------- sounds
def write_wav(path, stereo, rate=44100):
    data = (np.clip(stereo, -1, 1) * 32767).astype('<i2')
    raw = data.tobytes()
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(raw)) + b'WAVE')
        f.write(b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 2, rate, rate * 4, 4, 16))
        f.write(b'data' + struct.pack('<I', len(raw)) + raw)


def reverb(sig, rate):
    out = np.zeros_like(sig)
    for delay_ms, g in ((29.7, 0.80), (37.1, 0.78), (41.1, 0.76), (43.7, 0.74)):
        dl = int(rate * delay_ms / 1000)
        buf = sig.copy()
        for i in range(dl, len(buf), dl):
            seg = buf[i - dl:i]
            end = min(i + dl, len(buf))
            buf[i:end] += seg[:end - i] * g
        out += buf * 0.25
    for delay_ms, g in ((5.0, 0.7), (1.7, 0.7)):
        dl = int(rate * delay_ms / 1000)
        y = np.zeros_like(out)
        for i in range(len(out)):
            xd = out[i - dl] if i >= dl else 0.0
            yd = y[i - dl] if i >= dl else 0.0
            y[i] = -g * out[i] + xd + g * yd
        out = y
    return out


def make_chime(path, rate=44100):
    """the Milestone 5-21 startup chime: now the ApexOS Original scheme's Logon sound"""
    dur = 4.6
    n = int(rate * dur)
    t = np.arange(n) / rate
    L = np.zeros(n); R = np.zeros(n)
    notes = [  # (start s, freq Hz, gain, pan -1..1, decay s)
        (0.00, 207.65, 0.55, -0.3, 2.6),
        (0.00, 103.83, 0.40, 0.0, 3.2),
        (0.14, 311.13, 0.42, 0.35, 2.4),
        (0.28, 415.30, 0.38, -0.45, 2.3),
        (0.42, 523.25, 0.34, 0.5, 2.2),
        (0.58, 622.25, 0.30, -0.2, 2.1),
        (0.80, 932.33, 0.22, 0.25, 2.2),
        (0.80, 1046.5, 0.12, -0.6, 1.8),
        (1.05, 1244.5, 0.10, 0.6, 1.6),
    ]
    for st, f, g, pan, dec in notes:
        tt = t - st
        m = tt >= 0
        env = np.zeros(n)
        te = tt[m]
        env[m] = (1 - np.exp(-te / 0.035)) * np.exp(-te / dec)
        tone = np.zeros(n)
        for det in (-0.0012, 0.0012):
            ph = 2 * math.pi * f * (1 + det) * tt
            tone += (np.sin(ph) + 0.28 * np.sin(2 * ph) * np.exp(-tt.clip(0) / 0.6)
                     + 0.10 * np.sin(3 * ph) * np.exp(-tt.clip(0) / 0.3))
        tone *= env * g * 0.5
        L += tone * (1 - pan) * 0.5
        R += tone * (1 + pan) * 0.5
    # airy shimmer swell
    rng = np.random.default_rng(3)
    noise = rng.normal(0, 1, n)
    k = np.exp(-np.linspace(-3, 3, 41) ** 2); k /= k.sum()
    hiss = noise - np.convolve(noise, k, mode='same')
    sw = np.exp(-((t - 0.9) / 0.5) ** 2) * 0.03
    L += hiss * sw; R += np.roll(hiss, 97) * sw
    wet_l = reverb(L * 0.6, rate); wet_r = reverb(R * 0.6, rate)
    L = L + wet_l * 0.55
    R = R + wet_r * 0.55
    fade = np.clip((dur - t) / 0.8, 0, 1)
    L *= fade; R *= fade
    peak = max(np.abs(L).max(), np.abs(R).max())
    st = np.stack([L, R], 1) / peak * 0.70
    write_wav(path, st, rate)


def make_startup(path, rate=44100):
    """ApexOS's own startup sound (Milestone 22), which no scheme replaces, like Windows 7's: a warm
    pad swells under a rising four-note bell motif (Ab, Eb, F, C over Db major 9), then opens out with
    a low bloom and a shimmer of high partials, about five and a half seconds"""
    dur = 5.6
    n = int(rate * dur)
    t = np.arange(n) / rate
    L = np.zeros(n); R = np.zeros(n)

    def add(sig, pan):
        nonlocal L, R
        L += sig * (1 - pan) * 0.5
        R += sig * (1 + pan) * 0.5

    def env(st, att, dec, hold=0.0):
        tt = t - st
        e = np.zeros(n)
        m = tt >= 0
        te = tt[m]
        e[m] = np.clip(te / att, 0, 1) ** 1.5 * np.exp(-np.clip(te - att - hold, 0, None) / dec)
        return e, tt

    # the pad: Db major 9, slightly detuned saw-ish partials, filtered soft, swelling in
    for f, g, pan in ((69.30, 0.30, 0.0), (138.59, 0.30, -0.3), (207.65, 0.26, 0.35), (349.23, 0.20, -0.5),
                      (523.25, 0.13, 0.5), (622.25, 0.10, -0.15)):
        e, tt = env(0.0, 1.1, 2.4, 0.9)
        tone = np.zeros(n)
        for det in (-0.003, 0.0, 0.003):
            ph = 2 * math.pi * f * (1 + det) * tt
            for h, hg in ((1, 1.0), (2, 0.35), (3, 0.16), (4, 0.07)):
                tone += np.sin(ph * h) * hg
        add(tone * e * g / 3, pan)

    # the motif: glassy bells, each a little brighter
    for st, f, g, pan in ((0.30, 415.30, 0.50, -0.45), (0.62, 622.25, 0.46, 0.4), (0.94, 698.46, 0.44, -0.2),
                          (1.36, 1046.50, 0.42, 0.3), (1.36, 523.25, 0.22, 0.0)):
        e, tt = env(st, 0.006, 1.6)
        ph = 2 * math.pi * f * tt
        bell = (np.sin(ph) + 0.42 * np.sin(2.76 * ph) * np.exp(-np.clip(tt, 0, None) / 0.5)
                + 0.20 * np.sin(5.4 * ph) * np.exp(-np.clip(tt, 0, None) / 0.2) + 0.12 * np.sin(2 * ph))
        add(bell * e * g, pan)

    # the bloom: a low Db swelling at the top of the motif, with a soft fifth
    for f, g in ((34.65, 0.34), (69.30, 0.30), (103.83, 0.16)):
        e, tt = env(1.36, 0.25, 1.9)
        add(np.sin(2 * math.pi * f * tt) * e * g, 0.0)

    # shimmer: high partials of the chord sparkling in and out after the motif
    rng = np.random.default_rng(22)
    for k in range(18):
        st = 1.45 + rng.uniform(0, 1.6)
        f = rng.choice([1396.9, 1661.2, 2093.0, 2489.0, 2793.8, 3322.4])
        e, tt = env(st, 0.02, 0.5)
        add(np.sin(2 * math.pi * f * tt) * e * 0.05, rng.uniform(-0.9, 0.9))

    wet_l = reverb(L * 0.6, rate); wet_r = reverb(R * 0.6, rate)
    L = L + wet_l * 0.6
    R = R + wet_r * 0.6
    fade = np.clip((dur - t) / 1.4, 0, 1) * np.clip(t / 0.02, 0, 1)
    L *= fade; R *= fade
    peak = max(np.abs(L).max(), np.abs(R).max())
    write_wav(path, np.stack([L, R], 1) / peak * 0.72, rate)


def make_click(path, rate=44100):
    n = int(rate * 0.045)
    t = np.arange(n) / rate
    rng = np.random.default_rng(1)
    s = np.sin(2 * math.pi * 1900 * t) * np.exp(-t / 0.006) * 0.5
    s += np.sin(2 * math.pi * 3800 * t) * np.exp(-t / 0.003) * 0.2
    s += rng.normal(0, 1, n) * np.exp(-t / 0.002) * 0.15
    s *= 0.45
    write_wav(path, np.stack([s, s], 1), rate)


def make_bubble(out, R=80):
    """a soap bubble for the Bubbles screen saver: clear middle, rainbow-tinted rim, two highlights"""
    N = 2 * R
    y, x = np.mgrid[0:N, 0:N].astype(np.float32) + 0.5
    dx, dy = (x - R) / R, (y - R) / R
    d = np.sqrt(dx * dx + dy * dy)
    edge = np.clip((1.0 - d) * R, 0, 1)                         # anti-aliased outline
    rim = np.clip((d - 0.55) / 0.45, 0, 1) ** 3
    ang = np.arctan2(dy, dx)
    rgb = np.stack([0.75 + 0.25 * np.sin(ang * 2 + d * 6), 0.80 + 0.20 * np.sin(ang * 2 + d * 6 + 2.1),
                    0.90 + 0.10 * np.sin(ang * 2 + d * 6 + 4.2)], -1)
    a = (0.06 + 0.75 * rim) * edge
    img = np.zeros((N, N, 4), np.float32)
    img[..., :3] = rgb
    img[..., 3] = a
    for cx, cy, r, s in ((-0.38, -0.45, 0.22, 0.95), (0.42, 0.50, 0.10, 0.5)):    # specular spots
        g = np.exp(-(((dx - cx) / r) ** 2 + ((dy - cy) / (r * 0.7)) ** 2)) * s * edge
        img[..., :3] = img[..., :3] * (1 - g[..., None]) + g[..., None]
        img[..., 3] = np.maximum(img[..., 3], g)
    save_apxi(img, out)


def make_user_pictures(root):
    """twenty account pictures (assets/userpics, square photos) -> USER1..20.AIM, 128x128 with rounded corners"""
    # ApexOS 2003: seventeen pictures drawn by tools/userpics2003.py (the drip first: everyone's to start with)
    import userpics2003
    N = 512
    m = Image.new('L', (N, N), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, N - 1, N - 1], radius=48, fill=255)
    for i, im in enumerate(userpics2003.pictures()):
        im = im.convert('RGB').resize((N, N), Image.LANCZOS).convert('RGBA')
        im.putalpha(m)
        _finish_icon(im, 128, os.path.join(root, 'USER%d.AIM' % (i + 1)))


def make_sample_pictures(out, web):
    """Sample Pictures for Photos and Paint: the wallpapers as JPEG and PNG, and an animated GIF"""
    os.makedirs(out, exist_ok=True)
    for src, dst, fmt in (('AURORA.JPG', 'AURORA.JPG', 'JPEG'), ('MEADOW.JPG', 'MEADOW.JPG', 'JPEG'),
                          ('LAGOON.JPG', 'LAGOON.PNG', 'PNG'), ('SUNSET.JPG', 'SUNSET.JPG', 'JPEG'),
                          ('FLUENT.JPG', 'BLOOM.PNG', 'PNG'), ('ECO.JPG', 'HILLS.JPG', 'JPEG')):
        p = os.path.join(web, src)
        if not os.path.exists(p): continue
        im = _cover(Image.open(p).convert('RGB'), 1024, 768)
        im.save(os.path.join(out, dst), fmt, **({'quality': 88} if fmt == 'JPEG' else {'optimize': True}))
    # an animated GIF: a glowing orb circling with a trail
    frames = []
    N = 24
    for k in range(N):
        im = Image.new('RGB', (240, 240), (8, 14, 40))
        d = ImageDraw.Draw(im)
        for j in range(8):
            a = (k - j * 0.6) / N * 2 * math.pi
            x, y = 120 + 70 * math.cos(a), 120 + 70 * math.sin(a)
            r = 18 - j * 2
            c = (int(80 + 170 * (1 - j / 8)), int(160 + 90 * (1 - j / 8)), 255)
            d.ellipse([x - r, y - r, x + r, y + r], fill=c)
        d.ellipse([105, 105, 135, 135], outline=(120, 180, 255), width=3)
        frames.append(im.convert('P', palette=Image.ADAPTIVE, colors=64))
    frames[0].save(os.path.join(out, 'ORBIT.GIF'), save_all=True, append_images=frames[1:], duration=60, loop=0)


WEB_EXTRA_CP = list(range(0xA0, 0x180)) + [0x2010, 0x2011, 0x2012, 0x2013, 0x2014, 0x2015, 0x2018, 0x2019, 0x201A,
    0x201C, 0x201D, 0x201E, 0x2020, 0x2021, 0x2022, 0x2026, 0x2030, 0x2032, 0x2033, 0x2039, 0x203A, 0x20AC, 0x2122,
    0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x21B5, 0x2212, 0x2248, 0x2260, 0x2264, 0x2265, 0x25B2, 0x25BA, 0x25BC,
    0x25C4, 0x25CF, 0x25CB, 0x25A0, 0x25A1, 0x2605, 0x2606, 0x2713, 0x2714, 0x2715, 0x2716, 0x2717, 0x2718, 0x00B7,
    0x0391, 0x0392, 0x0393, 0x0394, 0x03A0, 0x03A3, 0x03A9, 0x03B1, 0x03B2, 0x03B3, 0x03B4, 0x03B5, 0x03BB, 0x03BC,
    0x03C0, 0x03C3, 0x03C9]
WEB_SIZES = (10, 12, 13, 14, 16, 18, 20, 24, 32, 40, 48, 64)
WEB_BIG_CP = list(range(0xA0, 0x100)) + [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0x2122]


def compress_file(path):
    """APXZ-compress a file in place (boot/inc/apxlz.h's format; the kernel unpacks it)"""
    data = open(path, 'rb').read()
    out = bytearray(b'APXZ') + len(data).to_bytes(4, 'little')
    # greedy LZ with a hash of 4-byte strings: the decoder is what matters
    table = {}
    i = anchor = 0
    n = len(data)
    def put_len(v):
        while v >= 255:
            out.append(255); v -= 255
        out.append(v)
    while i + 12 <= n:
        key = data[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is None or i - cand > 65535:
            i += 1
            continue
        ln = 4
        while i + ln + 5 < n and data[cand + ln] == data[i + ln]:
            ln += 1
        lit = i - anchor
        tok = len(out); out.append(0)
        out[tok] = min(lit, 15) << 4
        if lit >= 15: put_len(lit - 15)
        out += data[anchor:i]
        off = i - cand
        out += bytes((off & 255, off >> 8))
        ml = ln - 4
        out[tok] |= min(ml, 15)
        if ml >= 15: put_len(ml - 15)
        i += ln
        anchor = i
    lit = n - anchor
    tok = len(out); out.append(min(lit, 15) << 4)
    if lit >= 15: put_len(lit - 15)
    out += data[anchor:]
    open(path, 'wb').write(out)


def make_web_fonts(p):
    """the browser's fonts: sans (Inter), serif (DejaVu Serif) and monospace (DejaVu Sans Mono),
    regular, bold, italic and bold italic, in the usual web sizes: APEX\\FONTS\\HTML\\<f><s><size>.FNT"""
    dv = '/usr/share/fonts/truetype/dejavu/'
    families = {
        'S': {'R': FONTDIR + 'Inter-Regular.otf', 'B': FONTDIR + 'Inter-Bold.otf',
              'I': FONTDIR + 'Inter-Italic.otf', 'X': FONTDIR + 'Inter-BoldItalic.otf'},
        'F': {'R': dv + 'DejaVuSerif.ttf', 'B': dv + 'DejaVuSerif-Bold.ttf',
              'I': dv + 'DejaVuSerif-Italic.ttf', 'X': dv + 'DejaVuSerif-BoldItalic.ttf'},
        'M': {'R': dv + 'DejaVuSansMono.ttf', 'B': dv + 'DejaVuSansMono-Bold.ttf'},
    }
    for fam, styles in families.items():
        for st, path in styles.items():
            for size in WEB_SIZES:
                if fam == 'M' and size > 16:
                    continue                 # code is small
                out = p('APEX', 'FONTS', 'HTML', '%s%s%d.FNT' % (fam, st, size))
                make_font(path, size, out, WEB_EXTRA_CP if size < 20 else WEB_BIG_CP)
                compress_file(out)


def main():
    root = sys.argv[1]
    def p(*parts):
        full = os.path.join(root, *parts)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        return full
    make_font(FONTDIR + 'Inter-Regular.otf', 13, p('APEX', 'FONTS', 'APXUI.FNT'))
    make_font(FONTDIR + 'Inter-SemiBold.otf', 13, p('APEX', 'FONTS', 'APXUIB.FNT'))
    make_font(FONTDIR + 'InterDisplay-Light.otf', 34, p('APEX', 'FONTS', 'APXDISP.FNT'))
    make_font(FONTDIR + 'Inter-Regular.otf', 11, p('APEX', 'FONTS', 'APXSMALL.FNT'))
    make_font(MONOFONT, 13, p('APEX', 'FONTS', 'APXMONO.FNT'), MONO_EXTRA_CP)
    # Milestone 26: drawn at their real size, not enlarged, for the lock screens' clock and the
    # login screens' big names and dates (read from \SystemRoot\FONTS when they're needed)
    make_font(FONTDIR + 'InterDisplay-Light.otf', 120, p('APEX', 'FONTS', 'APXCLOCK.FNT'), only=[ord(c) for c in ' 0123456789:'])
    make_font(FONTDIR + 'InterDisplay-Light.otf', 48, p('APEX', 'FONTS', 'APXLARGE.FNT'))
    make_web_fonts(p)
    make_cursor(p('APEX', 'CURSORS', 'ARROW.AIM'))
    for fam, name in (('fluent', 'ARROWFL'), ('metro', 'ARROWME'), ('luna', 'ARROWLU'), ('classic', 'ARROWCL')):
        make_family_cursor(p('APEX', 'CURSORS', name + '.AIM'), fam)
    import mklogo                                   # the orb and the logo in every style (Milestone 22)
    mklogo.make_all(os.path.join(root, 'APEX'), save_apxi)
    make_bubble(p('APEX', 'SYSTEM32', 'BUBBLE.AIM'))
    make_theme_wallpapers(os.path.join(root, 'APEX', 'WEB'))
    make_logon(p('APEX', 'WEB', 'LOGON.JPG'))
    make_resize_cursors(os.path.join(root, 'APEX', 'CURSORS'))
    make_startup(p('APEX', 'MEDIA', 'STARTUP.WAV'))         # ApexOS Original's (the boot module's), stored at 22.05 kHz
    import mkschemes
    mkschemes.halve_rate(p('APEX', 'MEDIA', 'STARTUP.WAV'))
    make_click(p('APEX', 'MEDIA', 'CLICK.WAV'))
    import oobemusic                                # ApexOS 2003: the OOBE's music
    oobemusic.make(p('APEX', 'MEDIA', 'OOBE.WAV'))
    import mksounds, tempfile
    chime = os.path.join(tempfile.mkdtemp(), 'CHIME.WAV')
    make_chime(chime)
    mksounds.make_all(os.path.join(root, 'APEX', 'MEDIA'), chime)
    import mkschemes                                # Milestone 38's schemes, each with its startup sound
    mkschemes.make(os.path.join(root, 'APEX', 'MEDIA'), ['APEX99'])     # Apex99: its own scheme
    import mkmusic
    make_sample_pictures(os.path.join(root, 'APEX', 'MEDIA', 'PICTURES'), os.path.join(root, 'APEX', 'WEB'))
    mkmusic.make_all(os.path.join(root, 'APEX', 'MEDIA', 'MUSIC'))
    make_icons(os.path.join(root, 'APEX', 'SYSTEM32', 'ICONS'))
    globals()['ICON_SETS'] = False
    make_user_pictures(os.path.join(root, 'APEX', 'SYSTEM32', 'ICONS'))
    print('mkassets: done')


if __name__ == '__main__':
    main()
