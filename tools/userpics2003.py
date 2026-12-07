"""userpics2003.py - ApexOS 2003's account pictures: seventeen original illustrations in the spirit of XP's picture
set (a drip of water, a suitcase covered in stickers, chess pieces, a football, a flying kick, a toy racing car, a
snowflake, a puppy, a cat's eye, a tropical fish, a rubber duck, a bass guitar, a rocket lift-off, a flower, an
aeroplane, a beach and an astronaut). Drawn here, not photographs: soft studio backgrounds, rounded shapes with
gentle shading. pictures() returns them as 512 x 512 PIL images, in order (the drip first: the default).
"""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

N = 512
SS = 2                      # supersampling: drawn at 1024, made 512
W = N * SS


def _lin(c0, c1, vertical=True, size=W):
    t = np.linspace(0, 1, size, dtype=np.float32)
    g = (np.array(c0, np.float32)[None] * (1 - t[:, None]) + np.array(c1, np.float32)[None] * t[:, None])
    a = np.repeat(g[:, None, :] if vertical else g[None, :, :], size, axis=1 if vertical else 0)
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), 'RGB')


def _radial(c_in, c_out, cx=0.5, cy=0.5, r=0.75, size=W):
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size
    t = np.clip(np.sqrt((x - cx) ** 2 + (y - cy) ** 2) / r, 0, 1)[..., None]
    a = np.array(c_in, np.float32) * (1 - t) + np.array(c_out, np.float32) * t
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), 'RGB')


def _sphere(img, cx, cy, r, base, light=(-0.45, -0.55), spec=0.0, hard=False):
    """a shaded ball (diffuse light from the top left; an optional highlight)"""
    x0, y0, x1, y1 = int(cx - r - 2), int(cy - r - 2), int(cx + r + 2), int(cy + r + 2)
    y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32)
    nx, ny = (x - cx) / r, (y - cy) / r
    d2 = nx * nx + ny * ny
    inside = np.clip((1 - np.sqrt(d2)) * r / 1.2, 0, 1)
    nz = np.sqrt(np.clip(1 - d2, 0, 1))
    lx, ly = light
    lz = math.sqrt(max(0, 1 - lx * lx - ly * ly))
    diff = np.clip(nx * lx + ny * ly + nz * lz, 0, 1)
    col = np.array(base, np.float32)[None, None] * (0.35 + 0.75 * diff[..., None])
    if spec:
        h = np.clip(nx * lx + ny * ly + nz * lz, 0, 1) ** 40 * spec
        col = col + 255 * h[..., None]
    col = np.clip(col, 0, 255)
    reg = np.asarray(img.crop((x0, y0, x1, y1))).astype(np.float32)
    out = reg * (1 - inside[..., None]) + col * inside[..., None]
    img.paste(Image.fromarray(out.astype(np.uint8), 'RGB'), (x0, y0))


def _blur_shadow(img, shape_fn, blur=30, alpha=0.35, offset=(0, 20)):
    m = Image.new('L', img.size, 0)
    shape_fn(ImageDraw.Draw(m))
    m = m.filter(ImageFilter.GaussianBlur(blur))
    dark = Image.new('RGB', img.size, (0, 0, 0))
    m2 = Image.new('L', img.size, 0)
    m2.paste(m.point(lambda v: int(v * alpha)), offset)
    img.paste(dark, (0, 0), m2)


def _font(size, bold=True):
    for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf' if bold else '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
              '/usr/share/fonts/TTF/DejaVuSans-Bold.ttf'):
        try:
            return ImageFont.truetype(p, size)
        except OSError:
            pass
    return ImageFont.load_default()


def _done(img):
    return img.resize((N, N), Image.LANCZOS)


