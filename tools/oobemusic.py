"""oobemusic.py - the ApexOS 2003 OOBE's music (our own): a soft, welcoming loop.

F major at 72 beats a minute, eight bars round I - vi - IV - V, twice through with the melody's answer the
second time: warm pads, a music-box arpeggio and a gentle bell tune, with a little room on it. The end runs
back into the start without a seam (the tail is folded onto the beginning), so the OOBE can loop it.

    oobemusic.py OUT.WAV
"""
import struct, sys
import numpy as np

RATE = 22050
BPM = 72
BEAT = 60.0 / BPM


def midi(n):
    return 440.0 * 2 ** ((n - 69) / 12.0)


def env(n, attack, release, total):
    e = np.ones(total)
    a = max(1, int(attack * RATE))
    r = max(1, int(release * RATE))
    e[:a] = np.linspace(0, 1, a)
    if r < total:
        e[-r:] *= np.linspace(1, 0, r)
    return e


def pad(note, beats):
    """a warm pad: three slightly detuned sines with a slow swell"""
    n = int(beats * BEAT * RATE)
    t = np.arange(n) / RATE
    f = midi(note)
    s = sum(np.sin(2 * np.pi * f * d * t + ph) for d, ph in ((1.0, 0), (1.003, 1.1), (0.997, 2.3)))
    s += 0.25 * np.sin(2 * np.pi * f * 2 * t)
    return s / 3.4 * env(n, beats * BEAT * 0.35, beats * BEAT * 0.4, n)


def pluck(note, beats, bright=1.0):
    """a music box: a sine with a soft octave, dying away"""
    n = int(beats * BEAT * RATE)
    t = np.arange(n) / RATE
    f = midi(note)
    s = np.sin(2 * np.pi * f * t) + 0.3 * bright * np.sin(2 * np.pi * f * 2 * t) * np.exp(-t * 6)
    return s * np.exp(-t * 2.6) * env(n, 0.004, 0.05, n)


def bell(note, beats):
    """the tune: a round bell, its overtones fading first"""
    n = int(beats * BEAT * RATE)
    t = np.arange(n) / RATE
    f = midi(note)
    s = (np.sin(2 * np.pi * f * t) + 0.35 * np.sin(2 * np.pi * f * 2.0 * t) * np.exp(-t * 3)
         + 0.12 * np.sin(2 * np.pi * f * 3.01 * t) * np.exp(-t * 5))
    return s * np.exp(-t * 1.1) * env(n, 0.01, 0.2, n)


def place(buf, sig, at):
    i = int(at * BEAT * RATE)
    j = min(len(buf), i + len(sig))
    buf[i:j] += sig[:j - i]


def room(x):
    """a small, soft room: a few feedback echoes, darkened"""
    out = x.copy()
    for ms, g in ((53, 0.35), (79, 0.28), (113, 0.22), (151, 0.16), (197, 0.11)):
        d = int(RATE * ms / 1000)
        y = np.zeros_like(x)
        y[d:] = x[:-d] * g
        for _ in range(3):
            y[d:] += y[:-d] * 0.45
        out += y
    k = np.ones(6) / 6                              # darken the echoes a little
    return x * 0.6 + np.convolve(out, k, mode='same') * 0.4


def make(path):
    bars = 16
    total = bars * 4
    tail = 6
    L = int((total + tail) * BEAT * RATE)
    pads = np.zeros(L)
    box = np.zeros(L)
    tune = np.zeros(L)
    # F, Dm, Bb, C: the chords (roots in the octave below middle C) and their arpeggio notes
    chords = [(53, [65, 69, 72, 77, 72, 69, 65, 69]),
              (50, [62, 65, 69, 74, 69, 65, 62, 65]),
              (46, [58, 62, 65, 70, 65, 62, 58, 62]),
              (48, [60, 64, 67, 72, 67, 64, 60, 67])]
    for bar in range(bars):
        root, arp = chords[bar % 4]
        at = bar * 4
        for nn in (root, root + 7, root + 12, root + 16 if bar % 4 in (0, 3) else root + 15):
            place(pads, pad(nn, 4.6), at - 0.3 if at else 0)
        for k, nn in enumerate(arp):
            place(box, pluck(nn, 2.0, 0.8 if k % 2 else 1.0) * (0.9 if k % 2 else 1.0), at + k * 0.5)
    # the tune (beat, note, length): a question, then its answer
    q = [(0, 72, 1.5), (1.5, 74, 0.5), (2, 76, 2), (4, 77, 1.5), (5.5, 76, 0.5), (6, 74, 2),
         (8, 74, 1.5), (9.5, 72, 0.5), (10, 70, 2), (12, 72, 3), (15, 67, 1)]
    a = [(0, 72, 1.5), (1.5, 74, 0.5), (2, 76, 2), (4, 81, 1.5), (5.5, 79, 0.5), (6, 77, 2),
         (8, 74, 1), (9, 76, 1), (10, 77, 2), (12, 76, 2), (14, 72, 2)]
    for half, phrase in ((0, q), (16, a), (32, q), (48, a)):
        quiet = 0.75 if half >= 32 else 1.0
        for b, nn, ln in phrase:
            place(tune, bell(nn, ln + 2.5) * quiet, half + b)
    mix = pads * 0.30 + box * 0.20 + tune * 0.30
    mix = room(mix)
    n = int(total * BEAT * RATE)
    loop = mix[:n].copy()
    loop[:L - n] += mix[n:]                         # the tail rings on over the start
    loop /= np.max(np.abs(loop)) / 0.55
    data = (np.clip(loop, -1, 1) * 32767).astype('<i2').tobytes()      # mono: half the size
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVE')
        f.write(b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 1, RATE, RATE * 2, 2, 16))
        f.write(b'data' + struct.pack('<I', len(data)) + data)


if __name__ == '__main__':
    make(sys.argv[1])
