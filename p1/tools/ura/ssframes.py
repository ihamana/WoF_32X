"""V3.3: Saturn PLn.SPR frames -> arcade frames (tools/ura/mkura.py make_anims).
The Saturn animation entry's frame field is relative to the entry itself (0x06010804: frame = entry + word).
Frame types (arcade 0x5E606 dispatch on the header's high byte): 0x08 pieces; 0x0C / 0x18 / 0x20 / 0x10 point to other frames
(the arcade with longs, the Saturn with words relative to the word's own address); 0x14 / 0x04 cell grids.
Saturn 0x08 frame: H, C, X(word), pieces (x, y, attr: x size << 8 | rows - 1, the row start cells[rows]);
arcade: H, C, pieces (x, y, (rows - 1) << 12 | x size << 8 | low, tile code of row 0 (rows +16)).
Saturn cells -> arcade tiles: learnt from the Saturn frames equal to an arcade frame (header, count, piece positions)."""
import struct, collections
import os
_RD = os.environ.get('ROMDIR', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'work', 'rom'))
P = open(os.path.join(_RD, 'prg.bin'), 'rb').read()
SSFS = os.environ.get('SSFS', '')
def AW(a): return struct.unpack('>H', P[a:a + 2])[0]
def AL(a): return struct.unpack('>I', P[a:a + 4])[0]
def sw(d, o): return struct.unpack('>H', d[o:o + 2])[0]
def s16(v): return v - 0x10000 if v & 0x8000 else v
def load(c): return open('%s/PL%d.SPR' % (SSFS, c), 'rb').read()
def ent(d, idx):
    """[(absolute frame, flags, param, time)], absolute offset of the loop target"""
    o = 6 + sw(d, 6 + 2 * idx); out = []
    while True:
        e = [sw(d, o + 2 * i) for i in range(4)]; out.append(((o + e[0]) & 0xFFFFF, e[1], e[2], e[3])); o += 8
        if e[3] & 0x8000: return out, o + s16(sw(d, o))
AFR = set()
for _a in range(0x70000, 0xB0000, 2):
    _fp = AL(_a)
    if 0x70000 <= _fp < 0xB0000 and not _fp & 1 and P[_fp] == 0x08 and (AW(_fp + 2) & 0xFF) < 40: AFR.add(_fp)
BYKEY = collections.defaultdict(list)
for _fp in AFR: BYKEY[(AW(_fp), AW(_fp + 2))].append(_fp)
def apieces(fp): return [(AW(fp + 4 + 8 * i), AW(fp + 6 + 8 * i), AW(fp + 8 + 8 * i), AW(fp + 10 + 8 * i)) for i in range(AW(fp + 2) & 0xFF)]
def ss_t08(d, f):
    H = sw(d, f); C = sw(d, f + 2); o = f + 6; ps = []
    for i in range(C & 0xFF):
        x, y, at = sw(d, o), sw(d, o + 2), sw(d, o + 4); rows = (at & 0xFF) + 1
        ps.append((x, y, at, [sw(d, o + 6 + 2 * r) for r in range(rows)])); o += 6 + 2 * rows
    return H, C, ps
def match(d, f):
    """arcade 0x08 frames with the same header, count and piece list (positions, sizes)"""
    if f + 8 > len(d) or d[f] != 0x08: return []
    try: H, C, ps = ss_t08(d, f)
    except struct.error: return []
    out = []
    for fp in BYKEY.get((H, C), []):
        ap = apieces(fp)
        if len(ap) == len(ps) and all((x, y) == (ax, ay) and (at >> 8) == ((aat >> 8) & 0xF) and (at & 0xFF) == (aat >> 12)
                                      for (x, y, at, _), (ax, ay, aat, _) in zip(ps, ap)): out.append(fp)
    # prefer the one whose hit data (the 6 bytes before, the bytes after the pieces) is the Saturn's too
    end = f + 6 + sum(6 + 2 * len(p[3]) for p in ps)
    out.sort(key=lambda fp: -((P[fp - 6:fp] == d[f - 6:f]) + (P[fp + 4 + 8 * (C & 0xFF):fp + 14 + 8 * (C & 0xFF)] == d[end:end + 10])))
    return out