# ---------------------------------------------------------------- the pictures
def drip():
    img = _radial((60, 230, 170), (0, 120, 80), 0.5, 0.42, 0.9)
    d = ImageDraw.Draw(img)
    cx, cy = W // 2, int(W * 0.66)
    for k in range(7, 0, -1):                                   # ripples: dark and light rings, flattened
        rx, ry = 60 + k * 62, 16 + k * 17
        d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], outline=(0, 70, 40), width=14)
        d.ellipse([cx - rx + 10, cy - ry + 6, cx + rx - 10, cy + ry - 2], outline=(150, 255, 210), width=6)
    d.polygon([(cx - 70, cy), (cx, cy - 170), (cx + 70, cy)], fill=(0, 90, 55))       # the splash crown rising
    _sphere(img, cx, cy - 210, 38, (120, 240, 200), spec=0.9)     # the drop leaving the crown
    _sphere(img, cx, int(W * 0.34), 46, (130, 245, 210), spec=1.0)  # the drop falling
    return _done(img)


def suitcase():
    img = _lin((250, 250, 250), (225, 228, 235))
    d = ImageDraw.Draw(img)
    _blur_shadow(img, lambda dd: dd.rounded_rectangle([170, 360, 880, 880], 60, fill=255), 30, 0.35, (10, 30))
    d.rounded_rectangle([300, 230, 520, 330], 40, outline=(60, 64, 72), width=40)        # the handle
    d.rounded_rectangle([170, 320, 870, 860], 60, fill=(64, 68, 80))
    d.rounded_rectangle([200, 350, 840, 830], 50, fill=(78, 82, 96))
    d.line([(170, 440), (870, 440)], fill=(200, 204, 214), width=8)
    for x in (260, 720):
        d.rounded_rectangle([x, 400, x + 60, 450], 8, fill=(210, 214, 222))
    stickers = [((250, 500, 450, 600), (240, 80, 90), 'ROME'), ((480, 480, 690, 570), (250, 200, 40), 'PARIS'),
                ((700, 560, 820, 700), (80, 190, 240), 'RIO'), ((260, 640, 470, 760), (120, 210, 90), 'OSLO'),
                ((500, 640, 680, 780), (240, 140, 220), 'BALI')]
    f = _font(44)
    for (x0, y0, x1, y1), col, name in stickers:
        d.rounded_rectangle([x0, y0, x1, y1], 18, fill=col)
        tw = d.textlength(name, font=f)
        d.text(((x0 + x1) / 2 - tw / 2, (y0 + y1) / 2 - 26), name, fill=(30, 30, 40), font=f)
    d.polygon([(560, 310), (640, 300), (660, 420), (590, 430)], fill=(245, 235, 205))    # a luggage tag
    return _done(img)


def _piece(d, img, cx, base_y, h, col, kind):
    dark = tuple(max(0, c - 60) for c in col)
    w = h * 0.36
    d.rounded_rectangle([cx - w, base_y - h * 0.12, cx + w, base_y], 14, fill=dark)            # the base
    d.rounded_rectangle([cx - w * 0.82, base_y - h * 0.2, cx + w * 0.82, base_y - h * 0.08], 10, fill=col)
    d.polygon([(cx - w * 0.6, base_y - h * 0.2), (cx - w * 0.28, base_y - h * 0.7), (cx + w * 0.28, base_y - h * 0.7), (cx + w * 0.6, base_y - h * 0.2)], fill=col)
    if kind == 'king':
        d.rounded_rectangle([cx - w * 0.5, base_y - h * 0.9, cx + w * 0.5, base_y - h * 0.7], 10, fill=col)
        d.rectangle([cx - w * 0.08, base_y - h * 1.06, cx + w * 0.08, base_y - h * 0.9], fill=dark)
        d.rectangle([cx - w * 0.24, base_y - h * 1.0, cx + w * 0.24, base_y - h * 0.95], fill=dark)
    elif kind == 'rook':
        d.rectangle([cx - w * 0.5, base_y - h * 0.9, cx + w * 0.5, base_y - h * 0.7], fill=col)
        for k in (-1, 0, 1):
            d.rectangle([cx + k * w * 0.36 - w * 0.11, base_y - h * 0.98, cx + k * w * 0.36 + w * 0.11, base_y - h * 0.9], fill=col)
    else:                                                     # pawn
        _sphere(img, cx, base_y - h * 0.82, w * 0.45, col)
    # a soft light down the left
    d.line([(cx - w * 0.3, base_y - h * 0.68), (cx - w * 0.5, base_y - h * 0.24)], fill=tuple(min(255, c + 50) for c in col), width=10)


