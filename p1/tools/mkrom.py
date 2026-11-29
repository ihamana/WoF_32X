#!/usr/bin/env python3
"""WoF 32xM cartridge, SSF mapper (512 KB banks).  usage: mkrom.py BUILD PRG BGDIR OUT   (see sh2/layout.h)
V3.11 layout (2-3 players: several characters in the slot-5 bank):
 bank 0: MD, URA demos, SH-2 lo, scroll1 half-cell index + part A of the scroll1 half cells, rom code 3, cold code (rom2)
 banks 1-2: arcade program;  banks 3-4: cold translated code
 slot 5 banks (all: scroll1 part B at +0):
   5      boot bank: hot code load image at +0x40000 (mapped at power on / reset: the MD resets the banks first)
   6-11   character banks: characters {4, a, b} (COMBOS) back to back from +0x21000, u32 base[8] at +0x6FFC0,
          scene-event code (rom5) at +0x70000, URA code at +0x78000
   12, 13 menus (images 13, 14): extra tiles at +0x40000
 scene image k (slots 6-7): banks 14+2k, 15+2k (k 0-18; 15-18 = attract demos); gameplay scenes have their MD background
   (BGDIR/bgK.bin) at +0xC0000; every image holds scroll1 part C in its sprite table's unused tail (codes 0x6800-0x7FFF)"""
import sys, struct, os
B, PRG, BG, OUT = sys.argv[1:5]
N = 15
DEMO = [0, 3, 7, 10]              # scene of attract demo d (tools/mkgfx_ssf.py DEMO)
import itertools
COMBOS = list(itertools.combinations(range(5), 3))   # V3.11 (plan A): every three heroes; sh2/render.c combo_mask
NIMG = N + len(DEMO) + (1 if os.path.exists(B + '/ssf.img%d' % (N + len(DEMO))) else 0)   # V3.13: + image 19 (the ending, its code at +0xF0000)
NB5 = len(COMBOS); MENU5 = 6 + NB5; IMG0 = MENU5 + 2   # banks: 5 boot, 6.. characters, MENU5.. menus, IMG0+2k images
END5 = IMG0 + 2 * NIMG                              # V3.13: slot-5 bank of the ending (image 19): scroll1 parts B + M, scene-event and URA code
cart = bytearray(b'\xff' * ((IMG0 + 2 * NIMG + (1 if NIMG > N + len(DEMO) else 0)) * 0x80000))
def put(o, d, lim, what):
    assert len(d) <= lim, '%s too big: 0x%X > 0x%X' % (what, len(d), lim)
    cart[o:o + len(d)] = d
put(0x000000, open(B + '/md.bin', 'rb').read(), 0x5000, 'md.bin')   # V3.24: 0x4800 -> 0x5000
put(0x005000, open(B + '/demo.bin', 'rb').read(), 0x3000, 'URA demos + frames')   # V3.24: 0x4800 -> 0x5000 (main.c)   # V3.1/V3.3: arcade page 0x1F (main.c)
put(0x008000, open(B + '/sh2.bin', 'rb').read(), 0x5000, 'sh2 lo')
put(0x01E000, open(B + '/rc3.bin', 'rb').read(), 0x2000, 'rom code 3')
# ---- scroll1: 0x2000 half cells (k = code - 0xD000: 0xD000-0xDFFF left halves, 0xE000-0xEFFF right halves = Chinese glyphs),
#      32 bytes each (8 rows x 4 bytes); non-blank ones stored once, u16 index[k] at 0xD000:
#      v = 0 blank, v < 0x1000: address v << 5, else 0x260000 + (v << 5)  (slot 5 from 0x280000, image tail 0x31A000)
s1 = bytearray(open(B + '/ssf.s1', 'rb').read()); s1bl = bytearray(open(B + '/ssf.s1blank', 'rb').read())
if os.path.exists(B + '/zh.s1'):                 # Chinese glyphs: right halves of 0xD000-0xDFFF (codes 0xE000-0xEFFF)
    zh = open(B + '/zh.s1', 'rb').read()
    for k in range(0x1000):
        g = zh[k * 32:k * 32 + 32]
        for y in range(8): s1[k * 64 + y * 8 + 4:k * 64 + y * 8 + 8] = g[y * 4:y * 4 + 4]
        s1bl[k] = (s1bl[k] & 1) | (2 if g == b'\xff' * 32 else 0)
if os.path.exists(B + '/zh8.d'):                 # 8-pixel Chinese glyphs over unused 8x8 kana cells (left halves)
    z8 = open(B + '/zh8.d', 'rb').read()
    for i in range(0, len(z8), 34):
        k = struct.unpack('>H', z8[i:i + 2])[0] - 0xD000; g = z8[i + 2:i + 34]
        for y in range(8): s1[k * 64 + y * 8:k * 64 + y * 8 + 4] = g[y * 4:y * 4 + 4]
        s1bl[k] &= ~1
