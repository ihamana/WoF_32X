#!/usr/bin/env python3
"""Pixel recipes: the MD background blobs (WBG1, md/bg.c) are kept as references to the arcade graphics, not pixels.
Every MD 8x8 tile (4bpp, 32 bytes) is a colour look-up of one 8x8 block of an arcade scroll2 (16x16) or scroll3
(32x32) tile: tile = LUT[pens of (layer, code, sub-block, flips)].  A .wfpx file keeps the blob with its tile
section zeroed (maps, palette lines, MD palettes: no pixels) plus one recipe per tile, so the pixels come back only
from the arcade graphics ROM.
  'WFPX' u32 size, u32 tile offset, u32 ntiles, u32 zlen, zlib(blob with the tile section zeroed),
  recipes (12 bytes: u8 layer (2 = scroll2, 3 = scroll3, 0 = empty), u16 code, u8 sub | flips << 4, u8 lut[8] (16 nibbles))
  pixrec.py unpack GFX_BIN IN_DIR OUT_DIR     (build: *.wfpx -> *.bin)
  pixrec.py pack BLOB.bin RECIPES.pkl OUT.wfpx (dev: recipes from bg/tilerec.py)"""
import sys, os, struct, zlib, glob, pickle
import numpy as np
def gfx_pens(gfx):
    a = gfx.reshape(-1, 4); bits = np.unpackbits(a, axis=1).reshape(-1, 4, 8)
    p = ((bits[:, 3] << 3) | (bits[:, 2] << 2) | (bits[:, 1] << 1) | bits[:, 0]).astype(np.uint8)
    return p.reshape(-1, 16, 16), p.reshape(-1, 32, 32)
def unpack1(fn, P2, P3):
    b = open(fn, 'rb').read(); assert b[:4] == b'WFPX'
    size, ofs, n, zl = struct.unpack('>IIII', b[4:20]); p = 20
    out = bytearray(zlib.decompress(b[p:p + zl])); p += zl; assert len(out) == size
    for i in range(n):
        L, code, sf = struct.unpack('>BHB', b[p:p + 4]); lut = b[p + 4:p + 12]; p += 12
        if not L: continue
        lut = np.array([v for x in lut for v in (x >> 4, x & 15)], np.uint8)
        sub, fl = sf & 15, sf >> 4
        k = 2 if L == 2 else 4
        t = (P2 if L == 2 else P3)[code][(sub // k) * 8:(sub // k) * 8 + 8, (sub % k) * 8:(sub % k) * 8 + 8]
        if fl & 1: t = t[:, ::-1]
        if fl & 2: t = t[::-1, :]
        px = lut[t]
        out[ofs + i * 32:ofs + i * 32 + 32] = ((px[:, 0::2] << 4) | px[:, 1::2]).astype(np.uint8).tobytes()
    return bytes(out)
if __name__ == '__main__':
    if sys.argv[1] == 'unpack':
        P2, P3 = gfx_pens(np.fromfile(sys.argv[2], np.uint8)); src, dst = sys.argv[3], sys.argv[4]
        os.makedirs(dst, exist_ok=True)
        for fn in sorted(glob.glob(src + '/*.wfpx')):
            open(os.path.join(dst, os.path.basename(fn)[:-5] + '.bin'), 'wb').write(unpack1(fn, P2, P3))
    else:
        d = bytearray(open(sys.argv[2], 'rb').read()); R = pickle.load(open(sys.argv[3], 'rb'))['res']
        assert d[:4] == b'WBG1'
        n = struct.unpack('>H', d[4:6])[0]; ofs = struct.unpack('>I', d[8:12])[0]; assert len(R) == n
        d[ofs:ofs + 32 * n] = bytes(32 * n); recs = b''
        for r in R:
            if r is None: recs += bytes(12); continue
            (L, code, sub, fl), lut = r
            recs += struct.pack('>BHB', L, code, sub | fl << 4) + bytes((int(lut[2 * i]) << 4) | int(lut[2 * i + 1]) for i in range(8))
        z = zlib.compress(bytes(d), 9)
        open(sys.argv[4], 'wb').write(b'WFPX' + struct.pack('>IIII', len(d), ofs, n, len(z)) + z + recs)