def chess():
    img = _lin((40, 140, 190), (10, 70, 110))
    d = ImageDraw.Draw(img)
    for r in range(4):                                         # the board, in perspective
        for c in range(9):
            y0 = 700 + r * 85; y1 = y0 + 85
            def X(col, y): return W / 2 + (col - 4.5) * 150 * (0.7 + (y - 700) / 900)
            d.polygon([(X(c, y0), y0), (X(c + 1, y0), y0), (X(c + 1, y1), y1), (X(c, y1), y1)], fill=(232, 196, 140) if (r + c) % 2 else (120, 70, 30))
    _piece(d, img, 280, 760, 520, (120, 60, 25), 'king')
    _piece(d, img, 520, 720, 330, (225, 190, 130), 'rook')
    _piece(d, img, 360, 900, 330, (130, 66, 30), 'pawn')
    _piece(d, img, 650, 900, 330, (236, 200, 140), 'pawn')
    _piece(d, img, 820, 860, 560, (240, 205, 150), 'king')
    return _done(img)


def ball():
    img = _lin((20, 20, 24), (90, 92, 100))
    d = ImageDraw.Draw(img)
    _blur_shadow(img, lambda dd: dd.ellipse([250, 840, 790, 930], fill=255), 30, 0.7, (0, 0))
    cx, cy, r = W // 2, 500, 360
    _sphere(img, cx, cy, r, (246, 242, 226))
    d = ImageDraw.Draw(img)
    def pent(px, py, s, rot):
        pts = [(px + s * math.cos(rot + k * 2 * math.pi / 5), py + s * math.sin(rot + k * 2 * math.pi / 5)) for k in range(5)]
        d.polygon(pts, fill=(28, 28, 32))
    pent(cx, cy, 105, -math.pi / 2)
    for k in range(5):
        a = -math.pi / 2 + k * 2 * math.pi / 5 + math.pi / 5
        px, py = cx + 255 * math.cos(a), cy + 255 * math.sin(a)
        if (px - cx) ** 2 + (py - cy) ** 2 < (r - 50) ** 2:
            pent(px, py, 82, a)
    for k in range(5):                                         # the seams
        a = -math.pi / 2 + k * 2 * math.pi / 5
        d.line([(cx + 105 * math.cos(a), cy + 105 * math.sin(a)), (cx + 200 * math.cos(a), cy + 200 * math.sin(a))], fill=(160, 156, 140), width=6)
    return _done(img)


def kick():
    img = _radial((120, 110, 130), (60, 54, 70), 0.5, 0.45, 0.85)
    d = ImageDraw.Draw(img)
    skin, gi, belt = (230, 180, 140), (250, 250, 252), (20, 20, 24)
    # the body leaning back, the front leg kicking out to the left, the back knee tucked
    d.polygon([(560, 330), (720, 360), (700, 620), (560, 600)], fill=gi)                       # jacket
    d.line([(600, 340), (650, 470)], fill=belt, width=18)                                    # lapel
    d.rectangle([555, 560, 705, 610], fill=belt)                                             # belt
    d.line([(700, 590), (770, 690)], fill=belt, width=26)                                    # belt tail
    d.polygon([(560, 600), (640, 640), (300, 640), (300, 560)], fill=gi)                     # kicking leg
    d.rectangle([290, 556, 320, 644], fill=belt)                                             # trouser cuff
    d.polygon([(290, 572), (170, 590), (165, 622), (290, 628)], fill=skin)                   # foot
    d.polygon([(640, 610), (720, 620), (760, 820), (690, 830)], fill=gi)                     # tucked thigh
    d.polygon([(690, 820), (760, 812), (640, 900), (600, 870)], fill=gi)                     # shin
    d.polygon([(600, 870), (640, 900), (560, 930), (545, 900)], fill=skin)
    d.line([(600, 380), (460, 420)], fill=gi, width=70)                                      # punching arm
    d.ellipse([400, 390, 470, 450], fill=skin)
    d.line([(690, 390), (780, 450)], fill=gi, width=64)                                      # guard arm
    d.ellipse([760, 420, 820, 480], fill=skin)
    d.ellipse([600, 180, 740, 330], fill=skin)                                               # head
    d.pieslice([570, 150, 790, 330], 160, 360, fill=(30, 24, 22))                            # hair, flying
    d.polygon([(760, 200), (900, 170), (860, 240), (780, 260)], fill=(30, 24, 22))
    return _done(img)


