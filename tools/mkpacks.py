#!/usr/bin/env python3
"""mkpacks.py - ApexOS 2003's packs: each one's disc (a folder), its SETUP.INF, README.TXT, icons and data,
and its floppy image or CD image.

    mkpacks.py <build/packs> [pack...]      (the programs are in <build/packs>/bin, put there by make)

    MESSENGR.IMG   Apex Messenger                   1.44 MB floppy
    CLEANUP.IMG    Desktop Cleanup Wizard           1.44 MB floppy
    PWRTOYS.IMG    Apex PowerToys (and SyncToy)     1.44 MB floppy
    MM2003.ISO     ApexOS 2003 Multimedia           CD
    PINTABLE.ISO   Apex Pinball Tables              CD
    BOARD3D.ISO    Apex Board Games                 CD

Every icon, picture and sound here is drawn or made by this script (and the w2kicons.py pens), all
ApexSoft's own.
"""
import os, sys, shutil, subprocess, math, struct, random, wave
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import mkassets
mkassets.ICON_SETS = False
from mkassets import _finish_icon
from w2kicons import Pen, _mix, _shade, _page, _folder, _person, BLACK, WHITE, BEIGE, GREY, YEL
from PIL import Image, ImageDraw

out = sys.argv[1]
BIN = os.path.join(out, 'bin')
PY = sys.executable


def icon(fn, path, name, small):
    """an icon drawn at 48 and at 16 pixels: NAME.AIM and SMALL.AIM in path"""
    _finish_icon(fn(48 * 4, 4.0), 48, os.path.join(path, name + '.AIM'))
    _finish_icon(fn(16 * 4, 2.8), 16, os.path.join(path, small + '.AIM'))