put(0x020000, bytes(s1bl), 0x1000, 's1blank')
IDX = 0xD000; A0, A1 = 0x11000, 0x1E000            # bank 0 part A
C0, C1 = 0x1A000, 0x20000                          # image part C (sprite table entries 0x6800-0x7FFF)
C2, C3 = 0x26000, 0x27000                          # V3.21: image part C2 (scroll3 table entries 0x1800-0x1BFF: no scroll3 code there; mkgfx keeps it free)
# V3.11 (plan A): half cells needed in play (mkzh s1_game.txt) in A, C and slot-5 part B (every slot-5 bank); the others
# (story, ending, profiles, ranking, credits, the replaced Japanese text) only in part M after B in the menu / boot banks
game = {int(x, 16) for x in open(B + '/s1_game.txt')} if os.path.exists(B + '/s1_game.txt') else set(range(0x2000))
if os.path.exists('data/use/s1_extra.txt'): game |= {int(x, 16) for x in open('data/use/s1_extra.txt')}   # V3.21: scroll1 cells seen in play (port runs: boss names at the bottom)
def half(k):
    c, h = k & 0xFFF, k >> 12
    return bytes(b for y in range(8) for b in s1[c * 64 + y * 8 + 4 * h:c * 64 + y * 8 + 4 * h + 4])
units = {}; order = []; isg = []
for want in (True, False):
    for k in range(0x2000):
        if (k in game) != want: continue
        d = half(k)
        if d == b'\xff' * 32 or d in units: continue
        units[d] = len(order); order.append(d); isg.append(want)
ng = sum(isg)
# part A: bank 0 0x11000-0x1E000, and the ends of the URA demo block and of rom code 3
dl = os.path.getsize(B + '/demo.bin'); rl = os.path.getsize(B + '/rc3.bin')
ml = os.path.getsize(B + '/md.bin'); sl = os.path.getsize(B + '/sh2.bin')
AR = [(A0, A1), ((ml + 31) & ~31, 0x5000), ((0x5000 + dl + 31) & ~31, 0x8000), ((0x8000 + sl + 31) & ~31, 0xD000),   # V3.24: + after md.bin, after sh2 lo
      ((0x1E000 + rl + 31) & ~31, 0x20000)]
aslots = [a for lo, hi in AR for a in range(lo, hi - 31, 32)]
nA = len(aslots); nC = (C1 - C0) // 32; nC2 = (C3 - C2) // 32
addr = []; partB = bytearray(); partC = bytearray(); partC2 = bytearray(); partM = bytearray()
for i, d in enumerate(order):
    if i < nA: a = aslots[i]; cart[a:a + 32] = d
    elif i < nA + nC: a = 0x300000 + C0 + len(partC); partC += d
    elif i < nA + nC + nC2 and isg[i]: a = 0x300000 + C2 + len(partC2); partC2 += d
    elif isg[i]: a = 0x280000 + len(partB); partB += d
    else: a = -1; partM += d
    addr.append(a)
B1 = (len(partB) + 0x1F) & ~0x1F                   # characters from here (character banks), part M from here (menu / boot banks)
mo = 0
for i in range(len(order)):
    if addr[i] < 0: addr[i] = 0x280000 + B1 + mo; mo += 32
assert B1 + len(partM) <= 0x40000, 'scroll1 part M reaches the menu tiles'
idx = [0] * 0x2000
def enc(a): return a >> 5 if a < 0x20000 else (a - 0x260000) >> 5
for k in range(0x2000):
    d = half(k)
    if d != b'\xff' * 32: idx[k] = enc(addr[units[d]])