def car():
    img = _lin((255, 255, 255), (232, 236, 240))
    d = ImageDraw.Draw(img)
    _blur_shadow(img, lambda dd: dd.ellipse([120, 720, 920, 790], fill=255), 24, 0.45, (0, 0))
    y = (255, 200, 20)
    d.rounded_rectangle([140, 500, 900, 700], 100, fill=y)                         # the body
    d.pieslice([600, 380, 980, 720], 180, 360, fill=y)                             # the tail
    d.polygon([(140, 600), (240, 470), (700, 470), (760, 520)], fill=y)
    d.rounded_rectangle([600, 450, 720, 540], 30, fill=(40, 40, 46))               # the cockpit
    d.ellipse([618, 360, 700, 440], fill=(240, 60, 50))                            # the driver's helmet
    d.rectangle([620, 430, 700, 470], fill=(245, 245, 245))
    d.line([(200, 560), (560, 540)], fill=(255, 235, 120), width=14)               # the shine along the side
    f = _font(110)
    d.ellipse([760, 520, 880, 640], fill=(255, 255, 255))
    d.text((792, 515), '7', fill=(20, 20, 20), font=f)
    for wx in (290, 760):
        d.ellipse([wx - 105, 600, wx + 105, 810], fill=(20, 20, 22))
        d.ellipse([wx - 55, 652, wx + 55, 758], fill=(196, 200, 206))
        d.ellipse([wx - 16, 688, wx + 16, 720], fill=(150, 120, 60))
    return _done(img)


def snowflake():
    img = _radial((60, 170, 240), (10, 110, 200), 0.5, 0.5, 0.8)
    d = ImageDraw.Draw(img)
    cx, cy = W // 2, W // 2
    col = (246, 250, 255)
    for k in range(6):
        a = k * math.pi / 3
        ex, ey = cx + 400 * math.cos(a), cy + 400 * math.sin(a)
        d.line([(cx, cy), (ex, ey)], fill=col, width=30)
        for t, L in ((0.35, 120), (0.6, 100), (0.82, 70)):
            px, py = cx + 400 * t * math.cos(a), cy + 400 * t * math.sin(a)
            for s in (-1, 1):
                b = a + s * math.pi / 3
                d.line([(px, py), (px + L * math.cos(b), py + L * math.sin(b))], fill=col, width=20)
        d.ellipse([ex - 22, ey - 22, ex + 22, ey + 22], fill=col)
    d.regular_polygon((cx, cy, 70), 6, fill=col)
    img = img.filter(ImageFilter.GaussianBlur(1.5))
    return _done(img)