# ======================================================================== icons (XP's style: rounder, brighter, a soft shadow)
def shadow(p, x0, y0, x1, y1):
    """a soft shadow under the picture (XP's icons sit on one)"""
    u = p.u
    sh = Image.new('RGBA', p.im.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([x0 * u, y0 * u, x1 * u, y1 * u], fill=(0, 0, 0, 70))
    p.im.alpha_composite(sh)


def i_cleanup(N, ow):
    """the Desktop Cleanup Wizard: a monitor with a broom sweeping icons away"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 42, 46)
    p.box(4, 4, 34, 26, 4, ((240, 240, 236), (210, 210, 204), (150, 150, 144)))
    p.grad([(7, 7), (35, 7), (35, 27), (7, 27)], (90, 150, 240), (30, 80, 200))
    for k, (x, y) in enumerate([(10, 10), (10, 18), (18, 10)]):
        p.rect(x, y, x + 5, y + 5, [(255, 220, 80), (120, 220, 120), (255, 140, 120)][k])
    p.rect(14, 31, 26, 35, (190, 190, 184)); p.rect(10, 35, 30, 38, (210, 210, 204))
    p.line([(46, 8), (30, 32)], (150, 100, 50), 2.6)
    p.poly([(26, 30), (34, 34), (30, 44), (20, 40)], (230, 190, 80))
    for k in range(4): p.line([(22 + k * 2.6, 40 + k * 0.6), (26 + k * 2, 32 + k)], (180, 140, 50), 0.9)
    return p.im


def i_lnk(N, ow):
    p = Pen(N, ow)
    _page(p, 10, 4, 28, 36, 7, 4)
    p.rect(4, 26, 20, 42, WHITE)
    p.poly([(7, 39), (7, 33), (11, 33), (11, 29), (17, 34.5), (11, 40), (11, 37), (9, 37), (9, 39)], (30, 90, 220))
    return p.im


def _buddy(p, x, y, sc, col):
    dark = tuple(int(c * 0.6) for c in col)
    p.ball(x - 5 * sc, y, x + 5 * sc, y + 10 * sc, tuple(min(255, c + 70) for c in col), dark)
    p.poly([(x - 9 * sc, y + 22 * sc), (x - 8 * sc, y + 14 * sc), (x - 4 * sc, y + 11 * sc), (x + 4 * sc, y + 11 * sc), (x + 8 * sc, y + 14 * sc), (x + 9 * sc, y + 22 * sc)], col)


def i_messenger(N, ow):
    """Apex Messenger: two buddies, green and blue"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 44, 47)
    _buddy(p, 31, 8, 1.15, (40, 120, 230))
    _buddy(p, 17, 14, 1.3, (50, 180, 60))
    return p.im


def i_tweakui(N, ow):
    """Tweak UI: a window with sliders and a gear"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 42, 46)
    p.rect(4, 6, 38, 38, (250, 250, 246))
    p.grad([(4, 6), (38, 6), (38, 12), (4, 12)], (90, 150, 240), (30, 80, 200))
    for k, v in enumerate((16, 26, 20)):
        y = 18 + k * 7
        p.line([(9, y), (33, y)], (120, 120, 120), 1.4)
        p.rect(v - 2, y - 3, v + 2, y + 3, (60, 120, 220))
    for k in range(8):
        a = k / 8 * 2 * math.pi
        p.ellipse(38 + 7 * math.cos(a) - 2.4, 36 + 7 * math.sin(a) - 2.4, 38 + 7 * math.cos(a) + 2.4, 36 + 7 * math.sin(a) + 2.4, (150, 150, 160), None)
    p.ellipse(31.5, 29.5, 44.5, 42.5, (170, 170, 180)); p.ellipse(35.5, 33.5, 40.5, 38.5, (240, 240, 240))
    return p.im


def i_imgresiz(N, ow):
    """Image Resizer: a big picture and a small copy with an arrow"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 44, 46)
    p.rect(3, 4, 31, 28, WHITE)
    p.grad([(5, 6), (29, 6), (29, 26), (5, 26)], (120, 190, 255), (200, 230, 255))
    p.poly([(5, 26), (13, 15), (20, 22), (24, 18), (29, 26)], (60, 160, 70), None)
    p.ellipse(22, 8, 27, 13, (255, 220, 60), None)
    p.rect(28, 28, 44, 40, WHITE)
    p.grad([(29.5, 29.5), (42.5, 29.5), (42.5, 38.5), (29.5, 38.5)], (120, 190, 255), (200, 230, 255))
    p.poly([(14, 30), (22, 30), (22, 26), (28, 33), (22, 40), (22, 36), (14, 36)], (40, 160, 60))
    return p.im


def i_powercal(N, ow):
    """Power Calculator: a calculator with a graph"""
    p = Pen(N, ow)
    shadow(p, 6, 41, 40, 47)
    p.box(6, 4, 28, 38, 4, ((90, 100, 120), (60, 70, 90), (30, 36, 50)))
    p.rect(9, 7, 31, 16, (190, 220, 170))
    p.line([(11, 14), (16, 10), (20, 13), (29, 8)], (200, 30, 60), 1.4)
    for r in range(4):
        for k in range(4):
            p.rect(9 + k * 5.6, 19 + r * 4.8, 13 + k * 5.6, 22.4 + r * 4.8, (240, 120, 40) if k == 3 else (230, 230, 230), None)
    return p.im


def i_slideshow(N, ow):
    """HTML Slide Show Wizard: a web page with a picture and arrows"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 44, 46)
    p.rect(4, 6, 42, 38, (28, 43, 74))
    p.rect(4, 6, 42, 11, (210, 220, 236))
    p.ellipse(6, 7.4, 9, 10, (240, 90, 80), None)
    p.rect(12, 14, 34, 32, WHITE)
    p.grad([(13.5, 15.5), (32.5, 15.5), (32.5, 30.5), (13.5, 30.5)], (255, 170, 80), (250, 230, 160))
    p.poly([(13.5, 30.5), (20, 22), (25, 27), (28, 24), (32.5, 30.5)], (70, 140, 60), None)
    p.poly([(6, 22), (10, 18), (10, 26)], (150, 200, 255), None)
    p.poly([(40, 22), (36, 18), (36, 26)], (150, 200, 255), None)
    return p.im


def i_synctoy(N, ow):
    """SyncToy: two folders and two curved arrows"""
    p = Pen(N, ow)
    shadow(p, 6, 40, 44, 46)
    for x0 in (2, 24):
        p.poly([(x0, 20), (x0 + 6, 20), (x0 + 8, 22), (x0 + 20, 22), (x0 + 20, 38), (x0, 38)], YEL[2])
        p.grad([(x0 + 2, 25), (x0 + 22, 25), (x0 + 20, 40), (x0, 40)], YEL[0], YEL[1])
    p.arc(10, 4, 38, 30, 200, 340, (40, 160, 60), 3.0)
    p.poly([(34, 8), (40, 12), (34, 16)], (40, 160, 60), None)
    return p.im


def i_powertoys(N, ow):
    """Apex PowerToys: a toy robot with a lightning bolt"""
    p = Pen(N, ow)
    shadow(p, 8, 41, 40, 47)
    p.box(12, 16, 22, 22, 4, ((200, 210, 230), (160, 170, 200), (100, 110, 140)))
    p.box(14, 4, 18, 12, 3, ((200, 210, 230), (160, 170, 200), (100, 110, 140)))
    p.ellipse(17, 8, 21, 12, (60, 200, 255)); p.ellipse(25, 8, 29, 12, (60, 200, 255))
    p.line([(23, 4), (23, 0.5)], (90, 90, 100), 1.2); p.ellipse(21.5, 0, 24.5, 3, (255, 60, 60), None)
    p.poly([(26, 20), (20, 29), (24, 29), (21, 37), (29, 26), (25, 26), (28, 20)], (255, 210, 40))
    return p.im


# ======================================================================== discs
def write(path, text):
    with open(path, 'w', newline='\r\n') as f: f.write(text)


def inf(disc, setup, parts):
    t = '; %s - what Setup installs\n[Setup]\n' % setup['Product']
    for k in ('Product', 'Version', 'Folder', 'Welcome', 'Done', 'Common'):
        if k in setup: t += '%s=%s\n' % (k, setup[k].replace('\n', '\\n'))
    for p in parts:
        t += '\n[Part]\nName=%s\nText=%s\nFiles=%s\n' % (p['Name'], p['Text'], ','.join(p['Files']))
        for g in p['Programs']: t += 'Program=%s\n' % '|'.join(g)
    write(os.path.join(disc, 'SETUP.INF'), t)


def floppy(disc, img, label):
    files = []
    for n in sorted(os.listdir(disc), key=lambda x: (x != 'SETUP.EXE', x)):
        pth = os.path.join(disc, n)
        if os.path.isdir(pth):
            for m in sorted(os.listdir(pth)): files.append('%s/=%s' % (n, os.path.join(pth, m)))
        else: files.append(pth)
    subprocess.check_call([PY, os.path.join(HERE, 'mkfloppy.py'), img, '--label', label, '--stamp', '915148800'] + files)


def cdrom(disc, iso, label, title):
    subprocess.check_call([PY, os.path.join(HERE, 'mkautorun.py'), disc, title])
    env = dict(os.environ, APEX_VOLID=label)
    subprocess.check_call([PY, os.path.join(HERE, 'mkiso.py'), disc, '-', iso], env=env)


def fresh(name):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copy(os.path.join(BIN, 'SETUP.EXE'), d)
    return d


def prog(disc, exe):
    shutil.copy(os.path.join(BIN, exe), disc)




# ------------------------------------------------------------------------ Desktop Cleanup Wizard
def cleanup():
    d = fresh('cleanup')
    prog(d, 'CLEANUP.EXE')
    icon(i_cleanup, d, 'PRODUCT', 'PRODUC16')
    icon(i_cleanup, d, 'CLEANUP', 'CLEANU16')
    _finish_icon(i_cleanup(96 * 4, 6.0), 96, os.path.join(d, 'CLEANBIG.AIM'))
    _finish_icon(i_lnk(16 * 4, 2.8), 16, os.path.join(d, 'LNK16.AIM'))
    inf(d, {'Product': 'Desktop Cleanup Wizard', 'Version': '1.0', 'Folder': 'Desktop Cleanup Wizard',
            'Welcome': 'The Desktop Cleanup Wizard moves the desktop shortcuts you don\'t use into a folder, so your desktop stays tidy. It can remind you every 60 days.',
            'Done': 'The Desktop Cleanup Wizard is on the Start menu, under All Programs, Desktop Cleanup Wizard.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'},
        [{'Name': 'Desktop Cleanup Wizard', 'Text': 'Moves unused desktop shortcuts into a folder, and reminds you every 60 days',
          'Files': ['CLEANUP.EXE', 'CLEANUP.AIM', 'CLEANU16.AIM', 'CLEANBIG.AIM', 'LNK16.AIM'],
          'Programs': [('Desktop Cleanup Wizard', 'cleanup.exe', 'CLEANUP.EXE', 'CLEANUP.AIM', 'Move unused shortcuts off the desktop', '', ''),
                       ('Desktop Cleanup Reminder', 'cleanup.exe', 'CLEANUP.EXE', 'CLEANUP.AIM', 'Reminds you every 60 days', '', 'startup')]}])
    write(os.path.join(d, 'README.TXT'), 'Desktop Cleanup Wizard 1.0\n==========================\n\nTo install it, start ApexOS 2003, open this disk in My Computer (drive A:)\nand double-click SETUP.EXE.\n\nCopyright (C) 2003 ApexSoft.\n')
    floppy(d, os.path.join(out, 'CLEANUP.IMG'), 'CLEANUP')


# ------------------------------------------------------------------------ Apex Messenger
def messenger():
    d = fresh('messengr')
    prog(d, 'MESSENGR.EXE')
    icon(i_messenger, d, 'PRODUCT', 'PRODUC16')
    icon(i_messenger, d, 'MESSENGR', 'MESSEN16')
    _finish_icon(i_messenger(96 * 4, 6.0), 96, os.path.join(d, 'MSGLOGO.AIM'))
    inf(d, {'Product': 'Apex Messenger', 'Version': '4.0', 'Folder': 'Apex Messenger',
            'Welcome': 'Apex Messenger: instant messages with your contacts, with emoticons, nudges and a status for every mood. It works without the Internet: your contacts live in the program.',
            'Done': 'Apex Messenger is on the Start menu, under All Programs.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'},
        [{'Name': 'Apex Messenger', 'Text': 'Instant messages, emoticons, nudges, status and personal messages',
          'Files': ['MESSENGR.EXE', 'MESSENGR.AIM', 'MESSEN16.AIM', 'MSGLOGO.AIM'],
          'Programs': [('Apex Messenger', 'messengr.exe', 'MESSENGR.EXE', 'MESSENGR.AIM', 'Send instant messages to your contacts', '', '')]}])
    write(os.path.join(d, 'README.TXT'), 'Apex Messenger 4.0\n==================\n\nTo install it, start ApexOS 2003, open this disk in My Computer (drive A:)\nand double-click SETUP.EXE.\n\nApex Messenger needs no Internet connection or account: sign in with any\nname. Your contacts (and ApexBot, who answers questions) live in the program.\n\nCopyright (C) 2003 ApexSoft.\n')
    floppy(d, os.path.join(out, 'MESSENGR.IMG'), 'MESSENGER')


# ------------------------------------------------------------------------ Apex PowerToys
def powertoys():
    d = fresh('pwrtoys')
    icon(i_powertoys, d, 'PRODUCT', 'PRODUC16')
    toys = [('TWEAKUI', 'TWEAKU16', i_tweakui), ('IMGRESIZ', 'IMGRES16', i_imgresiz), ('POWERCAL', 'POWERC16', i_powercal), ('SLIDESHW', 'SLIDES16', i_slideshow), ('SYNCTOY', 'SYNCTO16', i_synctoy)]
    for n, sm, fn in toys:
        os.makedirs(os.path.join(d, n)); prog(os.path.join(d, n), n + '.EXE'); icon(fn, os.path.join(d, n), n, sm)
    def part(n, sm, name, text, desc, ext=''):
        return {'Name': name, 'Text': text, 'Files': ['%s\\%s' % (n, f) for f in (n + '.EXE', n + '.AIM', sm + '.AIM')],
                'Programs': [(name, n.lower() + '.exe', '%s\\%s.EXE' % (n, n), n + '.AIM', desc, ext, '')]}
    inf(d, {'Product': 'Apex PowerToys', 'Version': '1.0', 'Folder': 'Apex PowerToys',
            'Welcome': 'Apex PowerToys: handy extras for ApexOS 2003 - Tweak UI, Image Resizer, Power Calculator, the HTML Slide Show Wizard - and SyncToy, which keeps two folders the same. PowerToys come as they are, without support.',
            'Done': 'The PowerToys are on the Start menu, under All Programs, Apex PowerToys.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'},
        [part('TWEAKUI', 'TWEAKU16', 'Tweak UI', 'The settings ApexOS 2003 keeps but doesn\'t show you', 'Change hidden settings'),
         part('IMGRESIZ', 'IMGRES16', 'Image Resizer', 'Makes pictures smaller for e-mail and the web', 'Make pictures smaller'),
         part('POWERCAL', 'POWERC16', 'Power Calculator', 'Type sums, use variables, draw graphs, convert units', 'A calculator for sums, graphs and units'),
         part('SLIDESHW', 'SLIDES16', 'HTML Slide Show Wizard', 'Makes a slide show of web pages from your pictures', 'Make a web slide show from pictures'),
         part('SYNCTOY', 'SYNCTO16', 'SyncToy', 'Keeps two folders the same: Synchronize, Echo or Contribute', 'Keep two folders in step')])
    write(os.path.join(d, 'README.TXT'), """Apex PowerToys 1.0
==================

  Tweak UI                 the settings ApexOS 2003 keeps but doesn't show you
  Image Resizer            makes pictures smaller for e-mail and the web
  Power Calculator         type sums, use variables, draw graphs, convert units
  HTML Slide Show Wizard   a slide show of web pages from your pictures
  SyncToy                  keeps two folders the same

To install them, start ApexOS 2003, open this disk in My Computer (drive A:)
and double-click SETUP.EXE. You can choose which ones to install.

PowerToys come as they are, without support.

Copyright (C) 2003 ApexSoft.
""")
    floppy(d, os.path.join(out, 'PWRTOYS.IMG'), 'POWERTOYS')


# ------------------------------------------------------------------------ ApexOS 2003 Multimedia (CD)
from packart2003 import (i_moviemk, i_photostory, i_musicmix, i_cdburner, i_cddata, i_cdaudio, i_cdcopy, i_cdlabel, i_file, i_folder,
                         i_song, i_title, i_mm2003, i_board3d, i_backgammon, i_checkers3d, sample_video, tune, pictures, TUNES)


def mm2003():
    d = fresh('mm2003')
    icon(i_mm2003, d, 'PRODUCT', 'PRODUC16')
    progs = {'MOVIEMK': ('MOVIEM16', i_moviemk), 'PHOTOSTY': ('PHOTOS16', i_photostory), 'MUSICMIX': ('MUSICM16', i_musicmix), 'CDBURNER': ('CDBURN16', i_cdburner)}
    for n, (sm, fn) in progs.items():
        os.makedirs(os.path.join(d, n)); prog(os.path.join(d, n), n + '.EXE'); icon(fn, os.path.join(d, n), n, sm)
    mk, cb = os.path.join(d, 'MOVIEMK'), os.path.join(d, 'CDBURNER')
    _finish_icon(i_title(16 * 4, 2.8), 16, os.path.join(mk, 'TITLE16.AIM'))
    _finish_icon(i_song(16 * 4, 2.8), 16, os.path.join(mk, 'MUSIC16.AIM'))
    for fn, n in ((i_cddata, 'CDDATA'), (i_cdaudio, 'CDAUDIO'), (i_cdcopy, 'CDCOPY'), (i_cdlabel, 'CDLABEL')):
        _finish_icon(fn(48 * 4, 4.0), 48, os.path.join(cb, n + '.AIM'))
    for fn, n in ((i_file, 'FILE16'), (i_folder, 'FOLDER16'), (i_song, 'SONG16')):
        _finish_icon(fn(16 * 4, 2.8), 16, os.path.join(cb, n + '.AIM'))
    cache = os.path.join(out, 'mmcache')
    os.makedirs(cache, exist_ok=True)
    for t in TUNES:
        if not os.path.exists(os.path.join(cache, t[0])): tune(os.path.join(cache, t[0]), *t[1:])
    if not os.path.exists(os.path.join(cache, 'Mountain Lake.jpg')): pictures(cache)
    if not os.path.exists(os.path.join(cache, 'Balloon at Sunset.avi')): sample_video(os.path.join(cache, 'Balloon at Sunset.avi'))
    sp, sm, sv = os.path.join(mk, 'Sample Pictures'), os.path.join(mk, 'Sample Music'), os.path.join(mk, 'Sample Videos')
    for x in (sp, sm, sv): os.makedirs(x)
    for f in sorted(os.listdir(cache)):
        if f.endswith('.jpg'): shutil.copy(os.path.join(cache, f), sp)
    for t in TUNES: shutil.copy(os.path.join(cache, t[0]), sm)
    shutil.copy(os.path.join(cache, 'Balloon at Sunset.avi'), sv)
    def files(n, extra, sub=()):
        r = ['%s\\%s' % (n, f) for f in [n + '.EXE'] + extra]
        for s2 in sub: r += ['%s\\%s\\%s' % (n, s2, f) for f in sorted(os.listdir(os.path.join(d, n, s2)))]
        return r
    inf(d, {'Product': 'ApexOS 2003 Multimedia', 'Version': '1.0', 'Folder': 'ApexOS 2003 Multimedia',
            'Welcome': 'ApexOS 2003 Multimedia: Movie Maker 2 for your home movies, Photo Story for your pictures, Music Mixer for songs of your own, and the CD Burner Wizard to put it all on a disc.',
            'Done': 'The programs are on the Start menu, under All Programs, ApexOS 2003 Multimedia.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'},
        [{'Name': 'Movie Maker 2', 'Text': 'Home movies from your videos and pictures: titles, credits, transitions, effects and music',
          'Files': files('MOVIEMK', ['MOVIEMK.AIM', 'MOVIEM16.AIM', 'TITLE16.AIM', 'MUSIC16.AIM'], ['Sample Pictures', 'Sample Music', 'Sample Videos']),
          'Programs': [('Movie Maker 2', 'moviemk.exe', 'MOVIEMK\\MOVIEMK.EXE', 'MOVIEMK.AIM', 'Make movies from your videos and pictures', '.mmp', '')]},
         {'Name': 'Photo Story', 'Text': 'Your pictures as a video story, with words, pan and zoom, and music',
          'Files': files('PHOTOSTY', ['PHOTOSTY.AIM', 'PHOTOS16.AIM']),
          'Programs': [('Photo Story', 'photosty.exe', 'PHOTOSTY\\PHOTOSTY.EXE', 'PHOTOSTY.AIM', 'Turn your pictures into a video story', '.aps', '')]},
         {'Name': 'Music Mixer', 'Text': 'Make songs from loops - drums, bass, keys and melodies - and save them as WAV files',
          'Files': files('MUSICMIX', ['MUSICMIX.AIM', 'MUSICM16.AIM']),
          'Programs': [('Music Mixer', 'musicmix.exe', 'MUSICMIX\\MUSICMIX.EXE', 'MUSICMIX.AIM', 'Make songs from loops', '.amx', '')]},
         {'Name': 'CD Burner Wizard', 'Text': 'Data CDs, audio CDs, copies of CDs, and CD labels',
          'Files': files('CDBURNER', ['CDBURNER.AIM', 'CDBURN16.AIM', 'CDDATA.AIM', 'CDAUDIO.AIM', 'CDCOPY.AIM', 'CDLABEL.AIM', 'FILE16.AIM', 'FOLDER16.AIM', 'SONG16.AIM']),
          'Programs': [('CD Burner Wizard', 'cdburner.exe', 'CDBURNER\\CDBURNER.EXE', 'CDBURNER.AIM', 'Make data CDs, audio CDs and labels', '', '')]}])
    write(os.path.join(d, 'README.TXT'), """ApexOS 2003 Multimedia 1.0
==========================

  Movie Maker 2      home movies from your videos (AVI) and pictures: a storyboard
                     and timeline, titles and rolling credits, transitions (fades,
                     wipes, iris, blinds), video effects and captions, music
  Photo Story        your pictures as a video story: words on them, your own pan
                     and zoom (or Photo Story's), and music - a song of yours or
                     music Photo Story makes in the style and mood you choose
  Music Mixer        make songs from 22 loops (drums, bass, keys, lead, effects)
                     on six tracks, following the chords you choose; save as WAV
  CD Burner Wizard   data CDs, audio CDs (.bin and .cue), copies of CDs, and
                     round CD labels to save or print

To install them, start ApexOS 2003 and put this CD in the drive: Setup starts
by itself. (Or open the CD in My Computer and double-click SETUP.EXE.)

This computer's CD drive can't record, so the CD Burner Wizard makes each disc
as a disc image in My Documents\\My CD Images.

The sample pictures, music and video were made by ApexSoft for this CD.

Copyright (C) 2003 ApexSoft.
""")
    cdrom(d, os.path.join(out, 'MM2003.ISO'), 'APEXMM2003', 'ApexOS 2003 Multimedia')


# ------------------------------------------------------------------------ Apex Board Games (CD)
def board3d():
    d = fresh('board3d')
    icon(i_board3d, d, 'PRODUCT', 'PRODUC16')
    for n, sm, fn in (('BACKGAMN', 'BACKGA16', i_backgammon), ('CHECKR3D', 'CHECKR16', i_checkers3d)):
        os.makedirs(os.path.join(d, n)); prog(os.path.join(d, n), n + '.EXE'); icon(fn, os.path.join(d, n), n, sm)
    inf(d, {'Product': 'Apex Board Games', 'Version': '1.0', 'Folder': 'Apex Board Games',
            'Welcome': 'Apex Board Games: Backgammon and Checkers 3D, to play against the computer.',
            'Done': 'The games are on the Start menu, under All Programs, Games.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'},
        [{'Name': 'Backgammon', 'Text': 'The classic race game of dice and strategy, against the computer (Beginner or Expert)',
          'Files': ['BACKGAMN\\BACKGAMN.EXE', 'BACKGAMN\\BACKGAMN.AIM', 'BACKGAMN\\BACKGA16.AIM'],
          'Programs': [('Backgammon', 'backgamn.exe', 'BACKGAMN\\BACKGAMN.EXE', 'BACKGAMN.AIM', 'Play Backgammon against the computer', '', 'games')]},
         {'Name': 'Checkers 3D', 'Text': 'Checkers on a board you can turn and tilt, against the computer',
          'Files': ['CHECKR3D\\CHECKR3D.EXE', 'CHECKR3D\\CHECKR3D.AIM', 'CHECKR3D\\CHECKR16.AIM'],
          'Programs': [('Checkers 3D', 'checkr3d.exe', 'CHECKR3D\\CHECKR3D.EXE', 'CHECKR3D.AIM', 'Play Checkers in 3D against the computer', '', 'games')]}])
    write(os.path.join(d, 'README.TXT'), """Apex Board Games 1.0
====================

  Backgammon    the race game of dice and strategy: hitting, the bar, bearing
                off; Beginner or Expert; undo; your statistics
  Checkers 3D   Checkers on a board you can turn (drag it), tilt and zoom (the
                wheel); kings, multiple jumps; Beginner, Intermediate or Expert

To install them, start ApexOS 2003 and put this CD in the drive: Setup starts
by itself. (Or open the CD in My Computer and double-click SETUP.EXE.)

Copyright (C) 2003 ApexSoft.
""")
    cdrom(d, os.path.join(out, 'BOARD3D.ISO'), 'APEXBOARD', 'Apex Board Games')


# ------------------------------------------------------------------------ Apex Pinball Tables (CD)
def i_pintable(N, ow):
    """Apex Pinball Tables: a tilted table with a silver ball and a flipper"""
    p = Pen(N, ow)
    shadow(p, 2, 40, 46, 47)
    p.poly([(14, 4), (34, 4), (46, 42), (2, 42)], (40, 50, 110))
    p.grad([(17, 8), (31, 8), (41, 38), (7, 38)], (60, 200, 255), (130, 60, 220), None)
    for (x, y, c) in ((20, 14, (255, 140, 30)), (28, 18, (120, 255, 160)), (22, 24, (255, 220, 60))):
        p.ellipse(x - 3, y - 3, x + 3, y + 3, c)
    p.line([(13, 34), (21, 37)], WHITE, 2.6); p.line([(35, 34), (27, 37)], WHITE, 2.6)
    p.ball(26, 26, 34, 34, (240, 240, 250), (120, 124, 140))
    return p.im


def pintables():
    import mkpintables
    d = fresh('pintable')
    icon(i_pintable, d, 'PRODUCT', 'PRODUC16')
    prog(d, 'PINTABLE.EXE')
    icon(i_pintable, d, 'PINTABLE', 'PINTAB16')
    cache = os.path.join(out, 'pincache')
    stamp = os.path.join(cache, 'STAMP')
    src = os.path.join(ROOT, 'assets', 'pinball', 'PINBALL.DAT')
    want = str(os.path.getmtime(os.path.join(HERE, 'mkpintables.py'))) + str(os.path.getmtime(os.path.join(ROOT, 'assets', 'pintables', 'APEXGUARD_POSTER.jpg')))
    if not os.path.exists(stamp) or open(stamp).read() != want:
        shutil.rmtree(cache, ignore_errors=True)
        subprocess.check_call([PY, os.path.join(HERE, 'mkpintables.py'), src, cache])
        open(stamp, 'w').write(want)
    parts = []
    for th in mkpintables.THEMES:
        td = os.path.join(d, th.ID)
        os.makedirs(td)
        files = []
        for f in sorted(os.listdir(os.path.join(cache, th.ID))):
            if f.endswith(('.DAT', '.MID', '.WAV')): shutil.copy(os.path.join(cache, th.ID, f), td); files.append(f)
        Image.open(os.path.join(cache, th.ID, 'SCREEN.PNG')).convert('RGB').save(os.path.join(td, 'SCREEN.JPG'), quality=90)
        _finish_icon(mkpintables.table_icon(th, 48 * 4), 48, os.path.join(td, 'TABLE.AIM'))
        _finish_icon(mkpintables.table_icon(th, 16 * 4), 16, os.path.join(td, 'TABLE16.AIM'))
        files += ['SCREEN.JPG', 'TABLE.AIM', 'TABLE16.AIM']
        parts.append({'Name': th.TITLE, 'Text': {'GRID': 'Light cycles on an endless neon grid', 'AERO': 'Glossy bubbles, blue skies and green hills',
                                                 'GUARD': 'The heroes of the Multiverse, over the city at night', 'PIXEL': 'An 8-bit adventure of gems, blocks and a little knight',
                                                 'XMAS': 'Snow, lights and presents on the night before Christmas'}[th.ID],
                      'Files': ['%s\\*' % th.ID], 'Programs': []})
    parts[0]['Files'] = ['PINTABLE.EXE', 'PINTABLE.AIM', 'PINTAB16.AIM'] + parts[0]['Files']
    parts[0]['Programs'] = [('Apex Pinball Tables', 'pintable.exe', 'PINTABLE.EXE', 'PINTABLE.AIM', 'Five new tables for 3D Pinball', '', 'games')]
    # the program goes with whichever tables are chosen: put it in every part (Setup copies a file once)
    for p2 in parts[1:]: p2['Files'] = ['PINTABLE.EXE', 'PINTABLE.AIM', 'PINTAB16.AIM'] + p2['Files']; p2['Programs'] = parts[0]['Programs']
    inf(d, {'Product': 'Apex Pinball Tables', 'Version': '1.0', 'Folder': 'Apex Pinball Tables',
            'Welcome': 'Apex Pinball Tables: five new tables for 3D Pinball - Grid Runner, The Future We Were Promised, The Apex Guard, Pixel Quest and Christmas Eve Express. Each has its own art, lights, sounds and music, and keeps its own high scores.',
            'Done': 'Apex Pinball Tables is on the Start menu, under All Programs, Games.',
            'Common': 'PRODUCT.AIM,PRODUC16.AIM'}, parts)
    write(os.path.join(d, 'README.TXT'), """Apex Pinball Tables 1.0
=======================

Five new tables for 3D Pinball. Each one plays the game you know - the same
flippers, ramps, missions and physics - dressed in its own art, lights,
colours, sounds and music, and each keeps its own high scores.

  Grid Runner                    light cycles on an endless neon grid
  The Future We Were Promised    glossy bubbles, blue skies and green hills
  The Apex Guard                 the heroes of the Multiverse, over the city
  Pixel Quest                    an 8-bit adventure: gems, blocks, a little knight
  Christmas Eve Express          snow, lights and presents on Christmas Eve

To install them, start ApexOS 2003 and put this CD in the drive: Setup starts
by itself. (Or open the CD in My Computer and double-click SETUP.EXE.) You can
choose which tables to install.

Then open Apex Pinball Tables (Start, All Programs, Games), pick a table and
click Play.

  Flippers   Z and /          Launch    Space (hold, then let go)
  Bump       X, . and Up      New game  F2      Pause  F3

The Apex Guard characters and artwork are by the Apex Guard's creator, used
with permission.

Copyright (C) 2003 ApexSoft.
""")
    cdrom(d, os.path.join(out, 'PINTABLE.ISO'), 'APEXPINBALL', 'Apex Pinball Tables')


PACKS = {'cleanup': cleanup, 'messenger': messenger, 'powertoys': powertoys, 'mm2003': mm2003, 'board3d': board3d, 'pintables': pintables}
for name, fn in PACKS.items():
    if len(sys.argv) > 2 and name not in sys.argv[2:]: continue
    fn()
    print('mkpacks: %s' % name)
