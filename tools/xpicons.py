"""xpicons.py - ApexOS 2003's icons, drawn in the manner of Windows XP's (its own drawings, not XP's): friendly,
rounded objects seen a little from above, soft gradients lit from the top left, a thin outline a shade darker than
each part (never black), a gentle sheen near the top, and a soft shadow falling down and to the right.

Each icon is drawn on a 48-unit grid at a large size and made small by mkassets (48 and 16 pixels, the message
box's at 32). The names are the same as w2kicons.py's, so the two sets line up one for one.
"""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

WHITE = (255, 255, 255)
BLACK = (0, 0, 0)


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def dark(c, t=0.45):
    return mix(c, (20, 30, 60), t)


def light(c, t=0.55):
    return mix(c, WHITE, t)


class Pen:
    """a canvas on a 48-unit grid; every shape filled with a gradient and edged a shade darker"""

    def __init__(self, N):
        self.N, self.u = N, N / 48.0
        self.im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
        self.ow = max(1, int(round(self.u * 0.85)))

    def P(self, pts):
        return [(x * self.u, y * self.u) for x, y in pts]

    def _fill(self, mask, c0, c1, angle=90, alpha=255):
        """paint mask with a linear gradient c0 -> c1 (angle 90: top to bottom, 0: left to right)"""
        N = self.N
        y, x = np.mgrid[0:N, 0:N].astype(np.float32)
        m = np.asarray(mask).astype(np.float32) / 255
        if m.max() == 0: return
        ys, xs = np.nonzero(m > 0)
        a = math.radians(angle)
        proj = x * math.cos(a) + y * math.sin(a)
        p0, p1 = proj[ys, xs].min(), proj[ys, xs].max()
        t = np.clip((proj - p0) / max(1.0, p1 - p0), 0, 1)[..., None]
        col = np.array(c0, np.float32) * (1 - t) + np.array(c1, np.float32) * t
        layer = np.zeros((N, N, 4), np.float32)
        layer[..., :3] = col
        layer[..., 3] = m * alpha
        self.im.alpha_composite(Image.fromarray(np.clip(layer, 0, 255).astype(np.uint8), 'RGBA'))

    def _mask(self, draw_fn):
        m = Image.new('L', (self.N, self.N), 0)
        draw_fn(ImageDraw.Draw(m))
        return m

    def _edge(self, draw_outline, color):
        if color is None: return
        layer = Image.new('RGBA', (self.N, self.N), (0, 0, 0, 0))
        draw_outline(ImageDraw.Draw(layer), color + (255,), self.ow)
        self.im.alpha_composite(layer)

    def poly(self, pts, c0, c1=None, edge='auto', angle=90, alpha=255):
        p = self.P(pts)
        c1 = c1 or c0
        self._fill(self._mask(lambda d: d.polygon(p, fill=255)), c0, c1, angle, alpha)
        e = dark(c1) if edge == 'auto' else edge
        self._edge(lambda d, c, w: d.line(p + [p[0]], fill=c, width=w, joint='curve'), e)

    def rrect(self, x0, y0, x1, y1, r, c0, c1=None, edge='auto', angle=90, alpha=255):
        u = self.u
        box = [x0 * u, y0 * u, x1 * u, y1 * u]
        c1 = c1 or c0
        self._fill(self._mask(lambda d: d.rounded_rectangle(box, r * u, fill=255)), c0, c1, angle, alpha)
        e = dark(c1) if edge == 'auto' else edge
        self._edge(lambda d, c, w: d.rounded_rectangle(box, r * u, outline=c, width=w), e)

    def rect(self, x0, y0, x1, y1, c0, c1=None, edge='auto', angle=90, alpha=255):
        self.poly([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], c0, c1, edge, angle, alpha)

    def ellipse(self, x0, y0, x1, y1, c0, c1=None, edge='auto', angle=90, alpha=255):
        u = self.u
        box = [x0 * u, y0 * u, x1 * u, y1 * u]
        c1 = c1 or c0
        self._fill(self._mask(lambda d: d.ellipse(box, fill=255)), c0, c1, angle, alpha)
        e = dark(c1) if edge == 'auto' else edge
        self._edge(lambda d, c, w: d.ellipse(box, outline=c, width=w), e)

    def ball(self, x0, y0, x1, y1, base, edge='auto'):
        """a sphere lit from the top left"""
        N, u = self.N, self.u
        cx, cy, r = (x0 + x1) / 2 * u, (y0 + y1) / 2 * u, (x1 - x0) / 2 * u
        y, x = np.mgrid[0:N, 0:N].astype(np.float32)
        nx, ny = (x - cx) / r, (y - cy) / r
        d2 = nx * nx + ny * ny
        inside = np.clip((1 - np.sqrt(d2)) * r / 1.5, 0, 1)
        nz = np.sqrt(np.clip(1 - d2, 0, 1))
        diff = np.clip(nx * -0.45 + ny * -0.55 + nz * 0.7, 0, 1)
        spec = np.clip(nx * -0.45 + ny * -0.55 + nz * 0.7, 0, 1) ** 24 * 0.6
        col = np.array(base, np.float32)[None, None] * (0.45 + 0.7 * diff[..., None]) + 255 * spec[..., None]
        layer = np.zeros((N, N, 4), np.float32)
        layer[..., :3] = col
        layer[..., 3] = inside * 255
        self.im.alpha_composite(Image.fromarray(np.clip(layer, 0, 255).astype(np.uint8), 'RGBA'))
        if edge:
            e = dark(base) if edge == 'auto' else edge
            self._edge(lambda d, c, w: d.ellipse([x0 * u, y0 * u, x1 * u, y1 * u], outline=c, width=w), e)

    def line(self, pts, color, w=1.0):
        layer = Image.new('RGBA', (self.N, self.N), (0, 0, 0, 0))
        ImageDraw.Draw(layer).line(self.P(pts), fill=color + (255,), width=max(1, int(round(self.u * w))), joint='curve')
        self.im.alpha_composite(layer)

    def arc(self, x0, y0, x1, y1, a0, a1, color, w=1.0):
        u = self.u
        layer = Image.new('RGBA', (self.N, self.N), (0, 0, 0, 0))
        ImageDraw.Draw(layer).arc([x0 * u, y0 * u, x1 * u, y1 * u], a0, a1, fill=color + (255,), width=max(1, int(round(u * w))))
        self.im.alpha_composite(layer)

    def sheen(self, pts, alpha=70):
        """a soft white sheen (matte, not glassy) over part of a shape"""
        self.poly(pts, WHITE, WHITE, None, 90, alpha)

    def text(self, x, y, s, color, size=1.0):
        for ch in s:
            rows = _FONT.get(ch)
            if rows:
                for r, bits in enumerate(rows):
                    for c in range(5):
                        if bits >> (4 - c) & 1:
                            self.rect(x + c * size, y + r * size, x + (c + 1) * size, y + (r + 1) * size, color, None, None)
            x += 6 * size

    def paste(self, other):
        self.im.alpha_composite(other.im)


