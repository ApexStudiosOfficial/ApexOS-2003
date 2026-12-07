"""dosstub.py - put a real DOS program in front of a PE file's headers (ApexOS 2003's SETUP.EXE, run from Apex97).

    dosstub.py STUB.BIN PROGRAM.EXE

STUB.BIN is flat 16-bit code (org 0). The MZ header is made here; the PE headers move up to follow the stub,
which must leave them room before the first section (SizeOfHeaders). The sections don't move.
"""
import struct, sys

stub = open(sys.argv[1], 'rb').read()
pe = bytearray(open(sys.argv[2], 'rb').read())
lf = struct.unpack_from('<I', pe, 0x3c)[0]
assert pe[lf:lf + 4] == b'PE\0\0'
nsec = struct.unpack_from('<H', pe, lf + 6)[0]
opt = struct.unpack_from('<H', pe, lf + 20)[0]
hdr = bytes(pe[lf:lf + 24 + opt + nsec * 40])
soh = struct.unpack_from('<I', pe, lf + 24 + 60)[0]
new_lf = (0x40 + len(stub) + 7) & ~7
if new_lf + len(hdr) > soh:
    sys.exit('dosstub.py: the stub (%d bytes) leaves no room for the PE headers' % len(stub))
size = 0x40 + len(stub)                          # what DOS loads: the header and the stub
mz = struct.pack('<2sHHHHHHHHHHHHH', b'MZ', size % 512, (size + 511) // 512, 0, 4, 0x10, 0xFFFF, 0, 0xFFFE, 0, 0, 0, 0x40, 0)
mz += b'\0' * (0x3c - len(mz)) + struct.pack('<I', new_lf)
out = bytearray(pe)
out[0:soh] = b'\0' * soh
out[0:0x40] = mz
out[0x40:0x40 + len(stub)] = stub
out[new_lf:new_lf + len(hdr)] = hdr
open(sys.argv[2], 'wb').write(out)