def dog():
    img = _lin((250, 250, 250), (228, 230, 234))
    d = ImageDraw.Draw(img)
    brown, white, black = (190, 110, 50), (250, 248, 244), (24, 20, 20)
    d.ellipse([200, 160, 830, 820], fill=white)                                     # the head
    d.polygon([(200, 260), (330, 180), (380, 560), (230, 640)], fill=brown)         # ears
    d.polygon([(830, 260), (700, 180), (650, 560), (800, 640)], fill=brown)
    d.ellipse([290, 250, 470, 450], fill=brown)                                     # brown patches round the eyes
    d.ellipse([560, 250, 740, 450], fill=brown)
    for ex in (380, 650):
        d.ellipse([ex - 48, 310, ex + 48, 406], fill=(40, 26, 20))
        d.ellipse([ex - 18, 325, ex + 4, 347], fill=(255, 255, 255))
    d.ellipse([330, 470, 700, 860], fill=white)                                     # the big near muzzle (wide lens)
    d.ellipse([400, 520, 630, 700], fill=black)                                     # the nose
    d.ellipse([450, 545, 520, 590], fill=(90, 90, 96))
    d.arc([420, 700, 610, 820], 20, 160, fill=(120, 60, 60), width=14)              # the mouth
    return _done(img.filter(ImageFilter.GaussianBlur(2)))


def cat():
    img = _lin((80, 50, 30), (50, 30, 18))
    d = ImageDraw.Draw(img)
    for yy in range(0, W, 120):                                                    # wooden boards
        d.line([(0, yy), (W, yy)], fill=(30, 18, 10), width=6)
    d.rounded_rectangle([150, 220, 880, W + 100], 300, fill=(10, 8, 6))            # the hole
    d.rounded_rectangle([190, 270, 840, W + 100], 280, fill=(150, 128, 100))       # tabby fur
    rnd = np.random.RandomState(3)
    for _ in range(260):                                                           # stripes and flecks
        x, yv = rnd.randint(200, 830), rnd.randint(280, W)
        L = rnd.randint(20, 70)
        d.line([(x, yv), (x + rnd.randint(-10, 10), yv + L)], fill=(70, 54, 40) if rnd.rand() < 0.6 else (220, 205, 180), width=rnd.randint(4, 10))
    d.ellipse([520, 430, 760, 640], fill=(40, 30, 20))                             # the eye
    d.ellipse([532, 442, 748, 628], fill=(150, 220, 110))
    d.ellipse([610, 446, 670, 624], fill=(10, 10, 10))                             # the pupil
    d.ellipse([618, 500, 662, 548], fill=(245, 245, 245))                          # a little white mouse in it
    d.ellipse([614, 492, 632, 510], fill=(240, 200, 200)); d.ellipse([648, 492, 666, 510], fill=(240, 200, 200))
    d.ellipse([560, 470, 590, 500], fill=(255, 255, 255))
    d.ellipse([240, 860, 420, 1000], fill=(226, 150, 140))                       # the nose
    d.ellipse([300, 900, 340, 940], fill=(180, 100, 96))
    return _done(img)


def fish():
    img = _radial((40, 130, 240), (0, 70, 190), 0.5, 0.45, 0.9)
    d = ImageDraw.Draw(img)
    body = [(220, 512), (420, 260), (700, 330), (870, 470), (950, 500), (870, 540), (700, 700), (420, 780)]
    d.polygon(body, fill=(255, 170, 90))
    d.polygon([(220, 512), (100, 380), (130, 512), (100, 650)], fill=(255, 200, 130))      # tail
    for x0 in (370, 520, 660):                                                            # orange bands
        d.polygon([(x0, 300), (x0 + 70, 300), (x0 + 60, 740), (x0 - 10, 740)], fill=(240, 90, 30))
        d.line([(x0 + 72, 300), (x0 + 62, 740)], fill=(40, 20, 20), width=6)
    d.ellipse([290, 380, 370, 460], fill=(20, 20, 24))                                     # the eyespot
    d.ellipse([290, 380, 370, 460], outline=(255, 255, 255), width=8)
    d.ellipse([800, 465, 840, 505], fill=(20, 20, 24))                                     # the eye
    d.polygon([(500, 700), (620, 690), (560, 860)], fill=(255, 220, 60))                    # fins
    for k in range(9):
        d.line([(420 + k * 40, 270), (440 + k * 40, 200)], fill=(255, 200, 120), width=10)
    return _done(img)