_FONT = {'C': (14, 17, 16, 16, 16, 17, 14), ':': (0, 12, 12, 0, 12, 12, 0), '\\': (16, 16, 8, 4, 2, 1, 1),
         '_': (0, 0, 0, 0, 0, 0, 31), 'A': (14, 17, 17, 31, 17, 17, 17), 'a': (0, 0, 14, 1, 15, 17, 15),
         '!': (4, 4, 4, 4, 4, 0, 4), 'i': (4, 0, 12, 4, 4, 4, 14), '?': (14, 17, 1, 6, 4, 0, 4), 'Z': (31, 1, 2, 4, 8, 16, 31),
         '$': (4, 15, 20, 14, 5, 30, 4), '1': (4, 12, 4, 4, 4, 4, 14), '2': (14, 17, 1, 2, 4, 8, 31)}


def shadowed(im):
    """the soft shadow XP's icons sit on, down and to the right"""
    N = im.size[0]
    a = im.split()[3].filter(ImageFilter.GaussianBlur(N / 48 * 1.2))
    sh = Image.new('RGBA', im.size, (0, 0, 0, 0))
    off = int(round(N / 48 * 1.2))
    sh.paste(Image.new('RGBA', im.size, (20, 30, 60, 255)), (off, off), a.point(lambda v: int(v * 0.38)))
    sh.alpha_composite(im)
    return sh


# ======================================================================== shared pieces
BLUE_SCREEN = ((90, 150, 240), (30, 90, 200))
SILVER = ((246, 247, 250), (196, 202, 214))
YELLOW = ((255, 236, 150), (238, 196, 70))
GREEN = ((150, 220, 110), (50, 150, 40))


def _monitor(p, x0, y0, x1, y1, screen=None):
    """XP's monitor: a silver-blue frame, a blue screen, a little stand"""
    cx = (x0 + x1) / 2
    p.poly([(cx - 4, y1), (cx + 4, y1), (cx + 6, y1 + 4), (cx - 6, y1 + 4)], (210, 216, 228), (170, 178, 196))
    p.ellipse(cx - 10, y1 + 2.5, cx + 10, y1 + 6.5, (226, 230, 238), (180, 186, 200))
    p.rrect(x0, y0, x1, y1, 2.5, SILVER[0], SILVER[1])
    sx0, sy0, sx1, sy1 = x0 + 2.4, y0 + 2.4, x1 - 2.4, y1 - 3.2
    if screen: screen(p, sx0, sy0, sx1, sy1)
    else:
        p.rect(sx0, sy0, sx1, sy1, BLUE_SCREEN[0], BLUE_SCREEN[1], (40, 60, 120), 120)
        p.sheen([(sx0, sy0), (sx1, sy0), (sx0, sy1)], 70)
    p.ellipse(x1 - 4, y1 - 2.4, x1 - 2.8, y1 - 1.2, (90, 220, 90), None, None)


def _page(p, x, y, w, h, fold=6, lines=0, fill=WHITE):
    p.poly([(x, y), (x + w - fold, y), (x + w, y + fold), (x + w, y + h), (x, y + h)], fill, mix(fill, (220, 226, 236), 0.8), (130, 140, 160))
    p.poly([(x + w - fold, y), (x + w - fold, y + fold), (x + w, y + fold)], (236, 240, 248), (200, 208, 222), (130, 140, 160))
    for k in range(lines):
        yy = y + fold + 3 + k * 3.2
        if yy > y + h - 3: break
        p.line([(x + 3, yy), (x + w - 3 - (k % 3) * 3, yy)], (120, 150, 210), 0.9)


def _folder(p, open_=True, back=None, front=None):
    back = back or ((240, 206, 110), (214, 170, 60))
    front = front or YELLOW
    p.poly([(3, 12), (16, 12), (19, 15), (42, 15), (42, 38), (3, 38)], back[0], back[1])
    if open_:
        p.poly([(9, 19), (46, 19), (41, 41), (3, 41)], front[0], front[1], angle=100)
        p.line([(9.5, 20.4), (45, 20.4)], (255, 250, 220), 0.8)
    else:
        p.rrect(3, 18, 42, 41, 1.5, front[0], front[1])


def _arrow_round(p, cx, cy, r, base, direction='right'):
    """a round button with a white arrow (XP's Back/Forward look)"""
    p.ball(cx - r, cy - r, cx + r, cy + r, base)
    s = r * 0.55
    if direction == 'right': pts = [(cx - s, cy - s * 0.35), (cx, cy - s * 0.35), (cx, cy - s), (cx + s, cy), (cx, cy + s), (cx, cy + s * 0.35), (cx - s, cy + s * 0.35)]
    elif direction == 'up': pts = [(cx - s * 0.35, cy + s), (cx - s * 0.35, cy), (cx - s, cy), (cx, cy - s), (cx + s, cy), (cx + s * 0.35, cy), (cx + s * 0.35, cy + s)]
    else: pts = [(cx + s, cy - s * 0.35), (cx, cy - s * 0.35), (cx, cy - s), (cx - s, cy), (cx, cy + s), (cx, cy + s * 0.35), (cx + s, cy + s * 0.35)]
    p.poly(pts, WHITE, (230, 240, 230), None)


def _person(p, x, y, shirt, hair, skin=(250, 206, 160), sc=1.0):
    p.rrect(x - 8 * sc, y + 7 * sc, x + 8 * sc, y + 20 * sc, 6 * sc, light(shirt, 0.25), shirt)
    p.ball(x - 5.5 * sc, y - 4 * sc, x + 5.5 * sc, y + 7 * sc, skin)
    p.poly([(x - 6 * sc, y), (x - 5 * sc, y - 4.5 * sc), (x, y - 6 * sc), (x + 5 * sc, y - 4.5 * sc), (x + 6 * sc, y), (x + 3 * sc, y - 2.5 * sc), (x - 3 * sc, y - 2.5 * sc)], light(hair, 0.15), hair)