put(IDX, struct.pack('>8192H', *idx), A0 - IDX, 's1 index')
print('scroll1: %d half cells (%d in play), part B %d KB, part C %d KB, part M %d KB' % (len(order), ng, len(partB) // 1024, len(partC) // 1024, len(partM) // 1024))
put(0x021000, open(B + '/rom2.bin', 'rb').read(), 0x5F000, 'cold code (bank 0)')
put(0x080000, open(PRG, 'rb').read()[:0x100000], 0x100000, 'prg')
rom = open(B + '/rom.bin', 'rb').read()
put(0x180000, rom, 0x100000, 'cold code')
def slot5(bank, menu=False):
    b = bank * 0x80000; put(b, partB, B1, 'scroll1 part B')
    if menu: put(b + B1, partM, 0x40000 - B1, 'scroll1 part M')
    return b
b = slot5(5, True); put(b + 0x40000, open(B + '/hot.bin', 'rb').read(), 0x10000, 'hot code')
chr_ = [open('%s/ssf.chr%d' % (B, c), 'rb').read() for c in range(5)]
ura = open(B + '/ura.bin', 'rb').read(); rom5 = open(B + '/rom5.bin', 'rb').read()
for m, cs in enumerate(COMBOS):
    b = slot5(6 + m); pos = B1; base = [0] * 8
    for c in cs:
        put(b + pos, chr_[c], 0x717C0 - pos, 'characters %s' % (cs,)); base[c] = 0x02280000 + pos
        pos = (pos + len(chr_[c]) + 15) & ~15
    assert pos <= 0x6FBD0 or os.environ.get('MKROM_LOOSE'), 'character bank %d: no room for the fence tiles (0x%X)' % (6 + m, pos)
    if os.path.exists(B + '/ssf.fen3'): put(b + 0x6FBD0, open(B + '/ssf.fen3', 'rb').read(), 0xB30, 'scaffold tiles')   # V3.22 (0x022EFBD0)
    if os.path.exists(B + '/ssf.fen'): put(b + 0x70700, open(B + '/ssf.fen', 'rb').read(), 0x4D0, 'fence tiles')   # V3.16 (0x022F0700)
    put(b + 0x70BD0, open(B + '/x316.bin', 'rb').read(), 0xBF0, 'stage-start code')                                 # V3.16 (0x022F0BD0)
    cart[b + 0x717C0:b + 0x717E0] = struct.pack('>8I', *base)
    cart[b + 0x717E0:b + 0x717E4] = struct.pack('>I', 0x02280000 + B1)   # (render.c S1CHK test builds)
    put(b + 0x71800, rom5, 0x6800, 'scene-event code')    # V3.7 (V3.11: +0x71800, 0x022F1800)
    put(b + 0x78000, ura, 0x7A00, 'URA code')             # V3.1: +0x78000 (0x022F8000)
    if os.path.exists(B + '/ssf.fen2'): put(b + 0x7FA00, open(B + '/ssf.fen2', 'rb').read(), 0x600, 'fence tiles 2')   # V3.16 (0x022FFA00)
    print('character bank %d %s: %d KB free (0x%X below the scaffold tiles)' % (6 + m, cs, (0x717C0 - pos) // 1024, 0x6FBD0 - pos))
if NIMG > N + len(DEMO):
    b = slot5(END5, True); put(b + 0x71800, rom5, 0x6800, 'scene-event code'); put(b + 0x78000, ura, 0x7A00, 'URA code')
    put(b + 0x70BD0, open(B + '/x316.bin', 'rb').read(), 0xBF0, 'stage-start code')   # V3.16
    assert END5 == 58, 'md/boot.s bank_switch: image 19 -> slot-5 bank 58'
for k in (13, 14):
    b = slot5(MENU5 + k - 13, True)
    if os.path.exists('%s/ssf.ext%d' % (B, k)): put(b + 0x40000, open('%s/ssf.ext%d' % (B, k), 'rb').read(), 0x30BD0 if k == 14 else 0x40000, 'tiles %d' % k)
    if k == 14:   # V3.30: the round-intro map (image 14) runs during play: x_extra2 / x316 / URA code must be there (it crashed at stage 7)
        put(b + 0x70BD0, open(B + '/x316.bin', 'rb').read(), 0xBF0, 'stage-start code'); put(b + 0x71800, rom5, 0x6800, 'scene-event code'); put(b + 0x78000, ura, 0x7A00, 'URA code')
for k in range(NIMG):
    sk = k if k < N else DEMO[k - N] if k < N + len(DEMO) else 99
    bi = (IMG0 + 2 * k) * 0x80000
    img = bytearray(open('%s/ssf.img%d' % (B, k), 'rb').read())
    assert img[C0:C1] == bytes(C1 - C0), 'image %d uses sprite codes 0x6800-0x7FFF' % k
    img[C0:C0 + len(partC)] = partC
    assert img[C2:C3] == bytes(C3 - C2), 'image %d uses scroll3 table entries 0x1800-0x1BFF' % k
    img[C2:C2 + len(partC2)] = partC2
    put(bi, img, 0x100000, 'image %d' % k)
    if sk == 99:
        assert img[0xF0000:] == b'\xff' * 0x10000, 'image %d reaches the ending code' % k
        put(bi + 0xF0000, open(B + '/x3.bin', 'rb').read(), 0x10000, 'ending code')
    if sk < 13 and os.path.exists('%s/bg%d.bin' % (BG, sk)):
        bg = open('%s/bg%d.bin' % (BG, sk), 'rb').read()
        bo = 0xC0000 if len(bg) <= 0x40000 else 0xB0000   # V3.20: as mkgfx_ssf.py (md/bg.c finds it at either place)
        assert img[bo:bo + len(bg)] == b'\xff' * len(bg), 'image %d overlaps background %d' % (k, sk)
        put(bi + bo, bg, 0x100000 - bo, 'background %d' % sk)
struct.pack_into('>I', cart, 0x1A4, len(cart) - 1)
open(OUT, 'wb').write(cart)
print('cold code %d + %d KB, cart %d MB' % (len(rom) // 1024, os.path.getsize(B + '/rom2.bin') // 1024, len(cart) >> 20))
