#!/usr/bin/env python3
"""MAME wof.zip (parent set with the wofj folder, as MAME stores it) -> the ROM images the tools use:
prg.bin (68000 program, 1 MB), gfx.bin (CPS-A graphics, 4 MB), qa.bin (Z80, Kabuki-encrypted) and the QSound
files under their MAME names (tk2_qa.5k, tk2-q1.1k .. tk2-q4.4k) for the sound renderer.
usage: rom.py wof.zip OUTDIR"""
import sys, os, zipfile, hashlib
z = zipfile.ZipFile(sys.argv[1]); out = sys.argv[2]; os.makedirs(out, exist_ok=True)
def r(p):
    names = z.namelist()
    if p in names: return z.read(p)
    for n in names:                             # split sets / other folder layouts: match by file name
        if os.path.basename(n) == os.path.basename(p) and (('/' not in p) or n.endswith(p)): return z.read(n)
    sys.exit('missing ROM file %s (wofj set)' % p)
def swap(b): x = bytearray(b); x[0::2], x[1::2] = b[1::2], b[0::2]; return bytes(x)
prg = swap(r('wofj/tk2j_23c.8f')) + swap(r('wofj/tk2j_22c.7f'))
g = bytearray(0x400000)
for base, nm in ((0, ['tk2-1m.3a', 'tk2-3m.5a', 'tk2-2m.4a', 'tk2-4m.6a']),
                 (0x200000, ['wofj/tk2_05.7a', 'wofj/tk2_06.8a', 'wofj/tk2_07.9a', 'wofj/tk2_08.10a'])):
    for k, n in enumerate(nm):
        d = r(n)
        for i in range(0, len(d), 2): g[base + i * 4 + k * 2:base + i * 4 + k * 2 + 2] = d[i:i + 2]
files = {'prg.bin': prg, 'gfx.bin': bytes(g), 'qa.bin': r('tk2_qa.5k')}
for n in ('tk2_qa.5k', 'tk2-q1.1k', 'tk2-q2.2k', 'tk2-q3.3k', 'tk2-q4.4k'): files[n] = r(n)
SHA1 = {}
for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'rom.sha1')):
    h, n = l.split(); SHA1[n] = h
bad = 0
for n, d in files.items():
    open(os.path.join(out, n), 'wb').write(d)
    h = hashlib.sha1(d).hexdigest()
    if h != SHA1[n]: print('WARNING: %s sha1 %s (expected %s): not the MAME wofj set?' % (n, h, SHA1[n])); bad += 1
print('ROM images ok' if not bad else 'ROM images written with %d mismatches' % bad)
sys.exit(1 if bad else 0)