def _globe(p, x0, y0, x1, y1):
    p.ball(x0, y0, x1, y1, (70, 140, 230))
    cx, cy, r = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2
    p.poly([(cx - r * 0.6, cy - r * 0.5), (cx - r * 0.1, cy - r * 0.7), (cx + r * 0.1, cy - r * 0.2), (cx - r * 0.3, cy + r * 0.1), (cx - r * 0.7, cy)], (120, 210, 90), (60, 160, 50), None)
    p.poly([(cx + r * 0.2, cy + r * 0.1), (cx + r * 0.7, cy - r * 0.1), (cx + r * 0.6, cy + r * 0.6), (cx + r * 0.2, cy + r * 0.7)], (120, 210, 90), (60, 160, 50), None)


def _clock(p, x0, y0, x1, y1):
    p.ellipse(x0, y0, x1, y1, (236, 240, 248), (170, 180, 200), (90, 100, 130))
    p.ellipse(x0 + 2, y0 + 2, x1 - 2, y1 - 2, WHITE, (226, 232, 242), (150, 160, 180))
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    p.line([(cx, cy), (cx, y0 + 4.5)], (40, 50, 80), 1.1)
    p.line([(cx, cy), (x1 - 5, cy + 1)], (40, 50, 80), 1.1)
    p.ellipse(cx - 1, cy - 1, cx + 1, cy + 1, (200, 40, 40), None, None)


def _shield(p):
    """a blue shield with a silver rim (Security and the like)"""
    outline = [(24, 4), (42, 9), (40, 28), (24, 44), (8, 28), (6, 9)]
    p.poly(outline, (236, 240, 248), (170, 180, 200), (70, 80, 110))
    inner = [(24, 7), (39, 11.5), (37.5, 27), (24, 40.5), (10.5, 27), (9, 11.5)]
    p.poly(inner, (110, 170, 245), (30, 80, 190), None, angle=110)
    p.sheen([(9, 11.5), (24, 7), (39, 11.5), (38.5, 17), (9.3, 17)], 70)


# ======================================================================== the icons
def computer(N):
    p = Pen(N)
    p.rrect(28, 10, 44, 42, 2, (226, 230, 240), (170, 178, 196))                 # the tower behind
    for yy in (15, 19):
        p.rrect(31, yy, 41, yy + 2.4, 0.8, (200, 206, 220), (150, 158, 176))
    p.ellipse(39, 37, 41, 39, (110, 230, 110), None, None)
    _monitor(p, 3, 6, 33, 30)
    return p.im


def _blue_screen_with(fn):
    def screen(p, x0, y0, x1, y1):
        p.rect(x0, y0, x1, y1, BLUE_SCREEN[0], BLUE_SCREEN[1], (40, 60, 120))
        fn(p, x0, y0, x1, y1)
        p.sheen([(x0, y0), (x1, y0), (x0, y1)], 50)
    return screen


def folder(N, inside=None, open_=True):
    p = Pen(N)
    p.poly([(3, 12), (16, 12), (19, 15), (42, 15), (42, 38), (3, 38)], (240, 206, 110), (214, 170, 60))
    if inside: inside(p)
    p.poly([(9, 19), (46, 19), (41, 41), (3, 41)], YELLOW[0], YELLOW[1], angle=100)
    p.line([(9.5, 20.4), (45, 20.4)], (255, 250, 220), 0.8)
    return p.im


def _badge(N, badge, inside=None):
    p = Pen(N)
    p.paste(_as(folder(N, inside), N))
    badge(p)
    return p.im


def _as(im, N):
    q = Pen(N); q.im = im; return q


def f_documents(N):
    return folder(N, lambda p: _page(p, 11, 5, 24, 24, 5, 4))


def f_desktop(N):
    def b(p):
        _monitor(p, 22, 22, 45, 39)
    return _badge(N, b)


def f_downloads(N):
    def b(p):
        _arrow_round(p, 36, 34, 8, (70, 180, 60), 'down')
    def down(p):
        pass
    p = Pen(N)
    p.paste(_as(folder(N), N))
    p.ball(28, 26, 44, 42, (70, 180, 60))
    p.poly([(33.5, 29), (38.5, 29), (38.5, 34), (41.5, 34), (36, 39.5), (30.5, 34), (33.5, 34)], WHITE, (230, 240, 230), None)
    return p.im


def f_music(N):
    def b(p):
        p.ellipse(26, 33, 33, 39, (90, 110, 220), (40, 60, 170))
        p.ellipse(36, 30, 43, 36, (90, 110, 220), (40, 60, 170))
        p.poly([(31.5, 22), (42.5, 19), (42.5, 33), (41, 33), (41, 22.5), (33, 24.5), (33, 36), (31.5, 36)], (90, 110, 220), (40, 60, 170))
    return _badge(N, b)


def f_pictures(N):
    def b(p):
        p.rrect(22, 23, 45, 41, 1.2, WHITE, (230, 234, 240), (130, 140, 160))
        p.rect(24, 25, 43, 38, (120, 190, 250), (200, 230, 255), None)
        p.poly([(24, 38), (30, 31), (35, 35), (38, 32), (43, 38)], (110, 190, 80), (60, 140, 50), None)
        p.ellipse(38, 26.5, 41.5, 30, (255, 230, 90), None, None)
    return _badge(N, b)


def f_videos(N):
    def b(p):
        p.rrect(22, 24, 45, 41, 1.2, (70, 74, 90), (30, 32, 44))
        for k in range(5):
            p.rect(23 + k * 4.4, 25, 25 + k * 4.4, 26.6, WHITE, None, None)
            p.rect(23 + k * 4.4, 38.4, 25 + k * 4.4, 40, WHITE, None, None)
        p.rect(24, 28, 43, 36.5, (110, 170, 240), (50, 110, 210), None)
    return _badge(N, b)


def f_options(N):
    def b(p):
        _gear(p, 34, 33, 10, (150, 160, 180))
    return _badge(N, b)


def _gear(p, cx, cy, r, base):
    pts = []
    for k in range(16):
        a = k * math.pi / 8
        rr = r if k % 2 == 0 else r * 0.78
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    p.poly(pts, light(base, 0.35), dark(base, 0.2))
    p.ellipse(cx - r * 0.35, cy - r * 0.35, cx + r * 0.35, cy + r * 0.35, (250, 250, 252), (210, 214, 224))


