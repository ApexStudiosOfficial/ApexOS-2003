#!/usr/bin/env python3
"""mkfloppy.py - makes a 1.44 MB FAT12 floppy disk image (APEX-DOS, Apex97; Apex99's packs).

  mkfloppy.py OUT.IMG --label NAME [--boot BOOTSECTOR.BIN] FILE... [DIR/=SRC ...]

Files go in the root directory in the order given (put KERNEL.SYS first on a startup disk).
A file named like "APEX97/=path" goes into folder APEX97 (one level of folders is enough for
installation disks). With --boot, the boot sector's code is the given one (FreeDOS's FAT12 boot
sector, which loads KERNEL.SYS) with this disk's BPB written into it; without it, the disk
isn't a startup disk and says so if you try to start from it.
"""
import argparse, os, struct, sys, time

SECTORS, SPC, RESERVED, FATS, ROOT_ENTRIES, SPF, SPT, HEADS, MEDIA = 2880, 1, 1, 2, 224, 9, 18, 2, 0xF0
ROOT_SECTORS = ROOT_ENTRIES * 32 // 512
DATA_START = RESERVED + FATS * SPF + ROOT_SECTORS
CLUSTERS = (SECTORS - DATA_START) // SPC

# a boot sector for disks that aren't startup disks (prints a message and waits for a key)
NOBOOT_MSG = b"\r\nThis is not a startup disk.\r\nRemove it and press any key to restart.\r\n\0"


def dos_name(name):
    base, _, ext = name.upper().partition('.')
    if not base or len(base) > 8 or len(ext) > 3:
        sys.exit('mkfloppy: %s is not an 8.3 name' % name)
    return base.ljust(8).encode('ascii') + ext.ljust(3).encode('ascii')


