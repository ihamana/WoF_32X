#!/usr/bin/env python3
"""CD data track for WoF 32xM (Mode 1/2048): 150 empty sectors, the header sector (LBA 150, loaded by the sub CPU at
0xF800: 'WF32', n, n x {lba, sectors, sub address}), then the blocks: effects table, effects data (PRG-RAM, Word RAM).
usage: mkiso.py out.iso"""
import sys, struct
import os
d = os.environ.get('SNDDIR', '.') + '/'
blocks = [(open(d + 'sfx_tab.bin', 'rb').read(), 0x10000), (open(d + 'sfx_prg.bin', 'rb').read(), 0x12000), (open(d + 'sfx_wr.bin', 'rb').read(), 0x80000)]
lba = 151; hdr = bytearray(2048); struct.pack_into('>II', hdr, 0, 0x57463332, len(blocks)); data = bytearray()
for i, (b, dest) in enumerate(blocks):
    n = (len(b) + 2047) // 2048
    struct.pack_into('>III', hdr, 8 + 12 * i, lba, n, dest)
    data += b + bytes(n * 2048 - len(b)); lba += n
iso = bytes(150 * 2048) + bytes(hdr) + bytes(data)
iso += bytes((-len(iso)) % (2048 * 75))                # whole seconds
open(sys.argv[1], 'wb').write(iso)
print('%d sectors' % (len(iso) // 2048))