def duck():
    img = Image.new('RGB', (W, W), (255, 255, 255))
    d = ImageDraw.Draw(img)
    _blur_shadow(img, lambda dd: dd.ellipse([240, 870, 840, 950], fill=255), 26, 0.3, (0, 0))
    y = (255, 214, 0)
    _sphere(img, 470, 640, 290, y, light=(-0.3, -0.5))          # the body
    d = ImageDraw.Draw(img)
    d.pieslice([560, 300, 900, 760], 250, 360, fill=(240, 196, 0))   # the tail
    _sphere(img, 400, 330, 190, y, light=(-0.3, -0.5))          # the head
    d = ImageDraw.Draw(img)
    d.ellipse([180, 330, 360, 430], fill=(230, 30, 40))         # the beak
    d.line([(200, 380), (340, 380)], fill=(170, 10, 20), width=8)
    for ex in (360, 480):
        d.ellipse([ex - 28, 250, ex + 28, 314], fill=(255, 255, 255))
        d.ellipse([ex - 18, 256, ex + 14, 290], fill=(20, 20, 24))
        d.ellipse([ex - 10, 262, ex, 272], fill=(255, 255, 255))
    return _done(img)


def guitar():
    img = _lin((248, 248, 248), (226, 226, 228))
    body = Image.new('L', (W, W), 0)
    bd = ImageDraw.Draw(body)
    bd.ellipse([110, 500, 570, 940], fill=255)                    # the lower bout
    bd.ellipse([190, 360, 520, 680], fill=255)                    # the upper bout
    bd.polygon([(400, 380), (560, 250), (600, 290), (500, 470)], fill=255)    # the top horn
    bd.polygon([(500, 600), (690, 560), (680, 610), (520, 690)], fill=255)    # the lower horn
    body = body.filter(ImageFilter.GaussianBlur(6)).point(lambda v: 255 if v > 128 else 0)
    tex = _radial((236, 190, 120), (186, 126, 66), 0.3, 0.55, 0.6)
    img.paste(tex, (0, 0), body)
    d = ImageDraw.Draw(img)
    for k in range(6):                                            # a little grain
        d.arc([150 + k * 26, 520 + k * 18, 540 - k * 20, 920 - k * 30], 200, 330, fill=(205, 150, 90), width=3)
    d.polygon([(450, 560), (930, 110), (975, 155), (495, 605)], fill=(110, 54, 28))      # the neck
    d.polygon([(930, 110), (1000, 60), (1020, 120), (975, 155)], fill=(70, 34, 18))      # the head
    for k in range(1, 18):
        t = k / 18
        x0, y0 = 450 + 480 * t, 560 - 450 * t
        d.line([(x0, y0), (x0 + 45, y0 + 45)], fill=(220, 220, 226), width=4)
    d.rounded_rectangle([250, 620, 400, 700], 14, fill=(28, 28, 30))             # the pickup
    d.rounded_rectangle([170, 760, 290, 840], 12, fill=(40, 40, 44))             # the bridge
    for k in range(4):
        d.line([(215 + k * 14, 805 - k * 14), (955 + k * 9, 120 + k * 9)], fill=(240, 240, 244), width=3)
    for kx, ky in ((340, 790), (410, 770), (380, 850), (300, 870)):
        d.ellipse([kx - 22, ky - 22, kx + 22, ky + 22], fill=(22, 22, 22))
    return _done(img)