def document(N, lines=False):
    p = Pen(N)
    _page(p, 9, 4, 30, 40, 8, 9 if lines else 0)
    if not lines:
        p.rect(14, 16, 34, 19, (120, 150, 210), None, None)
        for k in range(5):
            p.rect(14, 23 + k * 3.4, 34 - (k % 2) * 6, 24.2 + k * 3.4, (180, 196, 226), None, None)
    return p.im


def notepad(N):
    p = Pen(N)
    p.rrect(9, 6, 39, 44, 1.5, (246, 250, 255), (214, 226, 246), (90, 110, 160))
    p.rect(9, 6, 39, 11, (120, 170, 240), (60, 120, 210))
    for k in range(7):
        p.ellipse(11.5 + k * 4, 3.5, 14 + k * 4, 8.5, (250, 250, 252), (180, 186, 200), (90, 100, 130))
    for k in range(8):
        p.line([(12, 15 + k * 3.6), (36, 15 + k * 3.6)], (150, 180, 230), 0.7)
    p.poly([(30, 30), (43, 17), (46, 20), (33, 33), (29, 34)], (255, 214, 80), (220, 150, 30))
    p.poly([(29, 34), (30, 30), (33, 33)], (250, 220, 190), (200, 160, 120))
    return p.im


def cmd(N):
    p = Pen(N)
    p.rrect(3, 7, 45, 41, 1.5, (110, 150, 230), (40, 80, 180), (30, 50, 110))
    p.rect(5, 12, 43, 39, (24, 24, 30), (6, 6, 10), None)
    for k in range(3):
        p.rect(34.5 + k * 3, 8.5, 36.5 + k * 3, 10.5, WHITE, None, None)
    p.text(8, 16, 'C:\\', (230, 230, 230), 1.15)
    p.text(8, 27, '_', (230, 230, 230), 1.15)
    return p.im


def hdd(N):
    p = Pen(N)
    p.poly([(4, 24), (12, 14), (44, 14), (44, 24)], (240, 242, 248), (200, 206, 220))
    p.poly([(4, 24), (44, 24), (44, 34), (4, 34)], (196, 202, 216), (150, 158, 176))
    p.poly([(44, 14), (44, 24), (44, 34)], (150, 158, 176))
    p.rect(8, 27, 30, 30, (120, 128, 146), (90, 96, 116), None)
    p.ellipse(37, 27.5, 40, 30.5, (110, 240, 110), (40, 180, 40), None)
    p.sheen([(12, 14.5), (44, 14.5), (44, 17), (10, 17)], 90)
    return p.im


def cd(N):
    p = Pen(N)
    N2 = p.N
    p.ellipse(3, 3, 45, 45, (236, 238, 246), (196, 200, 216), (120, 128, 150))
    # the rainbow sheen of a disc
    y, x = np.mgrid[0:N2, 0:N2].astype(np.float32) / p.u
    ang = np.arctan2(y - 24, x - 24)
    d = np.sqrt((x - 24) ** 2 + (y - 24) ** 2)
    ring = ((d > 8) & (d < 20.5)).astype(np.float32)
    hue = (ang / (2 * math.pi) * 2) % 1.0
    r = 0.5 + 0.5 * np.cos(2 * math.pi * hue)
    g = 0.5 + 0.5 * np.cos(2 * math.pi * (hue - 0.33))
    b = 0.5 + 0.5 * np.cos(2 * math.pi * (hue - 0.66))
    layer = np.zeros((N2, N2, 4), np.float32)
    layer[..., 0], layer[..., 1], layer[..., 2] = r * 255, g * 255, b * 255
    layer[..., 3] = ring * 70 * (0.5 + 0.5 * np.abs(np.sin(ang * 2)))
    p.im.alpha_composite(Image.fromarray(layer.astype(np.uint8), 'RGBA'))
    p.ellipse(17, 17, 31, 31, (250, 250, 252), (220, 224, 234), (150, 156, 176))
    p.ellipse(21.5, 21.5, 26.5, 26.5, (0, 0, 0), None, (130, 136, 156), alpha=0)
    return p.im


def floppy_drive(N):
    p = Pen(N)
    p.poly([(4, 30), (10, 24), (44, 24), (44, 30)], (240, 242, 248), (200, 206, 220))
    p.rect(4, 30, 44, 40, (196, 202, 216), (150, 158, 176))
    p.rect(14, 33, 36, 35, (90, 96, 116), None, None)
    p.rrect(12, 4, 36, 28, 1.2, (110, 140, 230), (50, 80, 180))                    # the disk going in
    p.rect(16, 4, 30, 12, (230, 234, 244), (190, 196, 210))
    p.rect(26, 5, 29, 11, (80, 90, 120), None, None)
    p.rect(15, 16, 33, 27, WHITE, (230, 234, 242), (130, 140, 160))
    return p.im


def usb(N):
    p = Pen(N)
    p.rrect(14, 12, 34, 44, 3, (226, 230, 240), (170, 178, 196))
    p.rect(17, 3, 31, 12, (220, 224, 232), (170, 176, 190))
    p.rect(20, 5, 23, 8, (80, 90, 120), None, None); p.rect(25, 5, 28, 8, (80, 90, 120), None, None)
    p.rrect(17, 18, 31, 30, 1.5, (110, 160, 240), (40, 90, 200))
    p.ellipse(22, 35, 26, 39, (110, 240, 110), None, None)
    return p.im


def zipf(N):
    def b(p):
        p.rect(20, 15, 25, 41, (200, 200, 210), (150, 154, 170))
        for k in range(7):
            p.rect(20 + (k % 2) * 2.5, 16 + k * 3.6, 22.5 + (k % 2) * 2.5, 18 + k * 3.6, (90, 96, 116), None, None)
    p = Pen(N)
    p.paste(_as(folder(N), N))
    b(p)
    return p.im


