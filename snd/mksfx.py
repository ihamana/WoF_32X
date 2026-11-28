#!/usr/bin/env python3
"""Effects for the Mega-CD sub CPU: the arcade renders (ref/out/cXXX.wav, 24096 Hz, command at 0.5 s) ->
OKI ADPCM (4 bit, 12-bit signal, the decoder of cd/pcm_asm.s) at 16 kHz.
out: sfx.bin (the data as loaded: PRG-RAM part then Word RAM part), sfx_tab.bin (0x200 codes x 16 bytes:
  u32 address, u32 bytes, u32 loop byte offset (0 = none; bit 31 = starts at the low nibble), u16 g, u16 st x64 at the loop),
  sfx_layout.json"""
import numpy as np, glob, json, struct, hashlib
from scipy.signal import resample_poly
SR_IN, SR = 24096, 16000
PRG0, PRG1, WR0, WR1 = 0x12000, 0x7E000, 0x80000, 0xC0000
steps = [16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552]
adj = [-1,-1,-1,-1,2,4,6,8]
def enc(x):
    """x: int array (12-bit signal). greedy OKI ADPCM; returns nibbles and the (g, st) state before each sample"""
    g, st = 0, 0; out = []; states = []
    for s in x:
        states.append((g, st))
        best = None
        for n in range(16):
            d = ((2 * (n & 7) + 1) * steps[st]) >> 3
            v = g - d if n & 8 else g + d
            v = max(-2048, min(2047, v))
            e = abs(v - s)
            if best is None or e < best[0]: best = (e, n, v)
        _, n, g = best
        st = max(0, min(48, st + adj[n & 7]))
        out.append(n)
    return out, states
codes = {}
import os
for f in sorted(glob.glob(os.environ.get('SFXIN', 'ref/out') + '/c*.wav')):
    k = int(os.path.basename(f)[1:4], 16)
    a = np.fromfile(f, dtype='<i2', offset=44).reshape(-1, 2)[:, 0].astype(np.float64)[int(0.5 * SR_IN):]
    codes[k] = a
LOOPS = {0x50: (0x5645, 0x49DA, 0x8F0), 0x52: (0x6EC2 - 0x0000, 0x6713, 0x980)}   # source: first pass length (end - start), loop length, pitch
peak = max(np.abs(a).max() for a in codes.values())
gain = 1900.0 / (peak / 16)                    # the loudest effect at ~1900 of the 12-bit range
print('peak', peak, 'gain', round(gain, 2))
blob = bytearray(); tab = bytearray(16 * 0x200); seen = {}; layout = {}; wr = False; prg = bytearray(); wrb = bytearray()
for k in sorted(codes):
    a = codes[k]
    nz = np.where(np.abs(a) > 8)[0]
    if not len(nz): continue
    s = a[nz[0]:nz[-1] + 1]
    h = hashlib.md5(s.astype(np.int16).tobytes()).hexdigest()
    if h in seen: tab[16 * k:16 * k + 16] = tab[16 * seen[h]:16 * seen[h] + 16]; layout['%03x' % k] = 'dup %03x' % seen[h]; continue
    seen[h] = k
    loop = None
    if k in LOOPS:
        first, ll, fr = LOOPS[k]
        r = fr / 4096.0                         # source samples per output sample
        n_first = int(round(first / r)); n_loop = int(round(ll / r))
        s = a[nz[0]:nz[0] + n_first]            # start .. the first loop end
        loop = (n_first - n_loop)               # output-sample offset of the loop start
    y = resample_poly(s, SR, SR_IN) * gain / 16
    y = np.clip(np.round(y), -2048, 2047).astype(int)
    if loop is not None:
        lp = int(round(loop * SR / SR_IN)); lp &= ~1
        if len(y) & 1: y = y[:-1]
    if len(y) & 1: y = np.append(y, 0)
    nib, states = enc(y)
    data = bytes((nib[i] << 4) | nib[i + 1] for i in range(0, len(nib), 2))
    if not wr and len(prg) + PRG0 + len(data) > PRG1: wr = True
    if not wr: addr = PRG0 + len(prg); prg += data
    else:
        addr = WR0 + len(wrb); wrb += data
        assert WR0 + len(wrb) <= WR1, 'out of space'
    lo, g, st = 0, 0, 0
    if loop is not None:
        lo = lp // 2; g, st = states[lp]
    struct.pack_into('>IIIHH', tab, 16 * k, addr, len(data), lo, g & 0xFFFF, st * 64)
    layout['%03x' % k] = '%06x %d%s' % (addr, len(data), (' loop %d' % lo) if loop is not None else '')
open('sfx_prg.bin', 'wb').write(prg); open('sfx_wr.bin', 'wb').write(wrb); open('sfx_tab.bin', 'wb').write(tab)
json.dump(layout, open('sfx_layout.json', 'w'), indent=0)
print('PRG-RAM %d bytes (to 0x%x), Word RAM %d bytes' % (len(prg), PRG0 + len(prg), len(wrb)))