def liftoff():
    img = _lin((10, 40, 110), (60, 120, 200))
    d = ImageDraw.Draw(img)
    rnd = np.random.RandomState(5)
    for _ in range(30):                                          # clouds of smoke
        x, y, r = rnd.randint(-100, 1100), rnd.randint(500, 1100), rnd.randint(80, 220)
        d.ellipse([x - r, y - r * 0.7, x + r, y + r * 0.7], fill=(200, 210, 225))
    img = img.filter(ImageFilter.GaussianBlur(20))
    d = ImageDraw.Draw(img)
    d.polygon([(380, 620), (620, 620), (760, 1100), (240, 1100)], fill=(255, 240, 200))   # the flame
    d.polygon([(430, 620), (570, 620), (640, 1000), (360, 1000)], fill=(255, 255, 240))
    d.rounded_rectangle([400, 150, 600, 640], 60, fill=(236, 120, 40))         # the big tank
    d.pieslice([400, 60, 600, 260], 180, 360, fill=(236, 120, 40))
    d.rounded_rectangle([600, 300, 700, 640], 30, fill=(240, 240, 244))        # the craft
    d.polygon([(700, 520), (840, 640), (700, 640)], fill=(240, 240, 244))      # wing
    d.polygon([(600, 520), (460, 650), (600, 640)], fill=(230, 230, 236))
    d.pieslice([600, 230, 700, 370], 180, 360, fill=(40, 40, 50))              # nose
    for x in (330, 710):
        d.rounded_rectangle([x - 30, 220, x + 30, 640], 30, fill=(250, 250, 250))  # boosters
        d.pieslice([x - 30, 180, x + 30, 260], 180, 360, fill=(250, 250, 250))
    return _done(img)


def flower():
    img = _radial((30, 60, 200), (10, 20, 120), 0.5, 0.5, 0.9)
    d = ImageDraw.Draw(img)
    d.rectangle([600, 820, 640, W], fill=(60, 170, 60))                         # the stem
    cx, cy = W // 2, 470
    for ring, (L, wdt, col) in enumerate(((400, 95, (230, 70, 20)), (330, 80, (250, 100, 30)), (250, 60, (255, 130, 40)))):
        n = 22 - ring * 3
        for k in range(n):
            a = k * 2 * math.pi / n + ring * 0.13
            pts = []
            for t in np.linspace(0, math.pi, 12):
                rr = L * math.sin(t / 2) if t < math.pi else L
                pts.append((cx + (L * t / math.pi) * math.cos(a) - wdt * math.sin(t) * 0.5 * math.sin(a),
                            cy + (L * t / math.pi) * math.sin(a) + wdt * math.sin(t) * 0.5 * math.cos(a)))
            pts += [(cx + (L * t / math.pi) * math.cos(a) + wdt * math.sin(t) * 0.5 * math.sin(a),
                     cy + (L * t / math.pi) * math.sin(a) - wdt * math.sin(t) * 0.5 * math.cos(a)) for t in np.linspace(math.pi, 0, 12)]
            d.polygon(pts, fill=col, outline=tuple(max(0, c - 40) for c in col))
    d.ellipse([cx - 130, cy - 130, cx + 130, cy + 130], fill=(240, 150, 30))
    d.ellipse([cx - 80, cy - 80, cx + 80, cy + 80], fill=(220, 240, 40))
    return _done(img)


def airplane():
    img = _lin((36, 66, 206), (120, 190, 240))
    arr = np.asarray(img).astype(np.float32)
    band = np.exp(-((np.arange(W) - W * 0.8) / 60.0) ** 2)[:, None, None]                  # the haze on the horizon
    arr = arr * (1 - band) + 245 * band
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    c, cd, cl = (186, 206, 255), (126, 156, 232), (226, 236, 255)
    ang = math.radians(-28)
    def P(x, y):                                                  # the plane's own frame, turned and centred
        return (512 + x * math.cos(ang) - y * math.sin(ang), 540 + x * math.sin(ang) + y * math.cos(ang))
    d.polygon([P(-150, -160), P(110, -420), P(190, -400), P(60, -60)], fill=cd)      # far wing
    d.polygon([P(-150, 160), P(110, 420), P(190, 400), P(60, 60)], fill=c)           # near wing
    for ex, ey in ((40, -230), (40, 230)):                                           # engines
        d.polygon([P(ex - 60, ey - 26), P(ex + 50, ey - 26), P(ex + 50, ey + 26), P(ex - 60, ey + 26)], fill=cl)
    d.polygon([P(-470, 0), P(-380, -46), P(380, -40), P(440, 0), P(380, 40), P(-380, 46)], fill=c)   # the fuselage
    d.polygon([P(-470, 0), P(-380, -46), P(380, -40), P(440, 0)], fill=cl)
    d.polygon([P(-560, 0), P(-470, -8), P(-470, 8)], fill=cl)                      # the nose
    d.polygon([P(280, -10), P(420, -150), P(450, -140), P(380, 0)], fill=cd)         # tailplane
    d.polygon([P(280, 10), P(420, 150), P(450, 140), P(380, 0)], fill=c)
    return _done(img)