def garbage(N, full=False):
    """the Garbage Bin: a see-through blue bin with green recycling arrows (XP's own is a bin too)"""
    p = Pen(N)
    if full:
        _page(p, 12, 3, 16, 18, 4, 3)
        p.poly([(22, 6), (34, 2), (38, 14), (26, 18)], (255, 246, 200), (230, 214, 150), (170, 150, 100))
    p.poly([(8, 10), (40, 10), (36, 44), (12, 44)], (190, 220, 250), (120, 170, 230), (70, 110, 180), alpha=210)
    p.ellipse(8, 7, 40, 13, (230, 242, 255), (170, 200, 240), (80, 120, 190), alpha=230)
    p.sheen([(11, 13), (17, 13), (16, 42), (13.5, 42)], 90)
    # two curving green arrows chasing each other
    for k in range(2):
        a0 = k * 180
        p.arc(16, 20, 32, 36, a0 + 20, a0 + 150, (60, 170, 50), 3.2)
        a = math.radians(a0 + 150)
        tx, ty = 24 + 8 * math.cos(a), 28 + 8 * math.sin(a)
        ax, ay = -math.sin(a), math.cos(a)
        p.poly([(tx + ax * 3.2, ty + ay * 3.2), (tx + math.cos(a) * 3.2 - ax, ty + math.sin(a) * 3.2 - ay),
                (tx - math.cos(a) * 3.2 - ax, ty - math.sin(a) * 3.2 - ay)], (90, 200, 70), (50, 150, 40))
    return p.im


def speaker(N):
    p = Pen(N)
    p.rrect(6, 17, 16, 31, 1.5, (226, 230, 240), (160, 168, 186))
    p.poly([(16, 17), (28, 7), (28, 41), (16, 31)], (226, 230, 240), (150, 158, 176))
    for k, r in enumerate((6, 11, 16)):
        p.arc(28 - r, 24 - r, 28 + r, 24 + r, -45, 45, (70, 120, 220), 1.6)
    return p.im


def copyi(N):
    p = Pen(N)
    _page(p, 6, 4, 24, 30, 6, 5)
    _page(p, 18, 14, 24, 30, 6, 5)
    return p.im


def display(N):
    p = Pen(N)
    _monitor(p, 3, 5, 37, 33)
    p.poly([(26, 26), (41, 11), (44, 14), (29, 29), (25.5, 30)], (120, 200, 90), (50, 150, 40))      # a brush
    p.poly([(41, 11), (44, 8), (47, 11), (44, 14)], (200, 140, 60), (150, 90, 30))
    p.poly([(25.5, 30), (26, 26), (29, 29)], (240, 210, 160), (200, 160, 110))
    return p.im


def scrsave(N):
    def stars(p, x0, y0, x1, y1):
        p.rect(x0, y0, x1, y1, (20, 30, 80), (6, 10, 40), None)
        for sx, sy, s in ((10, 12, 1.2), (20, 9, 0.9), (27, 17, 1.4), (14, 20, 0.8), (24, 23, 1.0)):
            p.ellipse(sx - s, sy - s, sx + s, sy + s, (255, 255, 230), None, None)
        p.ellipse(18, 13, 24, 19, (250, 240, 170), (240, 200, 90), None)
    p = Pen(N)
    _monitor(p, 5, 5, 43, 35, stars)
    return p.im


def taskbar(N):
    p = Pen(N)
    p.rrect(3, 6, 45, 34, 1.5, (200, 230, 255), (120, 180, 240), (70, 110, 180))
    p.rect(3, 34, 45, 41, (60, 120, 230), (30, 80, 200), (20, 50, 140))
    p.rrect(3, 34, 14, 41, 3, (110, 200, 90), (50, 150, 40))
    p.rect(16, 35.5, 27, 39.5, (110, 160, 240), (70, 120, 220), None)
    p.rect(37, 34, 45, 41, (80, 160, 240), (40, 120, 220), None)
    return p.im


def palette(N):
    p = Pen(N)
    p.poly([(6, 24), (10, 12), (22, 6), (36, 8), (44, 18), (42, 30), (32, 34), (28, 40), (16, 42), (8, 36)], (250, 230, 190), (220, 180, 120))
    p.ellipse(27, 30, 33, 36, (230, 230, 240), None, None)
    for (cx, cy), c in zip(((14, 18), (22, 12), (32, 14), (38, 22), (14, 30)), ((230, 50, 50), (250, 200, 40), (60, 170, 60), (50, 110, 230), (160, 60, 200))):
        p.ball(cx - 3.2, cy - 3.2, cx + 3.2, cy + 3.2, c)
    return p.im


def picture(N):
    p = Pen(N)
    p.rrect(4, 8, 44, 40, 1.5, WHITE, (226, 230, 238), (120, 130, 150))
    p.rect(7, 11, 41, 37, (120, 190, 250), (210, 236, 255), None)
    p.poly([(7, 37), (16, 26), (24, 32), (30, 25), (41, 37)], (120, 200, 90), (50, 140, 40), None)
    p.ellipse(31, 13, 37, 19, (255, 230, 90), (250, 190, 40), None)
    return p.im


def cpanel(N):
    p = Pen(N)
    p.rrect(5, 5, 43, 43, 3, (110, 160, 240), (40, 90, 200), (30, 60, 140))
    p.rrect(8, 8, 40, 40, 2, (240, 246, 255), (200, 216, 244), None)
    for k, (yy, v) in enumerate(((15, 26), (24, 16), (33, 31))):
        p.line([(12, yy), (36, yy)], (110, 130, 170), 1.2)
        p.rrect(v - 2.2, yy - 3.4, v + 2.2, yy + 3.4, 1, (120, 200, 90), (50, 150, 40))
    return p.im


def taskmgr(N):
    def graph(p, x0, y0, x1, y1):
        p.rect(x0, y0, x1, y1, (10, 20, 10), (0, 10, 0), None)
        for k in range(1, 4):
            p.line([(x0, y0 + k * (y1 - y0) / 4), (x1, y0 + k * (y1 - y0) / 4)], (20, 90, 30), 0.5)
        p.line([(x0 + 1, y1 - 3), (x0 + 6, y1 - 9), (x0 + 11, y1 - 6), (x0 + 16, y1 - 14), (x0 + 22, y1 - 10), (x1 - 1, y1 - 16)], (90, 255, 90), 1.4)
    p = Pen(N)
    _monitor(p, 4, 5, 44, 35, graph)
    return p.im


def users(N):
    p = Pen(N)
    _person(p, 31, 13, (60, 160, 80), (130, 80, 40), sc=1.0)
    _person(p, 17, 18, (60, 120, 220), (40, 30, 30), (200, 150, 110), sc=1.05)
    return p.im


def shield(N, check=False):
    p = Pen(N)
    _shield(p)
    if check:
        p.line([(15, 24), (21, 30), (33, 16)], (255, 255, 255), 3.6)
    else:
        p.ellipse(19, 17, 29, 27, WHITE, (220, 230, 250), None)
        p.rrect(21.5, 25, 26.5, 33, 1.5, WHITE, (220, 230, 250), None)
    return p.im