def dos_time(t):
    lt = time.localtime(t)
    d = ((max(lt.tm_year, 1980) - 1980) << 9) | (lt.tm_mon << 5) | lt.tm_mday
    tm = (lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec // 2)
    return tm, d


def entry(name11, attr, cluster, size, stamp):
    tm, d = dos_time(stamp)
    return struct.pack('<11sBBBHHHHHHHI', name11, attr, 0, 0, tm, d, d, 0, tm, d, cluster, size)


def bpb(label, serial):
    return struct.pack('<8sHBHBHHBHHHII', b'APEXDOS ', 512, SPC, RESERVED, FATS, ROOT_ENTRIES, SECTORS, MEDIA,
                       SPF, SPT, HEADS, 0, 0) + struct.pack('<BBBI11s8s', 0, 0, 0x29, serial,
                                                            label.upper().ljust(11)[:11].encode('ascii'), b'FAT12   ')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--label', required=True)
    ap.add_argument('--boot')
    ap.add_argument('--stamp', type=float, default=None, help='file time (seconds since 1970)')
    ap.add_argument('files', nargs='*')
    a = ap.parse_args()
    stamp = a.stamp if a.stamp is not None else time.time()
    serial = int(stamp) & 0xFFFFFFFF

    img = bytearray(SECTORS * 512)
    # the boot sector
    if a.boot:
        bs = bytearray(open(a.boot, 'rb').read()[:512])
        if len(bs) != 512 or bs[510:512] != b'\x55\xAA':
            sys.exit('mkfloppy: %s is not a boot sector' % a.boot)
    else:
        bs = bytearray(512)
        bs[0:3] = b'\xEB\x3C\x90'
        # mov si,msg / lodsb / or al,al / jz key / mov ah,0Eh / mov bx,7 / int 10h / jmp loop
        # key: xor ax,ax / int 16h / int 19h
        code = bytes([0x31, 0xC0, 0x8E, 0xD8, 0xBE, 0, 0, 0xFC, 0xAC, 0x08, 0xC0, 0x74, 0x09, 0xB4, 0x0E,
                      0xBB, 0x07, 0x00, 0xCD, 0x10, 0xEB, 0xF2, 0x31, 0xC0, 0xCD, 0x16, 0xCD, 0x19])
        msg_at = 0x3E + len(code)
        code = bytearray(code)
        struct.pack_into('<H', code, 5, 0x7C00 + msg_at)
        bs[0x3E:0x3E + len(code)] = code
        bs[msg_at:msg_at + len(NOBOOT_MSG)] = NOBOOT_MSG
        bs[510:512] = b'\x55\xAA'
    b = bpb(a.label, serial)
    bs[3:3 + len(b)] = b
    img[0:512] = bs

    fat = [0] * (CLUSTERS + 2)
    fat[0], fat[1] = 0xF00 | MEDIA, 0xFFF
    next_cluster = [2]

    def put(data):
        """the data in a chain of free clusters; its first cluster (0 if empty)"""
        if not data:
            return 0
        n = (len(data) + 511) // 512
        first = next_cluster[0]
        if first + n > CLUSTERS + 2:
            sys.exit('mkfloppy: %s is full (%d bytes too many)' % (a.out, len(data)))
        for i in range(n):
            c = first + i
            fat[c] = c + 1 if i < n - 1 else 0xFFF
            off = (DATA_START + (c - 2) * SPC) * 512
            img[off:off + 512] = data[i * 512:(i + 1) * 512].ljust(512, b'\0')
        next_cluster[0] = first + n
        return first

    root = [entry(a.label.upper().ljust(11)[:11].encode('ascii'), 0x08, 0, 0, stamp)]
    folders = {}    # name -> list of (name11, data, attr)
    for f in a.files:
        if '/=' in f:
            folder, src = f.split('/=', 1)
            folders.setdefault(folder.upper(), []).append(src)
            continue
        data = open(f, 'rb').read()
        name = os.path.basename(f)
        attr = 0x27 if name.upper() == 'KERNEL.SYS' else 0x20       # the kernel: hidden, system, read-only
        root.append(entry(dos_name(name), attr, put(data), len(data), stamp))
    for folder, srcs in folders.items():
        # the folder's entries: . and .., then the files (one cluster per 16 entries)
        entries = []
        for src in srcs:
            data = open(src, 'rb').read()
            entries.append((dos_name(os.path.basename(src)), data))
        n = len(entries) + 2
        dsize = ((n * 32 + 511) // 512) * 512
        dcluster = put(b'\0' * dsize)
        recs = [entry(b'.          ', 0x10, dcluster, 0, stamp), entry(b'..         ', 0x10, 0, 0, stamp)]
        for name11, data in entries:
            recs.append(entry(name11, 0x20, put(data), len(data), stamp))
        blob = b''.join(recs).ljust(dsize, b'\0')
        off = (DATA_START + (dcluster - 2) * SPC) * 512
        img[off:off + dsize] = blob
        root.append(entry(dos_name(folder), 0x10, dcluster, 0, stamp))
    if len(root) > ROOT_ENTRIES:
        sys.exit('mkfloppy: too many files in the root directory')

    # the FATs (12-bit entries, two to three bytes)
    fb = bytearray(SPF * 512)
    for i in range(0, len(fat), 2):
        a0 = fat[i]
        a1 = fat[i + 1] if i + 1 < len(fat) else 0
        o = i * 3 // 2
        fb[o] = a0 & 0xFF
        fb[o + 1] = ((a0 >> 8) & 0x0F) | ((a1 & 0x0F) << 4)
        fb[o + 2] = (a1 >> 4) & 0xFF
    for k in range(FATS):
        o = (RESERVED + k * SPF) * 512
        img[o:o + len(fb)] = fb
    rd = b''.join(root)
    o = (RESERVED + FATS * SPF) * 512
    img[o:o + len(rd)] = rd
    open(a.out, 'wb').write(img)
    used = (next_cluster[0] - 2) * 512
    print('%s: %s, %d KB used, %d KB free' % (os.path.basename(a.out), a.label.upper(), used // 1024,
                                            (CLUSTERS * 512 - used) // 1024))


if __name__ == '__main__':
    main()