def beach():
    img = _lin((40, 110, 220), (80, 160, 240))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 520, W, 620], fill=(20, 150, 170))                              # the sea
    d.rectangle([0, 600, W, W], fill=(246, 244, 236))                              # the sand
    d.ellipse([140, 860, 960, 980], fill=(214, 214, 214))                          # the umbrella's shade
    d.rectangle([500, 200, 520, 940], fill=(170, 110, 50))                         # the pole
    d.pieslice([-120, -80, 1140, 560], 0, 180, fill=(255, 200, 20))                # the umbrella, seen from under
    for k in range(9):
        x = -120 + k * 160
        d.arc([x, 380, x + 160, 560], 0, 180, fill=(255, 225, 120), width=12)
    for x0 in (260, 560):                                                          # two deck chairs
        d.rectangle([x0, 600, x0 + 200, 860], outline=(150, 90, 40), width=14)
        d.rectangle([x0 + 20, 620, x0 + 180, 840], fill=(30, 40, 60))
        d.line([(x0, 860), (x0 - 20, 930)], fill=(150, 90, 40), width=14)
        d.line([(x0 + 200, 860), (x0 + 220, 930)], fill=(150, 90, 40), width=14)
    return _done(img)


def astronaut():
    img = Image.new('RGB', (W, W), (6, 6, 10))
    d = ImageDraw.Draw(img)
    d.ellipse([-600, 760, 1600, 2000], fill=(70, 120, 200))                         # the Earth's curve
    d.ellipse([-560, 790, 1560, 1960], fill=(110, 160, 220))
    rnd = np.random.RandomState(9)
    for _ in range(40):
        x, y = rnd.randint(0, W), rnd.randint(820, W)
        d.ellipse([x - 60, y - 10, x + 60, y + 10], fill=(230, 236, 246))
    img = img.filter(ImageFilter.GaussianBlur(3))
    d = ImageDraw.Draw(img)
    s = (240, 240, 236)
    d.rounded_rectangle([600, 280, 860, 640], 40, fill=(220, 220, 214))             # the backpack
    d.rounded_rectangle([360, 420, 720, 760], 80, fill=s)                           # the body
    d.rounded_rectangle([300, 460, 420, 700], 50, fill=s)                           # arms
    d.rounded_rectangle([680, 470, 800, 720], 50, fill=s)
    d.rounded_rectangle([380, 720, 500, 960], 50, fill=s)                           # legs
    d.rounded_rectangle([540, 720, 660, 940], 50, fill=s)
    d.line([(385, 820), (495, 820)], fill=(220, 40, 40), width=16)
    d.ellipse([440, 200, 700, 460], fill=s)                                         # the helmet
    d.ellipse([480, 250, 670, 420], fill=(180, 140, 60))                            # the gold visor
    d.ellipse([510, 270, 580, 320], fill=(255, 230, 160))
    d.rectangle([460, 520, 620, 600], fill=(210, 210, 204))                         # the controls on the chest
    return _done(img)


PICTURES = [drip, suitcase, chess, ball, kick, car, snowflake, dog, cat, fish, duck, guitar, liftoff, flower, airplane, beach, astronaut]


def pictures():
    return [f() for f in PICTURES]


if __name__ == '__main__':
    import sys
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    sheet = Image.new('RGB', (6 * 160, 3 * 160), (255, 255, 255))
    for i, im in enumerate(pictures()):
        sheet.paste(im.resize((150, 150), Image.LANCZOS), ((i % 6) * 160 + 5, (i // 6) * 160 + 5))
    sheet.save(out)