def paint(N):
    p = Pen(N)
    p.poly([(10, 22), (38, 22), (35, 44), (13, 44)], (200, 230, 255), (120, 170, 230), (70, 110, 180), alpha=200)
    for (x0, x1, top, c) in ((15, 18, 4, (230, 60, 60)), (20, 23, 7, (60, 170, 60)), (25, 28, 3, (50, 110, 230)), (30, 33, 9, (250, 200, 40))):
        p.rect(x0, top + 6, x1, 30, light(c, 0.3), c)
        p.poly([(x0, top + 6), (x1, top + 6), ((x0 + x1) / 2, top)], (230, 200, 160), (190, 150, 110))
    p.sheen([(12, 24), (16, 24), (15.5, 42), (14, 42)], 90)
    return p.im


def _card(p, x, y, ang, suit, red):
    c, s = math.cos(math.radians(ang)), math.sin(math.radians(ang))
    def T(px, py): return (x + px * c - py * s, y + px * s + py * c)
    p.poly([T(-9, -13), T(9, -13), T(9, 13), T(-9, 13)], WHITE, (230, 234, 242), (110, 120, 140))
    col = (220, 40, 40) if red else (30, 30, 40)
    cx, cy = T(0, 0)
    if suit == 'heart':
        p.ellipse(cx - 4.2, cy - 4, cx, cy, col, None, None); p.ellipse(cx, cy - 4, cx + 4.2, cy, col, None, None)
        p.poly([(cx - 4.2, cy - 1.8), (cx + 4.2, cy - 1.8), (cx, cy + 4.5)], col, None, None)
    else:
        p.poly([(cx, cy - 5), (cx + 4, cy), (cx, cy + 5), (cx - 4, cy)], col, None, None)


def cards(N):
    p = Pen(N)
    _card(p, 18, 24, -14, 'spade', False)
    _card(p, 30, 26, 12, 'heart', True)
    return p.im


def media(N):
    p = Pen(N)
    p.ball(4, 4, 44, 44, (250, 150, 40))
    p.poly([(19, 14), (35, 24), (19, 34)], WHITE, (240, 240, 240), None)
    return p.im


def pinball(N):
    p = Pen(N)
    p.poly([(8, 6), (40, 6), (44, 44), (4, 44)], (70, 50, 160), (20, 10, 80))
    p.ball(18, 12, 30, 24, (210, 214, 230))
    p.poly([(9, 36), (20, 40), (19, 42), (8, 39)], (240, 80, 60), (180, 40, 30))
    p.poly([(39, 36), (28, 40), (29, 42), (40, 39)], (240, 80, 60), (180, 40, 30))
    p.ellipse(30, 28, 36, 34, (250, 220, 60), (230, 150, 30))
    return p.im


def photos(N):
    p = Pen(N)
    p.rrect(10, 4, 44, 32, 1.2, WHITE, (226, 230, 238), (120, 130, 150))
    p.rect(13, 7, 41, 29, (250, 200, 120), (240, 140, 60), None)
    p.rrect(4, 16, 38, 44, 1.2, WHITE, (226, 230, 238), (120, 130, 150))
    p.rect(7, 19, 35, 41, (120, 190, 250), (210, 236, 255), None)
    p.poly([(7, 41), (14, 32), (20, 37), (25, 31), (35, 41)], (120, 200, 90), (50, 140, 40), None)
    return p.im


def browser(N):
    """Apex Thundershock: a lightning bolt across the globe"""
    p = Pen(N)
    _globe(p, 5, 5, 43, 43)
    p.poly([(27, 3), (15, 25), (23, 25), (17, 46), (34, 19), (25, 19), (32, 3)], (255, 236, 90), (240, 160, 20), (170, 100, 10))
    return p.im


def network(N):
    p = Pen(N)
    _globe(p, 2, 2, 24, 24)
    _monitor(p, 14, 12, 44, 36)
    return p.im


def admin(N):
    p = Pen(N)
    p.rrect(4, 6, 36, 40, 2, (240, 246, 255), (200, 214, 240), (90, 110, 160))
    for k in range(4):
        p.rect(8, 12 + k * 6, 30, 14 + k * 6, (150, 170, 210), None, None)
    p.poly([(26, 30), (40, 16), (44, 20), (30, 34)], (200, 206, 220), (140, 148, 168))     # a wrench
    p.ellipse(37, 11, 46, 20, (210, 216, 228), (150, 158, 176))
    p.ellipse(40, 14, 43, 17, (240, 246, 255), None, None)
    p.rrect(18, 32, 34, 44, 2, (250, 200, 80), (220, 140, 20))                              # a hammer
    return p.im


def events(N):
    p = Pen(N)
    p.rrect(6, 4, 38, 44, 2, (250, 236, 200), (220, 196, 140), (140, 110, 60))
    p.rect(6, 4, 11, 44, (190, 80, 60), (140, 40, 30))
    for k in range(6):
        p.line([(14, 12 + k * 5), (34, 12 + k * 5)], (170, 140, 90), 0.8)
    p.poly([(32, 24), (44, 44), (20, 44)], (255, 220, 80), (240, 170, 20))
    p.text(30.5, 31, '!', (40, 30, 10), 0.95)
    return p.im


def security(N):
    return shield(N, True)


def server(N):
    p = Pen(N)
    p.rrect(12, 3, 36, 45, 2, (226, 230, 240), (160, 168, 186))
    for k in range(4):
        p.rrect(15, 7 + k * 8, 33, 12.5 + k * 8, 1, (190, 196, 212), (150, 158, 176))
        p.ellipse(29, 8.6 + k * 8, 31.4, 11 + k * 8, (110, 240, 110), None, None)
    return p.im


def sysadmin(N):
    p = Pen(N)
    _monitor(p, 3, 4, 35, 30)
    _gear(p, 36, 34, 10, (150, 160, 180))
    return p.im


def connect(N):
    p = Pen(N)
    _monitor(p, 2, 4, 22, 20)
    _monitor(p, 25, 22, 45, 38)
    p.line([(18, 26), (22, 30), (28, 18)], (70, 180, 60), 1.6)
    return p.im


def mediacenter(N):
    p = Pen(N)
    p.ball(4, 4, 44, 44, (70, 180, 60))
    p.poly([(19, 14), (35, 24), (19, 34)], WHITE, (240, 240, 240), None)
    return p.im


