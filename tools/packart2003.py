"""packart2003.py - icons and sample media for ApexOS 2003's Multimedia and Board Games CDs (used by mkpacks.py).
All drawn and made here: ApexSoft's own."""
import os, math, random, struct, io
from PIL import Image, ImageDraw
from w2kicons import Pen, _page, _folder, BLACK, WHITE


def shadow(p, x0, y0, x1, y1):
    sh = Image.new('RGBA', p.im.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([x0 * p.u, y0 * p.u, x1 * p.u, y1 * p.u], fill=(0, 0, 0, 70))
    p.im.alpha_composite(sh)


def _star(cx, cy, r):
    return [(cx + r * math.cos(math.radians(-90 + k * 36)) * (1 if k % 2 == 0 else 0.45), cy + r * math.sin(math.radians(-90 + k * 36)) * (1 if k % 2 == 0 else 0.45)) for k in range(10)]


def i_moviemk(N, ow):
    """Movie Maker 2: a film reel over a strip of film, and a star"""
    p = Pen(N, ow)
    shadow(p, 4, 40, 44, 46)
    p.rect(4, 24, 44, 40, (40, 40, 52))
    for x in range(6, 44, 6): p.rect(x, 25.5, x + 3, 28, WHITE, None); p.rect(x, 36.5, x + 3, 39, WHITE, None)
    p.grad([(8, 29), (24, 29), (24, 35), (8, 35)], (130, 190, 255), (60, 120, 220))
    p.grad([(26, 29), (42, 29), (42, 35), (26, 35)], (255, 210, 110), (240, 140, 40))
    p.ball(10, 2, 30, 22, (120, 130, 150), (50, 56, 70))
    for a in range(0, 360, 72):
        x, y = 20 + 6 * math.cos(math.radians(a)), 12 + 6 * math.sin(math.radians(a))
        p.ellipse(x - 2.4, y - 2.4, x + 2.4, y + 2.4, (30, 34, 44), None)
    p.ellipse(18.5, 10.5, 21.5, 13.5, (220, 220, 230), None)
    p.poly(_star(38, 12, 7.5), (255, 220, 60))
    return p.im


def i_photostory(N, ow):
    """Photo Story: three photos fanned out, and a play button"""
    p = Pen(N, ow)
    shadow(p, 4, 40, 42, 46)
    for dx, col in [(-6, (120, 200, 120)), (0, (250, 170, 90)), (6, (110, 170, 250))]:
        x0, y0 = 10 + dx, 8 + abs(dx) * 0.5
        p.poly([(x0, y0 + dx * 0.4), (x0 + 26, y0 - dx * 0.4), (x0 + 26, y0 + 22 - dx * 0.4), (x0, y0 + 22 + dx * 0.4)], WHITE)
        p.poly([(x0 + 2.5, y0 + 2.5 + dx * 0.4), (x0 + 23.5, y0 + 2.5 - dx * 0.4), (x0 + 23.5, y0 + 19 - dx * 0.4), (x0 + 2.5, y0 + 19 + dx * 0.4)], col, None)
    p.ball(26, 24, 44, 42, (120, 220, 120), (30, 140, 50))
    p.poly([(32, 28.5), (40, 33), (32, 37.5)], WHITE, None)
    return p.im


def i_musicmix(N, ow):
    """Music Mixer: faders, with coloured loops above them"""
    p = Pen(N, ow)
    shadow(p, 4, 40, 44, 46)
    p.box(3, 10, 40, 30, 4, ((70, 74, 90), (50, 54, 66), (30, 32, 40)))
    for k, (y, col) in enumerate([(20, (230, 90, 60)), (28, (60, 120, 230)), (16, (80, 180, 90)), (24, (220, 170, 40))]):
        x = 9 + k * 9
        p.line([(x, 14), (x, 36)], (20, 20, 26), 1.6)
        p.rect(x - 3.2, y - 2, x + 3.2, y + 2, col)
    for k, col in enumerate([(230, 90, 60), (220, 170, 40), (80, 180, 90), (60, 120, 230)]):
        p.rect(4 + k * 10, 3, 13 + k * 10, 8, col)
    return p.im


def _disc(p, x0, y0, x1, y1):
    p.ball(x0, y0, x1, y1, (236, 240, 252), (150, 160, 190))
    w = x1 - x0
    for k, c in enumerate([(255, 140, 140), (255, 225, 110), (130, 230, 150), (120, 180, 255)]):
        f = 0.12 + k * 0.06
        p.arc(x0 + w * f, y0 + w * f, x1 - w * f, y1 - w * f, 200, 260, c, 1.6)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    p.ellipse(cx - w * 0.14, cy - w * 0.14, cx + w * 0.14, cy + w * 0.14, (210, 210, 220))
    p.ellipse(cx - w * 0.06, cy - w * 0.06, cx + w * 0.06, cy + w * 0.06, WHITE)


def i_cdburner(N, ow):
    """the CD Burner Wizard: a disc and a flame"""
    p = Pen(N, ow)
    shadow(p, 4, 40, 40, 46)
    _disc(p, 3, 6, 39, 42)
    p.poly([(36, 46), (28, 38), (29, 28), (33, 32), (35, 20), (40, 28), (42, 24), (46, 34), (44, 42)], (250, 110, 30))
    p.poly([(37, 45), (32, 39), (34, 32), (37, 35), (39, 29), (43, 37), (41, 43)], (255, 220, 70), None)
    return p.im


def i_cddata(N, ow):
    p = Pen(N, ow)
    _disc(p, 2, 10, 34, 42)
    _page(p, 26, 4, 18, 22, 5, 0)
    for k in range(3): p.line([(29, 12 + k * 4), (41, 12 + k * 4)], (90, 100, 130), 1.2)
    return p.im


def i_cdaudio(N, ow):
    p = Pen(N, ow)
    _disc(p, 2, 10, 34, 42)
    p.line([(40, 6), (40, 30)], (30, 60, 160), 2.6)
    p.poly([(40, 6), (47, 9), (47, 14), (40, 11)], (30, 60, 160))
    p.ellipse(33, 27, 41, 34, (30, 60, 160))
    return p.im


def i_cdcopy(N, ow):
    p = Pen(N, ow)
    _disc(p, 14, 2, 44, 32)
    _disc(p, 2, 14, 32, 44)
    p.poly([(34, 34), (42, 34), (42, 30), (47, 37), (42, 44), (42, 40), (34, 40)], (60, 170, 70))
    return p.im


def i_cdlabel(N, ow):
    p = Pen(N, ow)
    _disc(p, 2, 4, 40, 42)
    p.poly([(26, 30), (44, 12), (48, 16), (30, 34), (24, 36)], (250, 200, 60))
    p.poly([(24, 36), (26, 30), (30, 34)], (60, 50, 40))
    return p.im


def i_file(N, ow):
    p = Pen(N, ow)
    _page(p, 8, 4, 28, 40, 8, 0)
    return p.im


def i_folder(N, ow):
    p = Pen(N, ow)
    _folder(p)
    return p.im


def i_song(N, ow):
    p = Pen(N, ow)
    p.line([(30, 6), (30, 34)], (30, 60, 160), 3.5)
    p.poly([(30, 6), (42, 12), (42, 19), (30, 13)], (30, 60, 160))
    p.ellipse(16, 30, 31, 42, (30, 60, 160))
    return p.im


def i_title(N, ow):
    p = Pen(N, ow)
    p.rect(3, 8, 45, 40, (20, 40, 120))
    p.text(8, 18, 'Aa', WHITE, 1.6)
    p.line([(9, 33), (39, 33)], (255, 230, 150), 2.0)
    return p.im


def i_mm2003(N, ow):
    """ApexOS 2003 Multimedia: a film frame, a disc and a play button"""
    p = Pen(N, ow)
    shadow(p, 4, 40, 44, 46)
    p.rect(22, 3, 46, 24, (40, 40, 52))
    for y in range(5, 24, 5): p.rect(23.5, y, 25.5, y + 2.5, WHITE, None); p.rect(42.5, y, 44.5, y + 2.5, WHITE, None)
    p.grad([(27, 6), (41, 6), (41, 21), (27, 21)], (255, 200, 100), (240, 120, 40), None)
    _disc(p, 2, 14, 32, 44)
    p.ball(30, 30, 46, 46, (120, 220, 120), (30, 140, 50))
    p.poly([(35.5, 34), (42, 38), (35.5, 42)], WHITE, None)
    return p.im


def _die(p, x, y, s):
    p.box(x, y, s, s, s * 0.28, ((255, 255, 255), (220, 220, 225), (170, 170, 180)))


def i_board3d(N, ow):
    """Apex Board Games: a tilted board with a red piece and a die"""
    p = Pen(N, ow)
    shadow(p, 2, 38, 46, 46)
    for r in range(4):
        for c in range(4):
            x0, y0 = 8 + c * 9 - r * 2, 18 + r * 6
            p.poly([(x0, y0), (x0 + 9, y0), (x0 + 7, y0 + 6), (x0 - 2, y0 + 6)], (60, 40, 30) if (r + c) % 2 else (230, 210, 170), None)
    p.ellipse(14, 21, 24, 28, (200, 30, 30)); p.rect(14, 22, 24, 24.5, (200, 30, 30), None); p.ellipse(14, 18, 24, 25, (250, 90, 80))
    _die(p, 30, 2, 12)
    for (x, y) in ((33, 5), (39, 11), (36, 8)): p.ellipse(x - 1.4, y - 1.4, x + 1.4, y + 1.4, BLACK, None)
    return p.im


def i_backgammon(N, ow):
    p = Pen(N, ow)
    shadow(p, 4, 40, 44, 46)
    p.box(3, 6, 36, 28, 4, ((160, 100, 50), (120, 72, 36), (80, 46, 20)))
    p.rect(6, 9, 37, 32, (240, 226, 190), None)
    for k in range(6):
        x = 6 + k * 5.15
        p.poly([(x, 9), (x + 5.15, 9), (x + 2.6, 19.5)], (180, 40, 40) if k % 2 else (40, 70, 140), None)
        p.poly([(x, 32), (x + 5.15, 32), (x + 2.6, 21.5)], (40, 70, 140) if k % 2 else (180, 40, 40), None)
    for k in range(3): p.ellipse(8, 26 - k * 4, 13, 31 - k * 4, WHITE)
    for k in range(2): p.ellipse(29, 10 + k * 4, 34, 15 + k * 4, (40, 30, 30))
    _die(p, 33, 30, 11)
    p.ellipse(37, 34, 39.6, 36.6, BLACK, None)
    return p.im


def i_checkers3d(N, ow):
    p = Pen(N, ow)
    shadow(p, 2, 38, 46, 46)
    for r in range(4):
        for c in range(5):
            x0, y0 = 8 + c * 7.4 - r * 2.2, 14 + r * 6.5
            p.poly([(x0, y0), (x0 + 7.4, y0), (x0 + 5.2, y0 + 6.5), (x0 - 2.2, y0 + 6.5)], (40, 40, 40) if (r + c) % 2 else (210, 40, 40), None)
    for (x, y, col, top) in ((12, 20, (225, 225, 215), (255, 255, 250)), (27, 27, (30, 30, 34), (90, 90, 96))):
        p.ellipse(x, y + 3, x + 12, y + 9, col); p.rect(x, y + 3, x + 12, y + 6, col, None); p.ellipse(x, y, x + 12, y + 6, top)
    p.poly([(30, 26), (31.5, 21.5), (33, 24.5), (34.5, 20.5), (36, 24.5), (37.5, 21.5), (39, 26)], (255, 210, 60))
    return p.im


def sample_video(path, seed=5):
    """a short sample video: a hot-air balloon drifting over hills as the sun goes down
    (an AVI of MJPEG frames and PCM sound, 320 x 240, 12 frames a second, 8 seconds)"""
    import numpy as np
    W, H, FPS, SECS = 320, 240, 12, 8
    rng = random.Random(seed)
    clouds = [(rng.uniform(0, W), rng.uniform(20, 90), rng.uniform(18, 40), rng.uniform(4, 12)) for _ in range(6)]
    frames = []
    for f in range(FPS * SECS):
        t = f / (FPS * SECS)
        im = Image.new('RGB', (W, H)); dr = ImageDraw.Draw(im)
        top = (int(70 - 30 * t), int(140 - 70 * t), int(230 - 90 * t)); bot = (int(200 + 55 * t), int(220 - 60 * t), int(240 - 120 * t))
        for y in range(H):
            k = y / H
            dr.line([(0, y), (W, y)], tuple(int(top[i] + (bot[i] - top[i]) * k) for i in range(3)))
        sy = 70 + 110 * t
        dr.ellipse((208, sy - 22, 252, sy + 22), fill=(255, int(240 - 60 * t), int(150 - 80 * t)))
        for (cx, cy, r, sp) in clouds:
            x = (cx + sp * f / FPS) % (W + 80) - 40
            for k in range(3): dr.ellipse((x + k * r * 0.6 - r, cy - r * 0.5, x + k * r * 0.6 + r * 0.4, cy + r * 0.5), fill=(255, 255, 255) if t < 0.6 else (255, 220, 210))
        for (off, col, amp) in ((0, (60, 120, 60), 18), (40, (40, 95, 45), 24)):
            pts = [(x, 170 + off * 0.6 - amp * math.sin(x / 50.0 + off)) for x in range(0, W + 8, 8)]
            dr.polygon(pts + [(W, H), (0, H)], fill=col)
        bx, by = 40 + 230 * t, 120 - 40 * math.sin(t * math.pi) + 4 * math.sin(f / 5.0)
        for k, c in enumerate([(230, 60, 60), (250, 200, 60), (230, 60, 60), (250, 200, 60), (60, 120, 230)]):
            w2 = 22 * (5 - k) / 5
            dr.ellipse((bx - w2, by - 30, bx + w2, by + 26), fill=c)
        dr.polygon([(bx - 16, by + 12), (bx + 16, by + 12), (bx + 4, by + 30), (bx - 4, by + 30)], fill=(200, 50, 50))
        dr.line([(bx - 4, by + 30), (bx - 5, by + 38)], fill=(60, 40, 20)); dr.line([(bx + 4, by + 30), (bx + 5, by + 38)], fill=(60, 40, 20))
        dr.rectangle((bx - 6, by + 38, bx + 6, by + 46), fill=(140, 90, 40), outline=(70, 40, 20))
        b = io.BytesIO(); im.save(b, 'JPEG', quality=80); frames.append(b.getvalue())
    R = 22050
    n = R * SECS
    tt = np.arange(n) / R
    nz = np.random.RandomState(seed).uniform(-1, 1, n)
    wind = np.convolve(nz, np.ones(60) / 60, 'same'); wind /= (np.abs(wind).max() or 1)
    wind *= 0.6 + 0.4 * np.sin(2 * np.pi * 0.3 * tt)
    burner = np.zeros(n)
    for start in (2.0, 5.5):
        a, b2 = int(start * R), int((start + 0.9) * R)
        m = np.arange(b2 - a)
        burner[a:b2] = nz[a:b2] * np.minimum(1, np.minimum(m, (b2 - a) - m) / 1500.0)
    bird = np.sin(2 * np.pi * (2600 + 500 * np.sin(2 * np.pi * 9 * tt)) * tt) * ((tt % 3.0) < 0.25) * 0.15
    mono = wind * 0.3 + burner * 0.35 + bird
    mono = (mono / (np.abs(mono).max() or 1) * 0.6 * 32767).astype('<i2')
    pcm = np.repeat(mono, 2)
    spf = R // FPS
    movi = b''; idx = b''
    for f, jpg in enumerate(frames):
        idx += b'00dc' + struct.pack('<III', 0x10, 4 + len(movi), len(jpg))
        movi += b'00dc' + struct.pack('<I', len(jpg)) + jpg + (b'\0' if len(jpg) & 1 else b'')
        a = pcm[f * spf * 2:(f + 1) * spf * 2].tobytes()
        idx += b'01wb' + struct.pack('<III', 0x10, 4 + len(movi), len(a))
        movi += b'01wb' + struct.pack('<I', len(a)) + a
    def chunk(k, d): return k + struct.pack('<I', len(d)) + d + (b'\0' if len(d) & 1 else b'')
    def lst(k, d): return b'LIST' + struct.pack('<I', len(d) + 4) + k + d
    mx = max(len(j) for j in frames)
    avih = struct.pack('<14I', 1000000 // FPS, mx * FPS + R * 4, 0, 0x10, len(frames), 0, 2, mx + 8, W, H, 0, 0, 0, 0)
    vstrh = b'vids' + b'MJPG' + struct.pack('<IHHIIIIIIIIhhhh', 0, 0, 0, 0, 1, FPS, 0, len(frames), mx, 0xFFFFFFFF, 0, 0, 0, W, H)
    vstrf = struct.pack('<IiiHH4sIiiII', 40, W, H, 1, 24, b'MJPG', W * H * 3, 0, 0, 0, 0)
    astrh = b'auds' + struct.pack('<IIHHIIIIIIIIhhhh', 0, 0, 0, 0, 0, 1, R, 0, n, spf * 4, 0xFFFFFFFF, 4, 0, 0, 0, 0)
    astrf = struct.pack('<HHIIHHH', 1, 2, R, R * 4, 4, 16, 0)
    hdrl = lst(b'hdrl', chunk(b'avih', avih) + lst(b'strl', chunk(b'strh', vstrh) + chunk(b'strf', vstrf)) + lst(b'strl', chunk(b'strh', astrh) + chunk(b'strf', astrf)))
    body = b'AVI ' + hdrl + lst(b'movi', movi) + chunk(b'idx1', idx)
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)


def tune(path, seed, bpm, prog, scale_root, style):
    """an original tune: chords, a bass line, a melody and drums (22050 Hz, 16-bit, stereo)"""
    import numpy as np
    R = 22050
    rng = random.Random(seed)
    beat = 60.0 / bpm
    bars = len(prog) * 4
    n = int(R * beat * 4 * bars) + R
    L = np.zeros(n); Rr = np.zeros(n)
    def note(f, t0, dur, amp, kind='sine', pan=0.5):
        a, b = int(t0 * R), int((t0 + dur) * R)
        if a >= n: return
        b = min(b, n)
        t = np.arange(b - a) / R
        if kind == 'sine': w = np.sin(2 * np.pi * f * t) + 0.3 * np.sin(4 * np.pi * f * t)
        elif kind == 'pad': w = sum(np.sin(2 * np.pi * f * (1 + d) * t) for d in (-0.004, 0, 0.004)) / 3
        elif kind == 'pluck': w = np.sign(np.sin(2 * np.pi * f * t)) * 0.4 + np.sin(2 * np.pi * f * t) * 0.6
        elif kind == 'bell': w = np.sin(2 * np.pi * f * t) + 0.5 * np.sin(2 * np.pi * f * 2.76 * t) * np.exp(-t * 6)
        env = np.minimum(1, t / 0.01) * (np.exp(-t * (2.5 if kind != 'pad' else 0.4)))
        if kind == 'pad': env = np.minimum(1, t / 0.4) * np.minimum(1, (dur - t) / 0.4).clip(0)
        L[a:b] += w * env * amp * (1 - pan); Rr[a:b] += w * env * amp * pan
    def hz(semi): return 440.0 * 2 ** ((semi - 9) / 12.0)
    major = [0, 2, 4, 5, 7, 9, 11]
    t = 0.0
    for rep in range(4):
        for ch in prog:
            root = scale_root + major[ch % 7] + (12 if ch >= 7 else 0)
            tri = [root, root + (major[(ch + 2) % 7] - major[ch % 7]) % 12, root + (major[(ch + 4) % 7] - major[ch % 7]) % 12]
            for k, s2 in enumerate(tri): note(hz(s2), t, beat * 4, 0.10, 'pad', 0.3 + 0.2 * k)
            for b2 in range(4):
                note(hz(root - 24 + (7 if b2 == 2 else 0)), t + b2 * beat, beat * 0.9, 0.28, 'pluck', 0.5)
                if style != 'calm':     # drums: a kick, a snare (noise), a hat
                    a = int((t + b2 * beat) * R)
                    if a + 4000 < n:
                        tt = np.arange(4000) / R
                        if b2 % 2 == 0:
                            k2 = np.sin(2 * np.pi * (60 + 80 * np.exp(-tt * 30)) * tt) * np.exp(-tt * 12) * 0.5
                        else:
                            k2 = np.array([rng.uniform(-1, 1) for _ in range(4000)]) * np.exp(-tt * 25) * 0.25
                        L[a:a + 4000] += k2; Rr[a:a + 4000] += k2
            # a melody: notes of the scale near the chord
            steps = 8 if style == 'lively' else 4
            for m in range(steps):
                if rng.random() < 0.2: continue
                deg = ch + rng.choice([0, 2, 4, 7, 2, 4])
                s3 = scale_root + 12 + major[deg % 7] + 12 * (deg // 7)
                note(hz(s3), t + m * beat * 4 / steps, beat * 4 / steps * 1.4, 0.16, 'bell' if style == 'calm' else 'sine', 0.65)
            t += beat * 4
    mx = max(np.abs(L).max(), np.abs(Rr).max()) or 1
    fade = np.minimum(1, (n - np.arange(n)) / (R * 2.0))
    L = (L / mx * 0.85 * fade * 32767).astype('<i2'); Rr = (Rr / mx * 0.85 * fade * 32767).astype('<i2')
    data = np.empty(n * 2, '<i2'); data[0::2] = L; data[1::2] = Rr
    title = os.path.splitext(os.path.basename(path))[0]
    def sub(k, v):
        b = v.encode() + b'\0'
        if len(b) & 1: b += b'\0'
        return k + struct.pack('<I', len(b)) + b
    info = b'INFO' + sub(b'INAM', title) + sub(b'IART', 'ApexSoft') + sub(b'IPRD', 'ApexOS 2003 Sample Music')
    pcm = data.tobytes()
    fmt = struct.pack('<HHIIHH', 1, 2, R, R * 4, 4, 16)
    body = b'WAVE' + b'fmt ' + struct.pack('<I', 16) + fmt + b'LIST' + struct.pack('<I', len(info)) + info + b'data' + struct.pack('<I', len(pcm)) + pcm
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)


TUNES = [('Blue Horizon.wav', 41, 104, [0, 5, 3, 4], 7, 'lively'),
         ('Golden Afternoon.wav', 52, 88, [3, 0, 4, 5], 0, 'calm'),
         ('Skyline Run.wav', 63, 122, [5, 4, 3, 4], 9, 'lively')]


def pictures(d):
    """four sample pictures, drawn here: a sunset over the sea, mountains and a lake, a city at night, a field of flowers"""
    from PIL import ImageFilter
    W, H = 640, 480
    rng = random.Random(7)
    def sky(dr, top, bot, h):
        for y in range(h):
            t = y / h
            dr.line([(0, y), (W, y)], tuple(int(top[k] + (bot[k] - top[k]) * t) for k in range(3)))
    im = Image.new('RGB', (W, H)); dr = ImageDraw.Draw(im)
    sky(dr, (40, 30, 110), (255, 150, 70), 300)
    dr.ellipse((250, 200, 390, 340), fill=(255, 220, 120))
    for y in range(300, H):
        t = (y - 300) / 180
        dr.line([(0, y), (W, y)], (int(200 - 150 * t), int(110 - 70 * t), int(90 + 20 * t)))
    for k in range(60):
        y = 305 + k * 3; w2 = 70 - k
        if w2 > 4: dr.line([(320 - w2, y), (320 + w2, y)], (255, 210, 130))
    im.save(os.path.join(d, 'Sunset Over the Sea.jpg'), quality=88)
    im = Image.new('RGB', (W, H)); dr = ImageDraw.Draw(im)
    sky(dr, (90, 150, 230), (200, 230, 255), 280)
    for (x0, peak, col) in ((-80, 90, (90, 100, 130)), (200, 60, (70, 80, 110)), (420, 110, (100, 110, 140))):
        dr.polygon([(x0, 300), (x0 + 180, peak), (x0 + 360, 300)], fill=col)
        dr.polygon([(x0 + 140, peak + 40), (x0 + 180, peak), (x0 + 220, peak + 40), (x0 + 190, peak + 30), (x0 + 170, peak + 45)], fill=(250, 250, 255))
    dr.rectangle((0, 300, W, 340), fill=(50, 110, 60))
    for y in range(340, H): dr.line([(0, y), (W, y)], (60, 120 + (y - 340) // 6, 170))
    for i in range(40): x = rng.randint(0, W); dr.polygon([(x, 300), (x + 8, 270 - rng.randint(0, 20)), (x + 16, 300)], fill=(30, 80, 40))
    im.save(os.path.join(d, 'Mountain Lake.jpg'), quality=88)
    im = Image.new('RGB', (W, H)); dr = ImageDraw.Draw(im)
    sky(dr, (5, 5, 30), (40, 30, 90), H)
    for i in range(120): x, y = rng.randint(0, W), rng.randint(0, 200); dr.point((x, y), fill=(255, 255, 230))
    dr.ellipse((500, 40, 560, 100), fill=(240, 240, 220))
    x = 0
    while x < W:
        bw, bh = rng.randint(40, 90), rng.randint(120, 330)
        dr.rectangle((x, H - bh, x + bw, H), fill=(20, 22, 40))
        for wy in range(H - bh + 10, H - 10, 14):
            for wx in range(x + 6, x + bw - 8, 12):
                if rng.random() < 0.45: dr.rectangle((wx, wy, wx + 6, wy + 8), fill=rng.choice([(255, 220, 120), (255, 240, 180), (180, 220, 255)]))
        x += bw + rng.randint(2, 10)
    im.save(os.path.join(d, 'City at Night.jpg'), quality=88)
    im = Image.new('RGB', (W, H)); dr = ImageDraw.Draw(im)
    sky(dr, (100, 170, 250), (220, 240, 255), 220)
    for y in range(220, H): dr.line([(0, y), (W, y)], (70, 150 - (y - 220) // 5, 50))
    for i in range(900):
        y = rng.randint(225, H); s2 = 2 + (y - 220) // 25
        x = rng.randint(0, W)
        dr.ellipse((x - s2, y - s2, x + s2, y + s2), fill=rng.choice([(255, 80, 80), (255, 220, 60), (255, 255, 255), (220, 120, 255), (255, 150, 60)]))
    im = im.filter(ImageFilter.SMOOTH)
    im.save(os.path.join(d, 'Field of Flowers.jpg'), quality=88)