_CM = {}
def cellmap(c):
    if c in _CM: return _CM[c]
    d = load(c); cm = collections.defaultdict(set)
    for i in range(1, sw(d, 6) // 2):
        try: es, _ = ent(d, i)
        except struct.error: continue
        for f, _, _, _ in es:
            m = match(d, f)
            if not m: continue
            for (x, y, at, cells), (ax, ay, aat, code) in zip(ss_t08(d, f)[2], apieces(m[0])):
                for r, cl in enumerate(cells): cm[cl].add((code + 16 * r, aat & 0xFF))
    _CM[c] = {k: v.pop() for k, v in cm.items() if len(v) == 1}
    return _CM[c]
import numpy as _np
_G = _np.fromfile(os.path.join(_RD, 'gfx.bin'), _np.uint8).reshape(-1, 128)
def _pens(code):
    a = _G[code].reshape(-1, 4); bits = _np.unpackbits(a, axis=1).reshape(-1, 4, 8)
    return ((bits[:, 3, :] << 3) | (bits[:, 2, :] << 2) | (bits[:, 1, :] << 1) | bits[:, 0, :]).reshape(16, 2, 8).reshape(16, 16)
def _enc(pen):      # 16x16 pens -> CPS1 tile bytes
    g = pen.reshape(16, 2, 8).reshape(-1, 8); out = _np.zeros((len(g), 4), _np.uint8)
    for k in range(4): out[:, k] = _np.packbits((g >> k) & 1, axis=1)[:, 0]
    return out.reshape(-1).tobytes()
_HASH = None
def tile_hash():
    global _HASH
    if _HASH is None:
        _HASH = {}
        bits = _np.unpackbits(_G.reshape(-1, 32, 4), axis=2).reshape(-1, 32, 4, 8)
        pen = (bits[:, :, 3, :] << 3) | (bits[:, :, 2, :] << 2) | (bits[:, :, 1, :] << 1) | bits[:, :, 0, :]
        for t in range(len(_G) - 1, -1, -1): _HASH[pen[t].tobytes()] = t
    return _HASH
FREE = None
class Frames:
    """resolve Saturn frames to arcade addresses; new frames are appended to blob (arcade address base + offset)"""
    def __init__(self, base, free=()):
        self.base = base; self.blob = bytearray(); self.done = {}; self.stats = collections.Counter()
        self.free = list(free); self.newtiles = {}; self.cellcode = {}
    def tile(self, c, d, k):
        """arcade tile code for Saturn cell k (pens: Saturn = 15 - arcade); a free code with the Saturn's pixels if none"""
        import sscell
        key = (c, k)
        if key not in self.cellcode:
            pen = 15 - sscell.pens(sscell.cell(d, k))
            g = pen.reshape(16, 2, 8).reshape(-1, 8)
            h = tile_hash().get(g.astype(_np.uint8).tobytes())
            if h is None:
                assert self.free, 'no free tile code left'
                h = int(self.free.pop(0)); self.newtiles[h] = _enc(pen.astype(_np.uint8)); self.stats['new tiles'] += 1
            self.cellcode[key] = h
        return self.cellcode[key]
    def put(self, prefix, body):
        while len(self.blob) & 1: self.blob.append(0)
        self.blob += prefix; a = self.base + len(self.blob); self.blob += body; return a
    def resolve(self, c, d, f, depth=0):
        key = (c, f)
        if key in self.done: return self.done[key]
        r = self._resolve(c, d, f, depth); self.done[key] = r
        if depth == 0: self.stats['ok' if r else 'none'] += 1
        return r
    def _resolve(self, c, d, f, depth):
        H = sw(d, f); t = H >> 8; prefix = d[f - 6:f]
        if t == 0x08:
            m = match(d, f)
            if m: return m[0]
            H, C, ps = ss_t08(d, f); cm = cellmap(c); body = struct.pack('>HH', H, C)
            for x, y, at, cells in ps:
                if cells[0] not in cm: return None
                code, low = cm[cells[0]]
                if any(cm.get(cl, (None,))[0] != code + 16 * r for r, cl in enumerate(cells)): return None
                body += struct.pack('>HHHH', x, y, ((len(cells) - 1) << 12) | (at & 0x0F00) | low, code)
            end = f + 6 + sum(6 + 2 * len(p[3]) for p in ps)
            return self.put(prefix, body + d[end:end + 32])     # hit boxes etc. as the Saturn has them (+ some spare)
        if depth > 3: return None
        if t in (0x20, 0x18):
            b = self.resolve(c, d, f + 2 + s16(sw(d, f + 2)), depth + 1)
            if not b: return None
            return self.put(prefix, struct.pack('>HI', H, b) + d[f + 4:f + 14])     # 0x18: dx, dy follow; 0x20: the rest as is
        if t == 0x10:                                   # per-object offset table: the base frame alone
            return self.resolve(c, d, f + 2 + s16(sw(d, f + 2)), depth + 1)
        if t == 0x0C:
            b1 = self.resolve(c, d, f + 2 + s16(sw(d, f + 2)), depth + 1)
            b2 = self.resolve(c, d, f + 4 + s16(sw(d, f + 4)), depth + 1) or b1
            if not b1: return None
            return self.put(prefix, struct.pack('>HII', H, b1, b2))
        if t in (0x14, 0x04):                           # cell grids: attr, (0x14: count), x, y, shape (word -> long), cells
            at = sw(d, f + 2); o = f + 4; body = struct.pack('>HH', H, (at >> 8) | ((at & 0xC0) >> 1))
            if t == 0x14: body += d[o:o + 2]; o += 2
            shape = {4: 0xA9184, 5: 0xA9230, 6: 0xA92F4}.get(sw(d, o + 4))
            if shape is None: return None
            body += d[o:o + 4] + struct.pack('>I', shape); o += 6
            n = H & 0xFF
            while n > 0:
                k = sw(d, o); o += 2
                if k & 0x8000: body += struct.pack('>H', k); continue
                body += struct.pack('>H', self.tile(c, d, k)); n -= 1
            return self.put(prefix, body + d[o:o + 32])
        return None