def mouse(N):
    p = Pen(N)
    p.arc(18, 0, 34, 14, 200, 360, (120, 130, 150), 1.2)
    p.rrect(10, 10, 38, 46, 13, WHITE, (210, 216, 228), (120, 130, 150))
    p.line([(24, 10), (24, 24)], (150, 160, 180), 0.9)
    p.rrect(21.5, 13, 26.5, 21, 2.5, (130, 150, 220), (70, 90, 180))
    return p.im


def vpc(N):
    def inner(p, x0, y0, x1, y1):
        p.rect(x0, y0, x1, y1, BLUE_SCREEN[0], BLUE_SCREEN[1], None)
        _monitor(p, x0 + 5, y0 + 3, x1 - 5, y1 - 6)
    p = Pen(N)
    _monitor(p, 3, 4, 45, 36, inner)
    return p.im


def datetime(N):
    p = Pen(N)
    p.rrect(4, 10, 32, 44, 2, WHITE, (226, 232, 242), (120, 130, 150))
    p.rect(4, 10, 32, 17, (240, 80, 60), (190, 40, 30))
    for k in range(4):
        for j in range(4):
            p.rect(7 + j * 6, 20 + k * 5.6, 10.5 + j * 6, 23 + k * 5.6, (170, 186, 220), None, None)
    _clock(p, 22, 2, 46, 26)
    return p.im


def ease(N):
    p = Pen(N)
    p.ball(4, 4, 44, 44, (50, 120, 230))
    p.ellipse(21, 9, 27, 15, WHITE, None, None)
    p.poly([(12, 18), (36, 18), (36, 21), (28, 21), (28, 28), (32, 38), (28.5, 39), (24, 30), (19.5, 39), (16, 38), (20, 28), (20, 21), (12, 21)], WHITE, (230, 236, 250), None)
    return p.im


def pos(N):
    p = Pen(N)
    p.poly([(4, 30), (44, 30), (42, 44), (6, 44)], (226, 230, 240), (160, 168, 186))
    p.rrect(8, 12, 40, 30, 2, (90, 96, 116), (50, 54, 70))
    p.rect(11, 15, 37, 22, (110, 220, 120), (60, 160, 70), None)
    p.text(13, 15.6, '$12', (20, 60, 20), 0.85)
    return p.im


def rdp(N):
    p = Pen(N)
    _monitor(p, 3, 4, 35, 30)
    _arrow_round(p, 36, 34, 9, (70, 140, 230), 'right')
    return p.im


def inventory(N):
    p = Pen(N)
    for (x, y) in ((4, 26), (22, 26), (13, 10)):
        p.poly([(x, y + 4), (x + 4, y), (x + 22, y), (x + 18, y + 4)], (250, 220, 160), (230, 190, 120))
        p.rect(x, y + 4, x + 18, y + 18, (230, 190, 120), (200, 150, 80))
        p.rect(x + 7, y + 4, x + 11, y + 9, (180, 120, 60), None, None)
    return p.im


def policy(N):
    p = Pen(N)
    _page(p, 4, 4, 28, 38, 7, 8)
    q = Pen(N)
    _shield(q)
    small = q.im.resize((N * 22 // 48, N * 22 // 48), Image.LANCZOS)
    p.im.alpha_composite(small, (N * 24 // 48, N * 24 // 48))
    return p.im


def classroom(N):
    p = Pen(N)
    p.rrect(3, 5, 45, 35, 1.5, (180, 120, 60), (130, 80, 30))
    p.rect(6, 8, 42, 32, (60, 120, 80), (30, 80, 50), None)
    p.line([(10, 14), (24, 14)], (240, 240, 240), 0.9)
    p.line([(10, 20), (30, 20)], (240, 240, 240), 0.9)
    p.line([(30, 34), (38, 44)], (130, 80, 30), 1.6); p.line([(18, 34), (10, 44)], (130, 80, 30), 1.6)
    return p.im


def mine(N):
    p = Pen(N)
    for k in range(8):
        a = k * math.pi / 4
        p.line([(24 + 8 * math.cos(a), 26 + 8 * math.sin(a)), (24 + 18 * math.cos(a), 26 + 18 * math.sin(a))], (40, 44, 56), 2.2)
    p.ball(12, 14, 36, 38, (70, 74, 90))
    return p.im


def setup(N):
    p = Pen(N)
    p.poly([(6, 18), (24, 10), (42, 18), (24, 26)], (250, 220, 160), (230, 190, 120))
    p.poly([(6, 18), (24, 26), (24, 46), (6, 38)], (230, 190, 120), (200, 150, 80))
    p.poly([(24, 26), (42, 18), (42, 38), (24, 46)], (210, 160, 90), (170, 120, 60))
    q = Pen(N); qi = cd(N)
    small = qi.resize((N * 26 // 48, N * 26 // 48), Image.LANCZOS)
    p.im.alpha_composite(small, (N * 12 // 48, 0))
    return p.im


def msg(N, kind):
    p = Pen(N)
    if kind == 'error':
        p.ball(3, 3, 45, 45, (230, 60, 50))
        p.line([(16, 16), (32, 32)], WHITE, 4.5); p.line([(32, 16), (16, 32)], WHITE, 4.5)
    elif kind == 'warn':
        p.poly([(24, 3), (46, 42), (2, 42)], (255, 226, 90), (240, 176, 20), (170, 110, 10))
        p.rrect(22, 14, 26, 31, 2, (40, 30, 10), None, None)
        p.ellipse(21.8, 33.5, 26.2, 38, (40, 30, 10), None, None)
    elif kind == 'info':
        p.ball(3, 3, 45, 45, (60, 130, 230))
        p.ellipse(21, 9, 27, 15, WHITE, None, None)
        p.rrect(21, 18, 27, 38, 2, WHITE, None, None)
    else:
        p.ball(3, 3, 45, 45, (60, 130, 230))
        p.arc(15, 8, 33, 26, 180, 400, WHITE, 4.2)
        p.rect(22, 25, 26.2, 31, WHITE, None, None)
        p.ellipse(21.8, 33, 26.4, 37.6, WHITE, None, None)
    return p.im


def keyboard(N):
    p = Pen(N)
    p.poly([(2, 26), (8, 14), (46, 14), (46, 26)], (240, 242, 248), (200, 206, 220))
    p.poly([(2, 26), (46, 26), (46, 34), (2, 34)], (196, 202, 216), (150, 158, 176))
    for r in range(3):
        for c in range(8):
            x = 8 + c * 4.6 - r * 1.6
            p.rect(x, 16 + r * 3.4, x + 3.4, 18.6 + r * 3.4, WHITE, (220, 226, 236), (150, 158, 176))
    return p.im


def fonts(N):
    def b(p):
        p.rrect(18, 20, 44, 42, 2, WHITE, (226, 232, 242), (120, 130, 150))
        p.text(21, 25, 'Aa', (50, 90, 200), 1.9)
    return _badge(N, b)


def printer(N):
    p = Pen(N)
    _page(p, 13, 2, 22, 16, 4, 3)
    p.poly([(4, 24), (10, 16), (40, 16), (44, 24)], (240, 242, 248), (200, 206, 220))
    p.rrect(4, 24, 44, 38, 1.5, (210, 214, 228), (150, 158, 176))
    p.rect(10, 34, 38, 42, WHITE, (226, 230, 240), (130, 140, 160))
    p.ellipse(37, 27, 40, 30, (110, 240, 110), None, None)
    return p.im


def gamectl(N):
    p = Pen(N)
    p.rrect(4, 16, 44, 36, 9, (110, 118, 140), (50, 56, 76))
    p.rect(11, 23, 19, 26, (220, 224, 236), None, None); p.rect(13.5, 20.5, 16.5, 28.5, (220, 224, 236), None, None)
    for (cx, cy), c in zip(((33, 22), (37, 26), (29, 26), (33, 30)), ((230, 60, 50), (60, 170, 60), (50, 110, 230), (250, 200, 40))):
        p.ball(cx - 2.2, cy - 2.2, cx + 2.2, cy + 2.2, c, None)
    return p.im


def hardware(N):
    p = Pen(N)
    p.rrect(4, 12, 44, 36, 1.5, (90, 180, 100), (40, 120, 50))
    for k in range(9):
        p.rect(7 + k * 4, 36, 9.5 + k * 4, 41, (250, 210, 80), (220, 160, 30), None)
    p.rrect(10, 17, 24, 30, 1, (60, 64, 80), (30, 32, 44))
    p.rrect(28, 17, 40, 24, 1, (200, 204, 216), (150, 156, 170))
    return p.im


def mail(N):
    p = Pen(N)
    p.rrect(4, 12, 44, 40, 1.5, WHITE, (220, 228, 242), (110, 120, 150))
    p.poly([(4.5, 12.5), (24, 28), (43.5, 12.5)], (240, 244, 252), (200, 210, 230), (110, 120, 150))
    p.line([(4.5, 39.5), (19, 25)], (150, 160, 190), 0.8)
    p.line([(43.5, 39.5), (29, 25)], (150, 160, 190), 0.8)
    return p.im


def themes(N):
    p = Pen(N)
    def scr(pp, x0, y0, x1, y1):
        pp.rect(x0, y0, x1, y1, (150, 210, 250), (80, 160, 230), None)
        pp.poly([(x0, y1), (x0 + 8, y1 - 7), (x0 + 14, y1 - 3), (x1, y1 - 9), (x1, y1)], (120, 200, 90), (60, 150, 50), None)
    _monitor(p, 3, 5, 37, 33, scr)
    q = palette(N).resize((N * 24 // 48, N * 24 // 48), Image.LANCZOS)
    p.im.alpha_composite(q, (N * 23 // 48, N * 22 // 48))
    return p.im


def system(N):
    p = Pen(N)
    p.paste(_as(computer(N), N))
    p.ball(28, 28, 46, 46, (70, 180, 60))
    p.line([(32, 37), (36, 41), (42, 32)], WHITE, 2.2)
    return p.im


ICONS = {
    'PC': computer, 'FOLDER': folder, 'FDOCS': f_documents, 'FDESK': f_desktop, 'FDOWN': f_downloads, 'FMUSIC': f_music,
    'FPICS': f_pictures, 'FVIDS': f_videos, 'DOC': document, 'TXT': lambda N: document(N, True), 'NOTE': notepad,
    'CMD': cmd, 'HDD': hdd, 'CD': cd, 'FLOPPY': floppy_drive, 'USBDRV': usb, 'ZIP': zipf, 'GARBAGE': garbage,
    'GARBFULL': lambda N: garbage(N, True), 'SPEAKER': speaker, 'COPY': copyi, 'DISPLAY': display, 'SCRSAVE': scrsave,
    'TASKBAR': taskbar, 'PALETTE': palette, 'PICTURE': picture, 'CPANEL': cpanel, 'TASKMGR': taskmgr, 'USERS': users,
    'SHIELD': shield, 'PAINT': paint, 'CARDS': cards, 'MEDIA': media, 'PINBALL': pinball, 'PHOTOS': photos,
    'BROWSER': browser, 'NETWORK': network, 'ADMIN': admin, 'EVENTS': events, 'SECURE': security, 'SERVER': server,
    'SYSADMIN': sysadmin, 'CONNECT': connect, 'MEDIACTR': mediacenter, 'MOUSE': mouse, 'VPC': vpc, 'DATETIME': datetime,
    'EASE': ease, 'POS': pos, 'RDP': rdp, 'INVENT': inventory, 'POLICY': policy, 'CLASS': classroom, 'MINE': mine,
    'SETUP': setup, 'KEYBD': keyboard, 'FONTS': fonts, 'PRINTER': printer, 'GAMECTL': gamectl, 'HARDWR': hardware,
    'MAIL': mail, 'THEMES': themes, 'SYSTEM': system, 'FOLDOPT': f_options,
    'MBERROR': lambda N: msg(N, 'error'), 'MBWARN': lambda N: msg(N, 'warn'),
    'MBINFO': lambda N: msg(N, 'info'), 'MBQUEST': lambda N: msg(N, 'question'),
}


def draw(name, size):
    """the icon for showing at size pixels: drawn large, with its soft shadow"""
    N = max(192, size * 4)
    return shadowed(ICONS[name](N))


if __name__ == '__main__':
    import sys
    names = list(ICONS)
    cols = 10
    sheet = Image.new('RGBA', (cols * 60, ((len(names) + cols - 1) // cols) * 60 + 30), (255, 255, 255, 255))
    for i, n in enumerate(names):
        im = draw(n, 48).resize((48, 48), Image.LANCZOS)
        sheet.alpha_composite(im, ((i % cols) * 60 + 6, (i // cols) * 60 + 6))
    big = Image.new('RGBA', (sheet.width * 2, sheet.height * 2))
    sheet.resize(big.size, Image.NEAREST).save(sys.argv[1] if len(sys.argv) > 1 else 'xp.png')
