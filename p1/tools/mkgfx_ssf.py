#!/usr/bin/env python3
"""WoF 32xM sprites for the SSF cartridge: one 1 MB image per scene (slots 6-7, cart 0x300000-0x3FFFFF).
  image = u32 table[0x8000] (r0 << 28 | r1 << 24 | cart address & 0xFFFFFF, 0 = not in this image)
          + 4bpp packed tiles (left pixel high nibble, pen 15 transparent), only rows r0..r1
  contents: the tiles the scene uses + menu/attract tiles + tiles used in many scenes,
            then filled up with the remaining used tiles (most widely used first) and the rest of the sprite ROM
  + u32 s3tab[0x2000] at 0x20000 (scroll3 32x32 tiles: r0 << 27 | r1 << 22 | cart address & 0x3FFFFF), 16 bytes a row
  image 13 = menus, story, palace, character select (everything without an MD background)
usage: mkgfx_ssf.py gfx.bin usage_dir out_prefix   (S.npy sprites bool[16][0x8000], S2.npy scroll2 [16][0x8000],
       S3.npy scroll3 [16][0x2000]; rows 0-12 scenes, 13 menu)
writes out.img0 .. out.img13 (1 MB each) and out.s1, out.s1blank"""
import sys, struct, numpy as np
G = np.fromfile(sys.argv[1], np.uint8); ud = sys.argv[2]; out = sys.argv[3]
import os
U = np.load(ud + '/S.npy') | np.load(ud + '/S2.npy'); U3 = np.load(ud + '/S3.npy')
if os.path.exists(ud + '/S4.npy'): U = U | np.load(ud + '/S4.npy')          # bot runs with every character (V1.5)
if os.path.exists(ud + '/S3X.npy'): U3 = U3 | np.load(ud + '/S3X.npy')       # V3.20: scroll3 tiles the 32X needs to punch the sprites under it (scroll3 over the sprites)
if os.path.exists(ud + '/S5.npy'): U = U | np.load(ud + '/S5.npy')          # V3.18: 32X port runs through stages 7-8 (rooms the bots never reached)
if os.path.exists(ud + '/CT2.npy'):                                        # V3.7: continue screen scroll2/3 (any gameplay scene; the 32X draws it)
    U[:13] |= np.load(ud + '/CT2.npy'); U3[:13] |= np.load(ud + '/CT3.npy')
if os.path.exists(ud + '/A13.npy'): U[13] |= np.load(ud + '/A13.npy')      # V2.5: attract screens after the demos (wofref USED3: no credit, 0xFF633B set)
END = os.path.exists(ud + '/E.npy')                                         # V3.13: the end of stage 8 + the ending (wofref ENDONLY) -> image 19
if END:
    U = np.vstack([U, np.load(ud + '/E.npy')[None]]); U3 = np.vstack([U3, np.load(ud + '/E3.npy')[None]])
    if os.path.exists(ud + '/E2.npy'): U[-1] |= np.load(ud + '/E2.npy'); U3[-1] |= np.load(ud + '/E23.npy')   # V3.21: + the port runs' ending, stage 8's scroll2, the palace heroes (players unseen in the ending runs)
CH = np.load(ud + '/C.npy') if os.path.exists(ud + '/C.npy') else np.zeros((5, 0x8000), bool)   # character-only tiles
if os.path.exists('build/ura_tiles.txt'):                                 # V3.4: tiles of the URA cell-grid frames
    for ln in open('build/ura_tiles.txt'):
        c, t = ln.split(); CH[int(c)][int(t, 16)] = True
allch = CH.any(0)
CHCAP = 0x40000
SCAP = 0xC0000                              # gameplay scene images: tiles below 0xC0000, the MD background above
def pack(region):
    a = region.reshape(-1, 4); bits = np.unpackbits(a, axis=1).reshape(-1, 4, 8)
    pen = (bits[:, 3, :] << 3) | (bits[:, 2, :] << 2) | (bits[:, 1, :] << 1) | bits[:, 0, :]
    return ((pen[:, 0::2] << 4) | pen[:, 1::2]).astype(np.uint8).reshape(-1)
spr = pack(G).reshape(0x8000, 16, 8)
blank = (spr == 0xFF).all(2)
r0 = np.zeros(0x8000, int); r1 = np.full(0x8000, -1)
for t in range(0x8000):
    nz = np.nonzero(~blank[t])[0]
    if len(nz): r0[t], r1[t] = nz[0], nz[-1]
size = np.where(r1 >= 0, (r1 - r0 + 1) * 8, 0)
# unique tile bodies (identical tiles share data)
key = {}; canon = np.arange(0x8000)
for t in np.nonzero(size)[0]:
    b = spr[t].tobytes()
    if b in key: canon[t] = key[b]
    else: key[b] = t
s3 = pack(G).reshape(0x2000, 32, 16)
b3 = (s3 == 0xFF).all(2)
q0 = np.zeros(0x2000, int); q1 = np.full(0x2000, -1)
for t in range(0x2000):
    nz = np.nonzero(~b3[t])[0]
    if len(nz): q0[t], q1[t] = nz[0], nz[-1]
cnt = U[:13].sum(0); anyu = U[:15].any(0)
common = cnt >= 6
common[0x5C00:0x5D40] = True
W45 = np.zeros(0x8000, bool); W45[0x4500:0x4550] = True
common[0x4500:0x4550] = True      # V3.18: weapon items (swords) on the ground and swung by a hero after the pickup: any stage      # dialogue portraits (every character, every ally / enemy officer): each shows only after a boss falls
# sprite ROM region (from the arcade usage map): gfx 0x000000-0x23FFFF and 0x2E0000-0x33FFFF
region = np.zeros(0x8000, bool); region[:0x240000 // 128] = True; region[0x2E0000 // 128:0x340000 // 128] = True
CART = 0x02000000; BASE = 0x300000; TAB = 0x28000; CAP = 0x100000
chdat = []; chloc = []
for c in range(5):
    cb = bytearray(); cpl = {}; loc = {}
    for t in np.nonzero(CH[c] & (size > 0))[0]:
        cc = int(canon[t])
        if cc not in cpl:
            d = spr[cc][r0[cc]:r1[cc] + 1].tobytes(); cpl[cc] = len(cb); cb += d
        loc[int(t)] = (int(r0[cc]), int(r1[cc]), cpl[cc])
    assert len(cb) <= CHCAP, 'character %d tiles do not fit: %d KB' % (c, len(cb) // 1024)
    open('%s.chr%d' % (out, c), 'wb').write(bytes(cb)); chdat.append(bytes(cb)); chloc.append(loc)
    print('character %d: %d tiles, %d KB' % (c, len(loc), len(cb) // 1024))
# V3.11: character tiles go through an indirection: entry address = 0x800000 | c << 20 | offset in character c's blob;
# the SH-2 adds the base of character c in the slot-5 bank mapped now (several characters per bank, 2-3 players)
def chents(c):
    return {t: (a0 << 28) | (a1 << 24) | 0x800000 | (c << 20) | off for t, (a0, a1, off) in chloc[c].items()}
chents_all = {}
for c in range(5): chents_all.update(chents(c))
# scenes with every hero on screen (palace after stage 1 / bonus, Sun Quan's palace): their tiles seen there are in the image
PAL = {k: np.load('%s/P%d.npy' % (ud, k)) for k in (2, 9) if os.path.exists('%s/P%d.npy' % (ud, k))}
DEMO = [(0, 0, 1), (3, 1, 2), (7, 2, 3), (10, 3, 4)]     # attract demos (two players): image 15+d = scene DEMO[d][0]
for k in range(15 + len(DEMO) + (1 if END else 0)):
    ending = k == 15 + len(DEMO)                         # V3.13: image 19, row 16; its last 64 KB hold the ending code (sh2 .x3)
    sk = 16 if ending else k if k < 15 else DEMO[k - 15][0]; play = (k < 13 or k >= 15) and not ending
    order = []
    xch = allch if play else np.zeros(0x8000, bool)      # gameplay: character tiles come from the character bank
    if ending: xch = allch & ~U[sk]                       # V3.16: the ending too (the players' bank is mapped): tiles not seen in the ending runs
    if sk in PAL: xch = xch & ~PAL[sk]                     # palace / bonus stages: every hero on screen -> their tiles seen there in the image
    if sk == 12 and play:                                # V3.18: stage 8 is full: only the sword tiles the runs missed (not all of
        U[sk][[0x416d, 0x416e, 0x419a, 0x419b, 0x41ab, 0x41af, 0x41bf,          # 0x4500-0x454F) + soldier frames the runs missed
               0x4508, 0x450c, 0x450d, 0x450f, 0x4518, 0x451a, 0x451b, 0x451c, 0x451d, 0x451e, 0x451f,
               0x4528, 0x452a, 0x452b, 0x452e, 0x452f, 0x4538, 0x453a, 0x453b, 0x454b,
               0x4509, 0x4519, 0x4529, 0x450e, 0x4539, 0x4549]] = True   # V3.23: Guan Yu's sword after the pickup (state 6)
    must = np.nonzero((U[sk] | ((common & ~W45 & (cnt > 0) if sk == 12 else common & (cnt > 0) if sk == 8 else common) if play else False)   # V3.23: stage 8: not the portrait tiles no run ever showed (V3.29: stage 6 too, room for the crowd tiles) (room for the tree tiles the 32X punches with)
                       # V3.20: stage 8 is full: only the weapon tiles seen there (U)
         | (PAL[sk] if sk in PAL else False)) & (size > 0) & ~xch)[0]
    used_other = np.nonzero(anyu & ~(U[sk] | common) & (size > 0) & ~xch)[0]
    used_other = used_other[np.argsort(-cnt[used_other], kind='stable')]
    rest = np.nonzero(region & ~anyu & (size > 0) & ~xch)[0]
    cap = SCAP if play else CAP - 0x10000 if ending else CAP
    img = bytearray(b'\xff' * CAP); tab = [0] * 0x8000; pos = TAB; placed = {}
    pos2 = cap2 = 0                                       # gameplay: tiles also after the MD background (image + 0xC0000 + its size)
    if play:
        bgf = '%s/bg%d.bin' % (os.environ.get('BGDIR', 'data/bg'), sk)
        bgs = os.path.getsize(bgf) if os.path.exists(bgf) else 0
        bgo = 0xC0000 if bgs <= 0x40000 else 0xB0000     # V3.20: a background over 256 KB starts at +0xB0000 (md/bg.c looks there too)
        assert bgs <= 0x100000 - bgo, 'background %d too big' % sk
        cap = bgo; pos2 = bgo + ((bgs + 15) & ~15); cap2 = CAP
    if play or ending:
        for t, v in chents_all.items():
            if xch[t]: tab[t] = v
    ext = bytearray(); EXTBASE = 0x2C0000; EXTCAP = (0x30BD0 if k == 14 else 0x40000) if not play and not ending else 0   # V3.30: image 14's bank also holds the stage-start, scene-event and URA code (the round-intro map runs gameplay code)   # menus: no MD background, its 256 KB hold tiles
    nmust = 0; nfill = 0; full = False
    hole = 0x20000 + 4 * 0x10; HOLEEND = 0x20000 + 4 * 0x1800 if play else 0   # s3tab entries 0x10-0x1BFF (24 KB; V3.20: from 0x10; V3.21: 0x1800-0x1BFF = scroll1 part C2, tools/mkrom.py)
    tab3 = [0] * 0x2000; n3 = 0
    for t in np.nonzero(U3[sk] & (q1 >= 0))[0]:
        d = s3[t][q0[t]:q1[t] + 1].tobytes()
        assert pos + len(d) <= cap, 'scene %d: scroll3 does not fit' % k
        img[pos:pos + len(d)] = d
        tab3[t] = (int(q0[t]) << 27) | (int(q1[t]) << 22) | ((CART + BASE + pos) & 0x3FFFFF); pos += len(d); n3 += 1
    for grp, lst in ((0, must), (1, used_other), (2, rest)):
        for t in lst:
            c = int(canon[t])
            if c not in placed:
                d = spr[c][r0[c]:r1[c] + 1].tobytes()
                if pos + len(d) <= cap:
                    img[pos:pos + len(d)] = d; placed[c] = BASE + pos; pos += len(d)
                elif pos2 + len(d) <= cap2:
                    img[pos2:pos2 + len(d)] = d; placed[c] = BASE + pos2; pos2 += len(d)
                elif hole + len(d) <= HOLEEND:              # V3.18: gameplay: the unused part of s3tab (scroll3 codes < 0x1C00 never occur)
                    img[hole:hole + len(d)] = d; placed[c] = BASE + hole; hole += len(d)
                elif len(ext) + len(d) <= EXTCAP:
                    placed[c] = EXTBASE + len(ext); ext += d
                else:
                    if grp == 0: print('OVER', k, sum(len(spr[int(canon[u])][r0[int(canon[u])]:r1[int(canon[u])] + 1].tobytes()) for u in lst[list(lst).index(t):] if int(canon[u]) not in placed))
                    assert grp > 0, 'scene %d: needed tiles do not fit (tile %x of %d must, %d bytes)' % (k, t, len(must), len(d))
                    full = True; break
            tab[t] = (int(r0[c]) << 28) | (int(r1[c]) << 24) | ((CART + placed[c]) & 0xFFFFFF)
            if grp == 0: nmust += 1
            else: nfill += 1
        if full: break
    if sk == 12 and play:                                 # V3.16: stage 8's fence (scroll3, drawn by the 32X over the MD background while
        for grp, base, cap, ts in ((0, 0x2F0700, 0x4D0, (0x1DA0, 0x1DA1, 0x1DE0, 0x1DE4)),   # it stands): in every character bank,
                                   (1, 0x2FFA00, 0x600, (0x1DA4, 0x1DA5, 0x1DE1)),         # +0x70700 and +0x7FA00 (after the URA code)
                                   (2, 0x2EFBD0, 0xB30, (0x1DAA, 0x1DAF, 0x1DB1, 0x1DB2, 0x1DB4, 0x1DEB))):   # V3.22: the scaffold, +0x6FBD0
            fb = bytearray()
            for t in ts:
                d = s3[t][q0[t]:q1[t] + 1].tobytes()
                tab3[t] = (int(q0[t]) << 27) | (int(q1[t]) << 22) | (base + len(fb)); fb += d
            assert len(fb) <= cap, 'fence tiles %d' % grp
            open(out + ('.fen', '.fen2', '.fen3')[grp], 'wb').write(bytes(fb))
    assert not any(tab3[0x10:0x1C00]), 'scene %d: scroll3 codes in the s3tab hole' % k
    t3b = bytearray(struct.pack('>8192I', *tab3))
    if play: t3b[0x40:0x6000] = img[0x20040:0x26000]
    img[:0x20000] = struct.pack('>32768I', *tab); img[0x20000:0x28000] = t3b
    open('%s.img%d' % (out, k), 'wb').write(img)
    if not play and not ending: open('%s.ext%d' % (out, k), 'wb').write(bytes(ext))
    print('scene %2d: %5d needed + %5d extra tiles, %d scroll3, %d KB + %d KB used%s' % (k, nmust, nfill, n3, (pos + max(0, pos2 - (bgo if play else SCAP))) // 1024 if play else pos // 1024, len(ext) // 1024, ' (full)' if full else ''))
s1 = pack(G[0x340000:0x380000]).reshape(0x1000, 8, 2, 4)
open(out + '.s1', 'wb').write(s1.tobytes())
bl = bytes((1 if (s1[c, :, 0, :] == 0xFF).all() else 0) | (2 if (s1[c, :, 1, :] == 0xFF).all() else 0) for c in range(0x1000))
open(out + '.s1blank', 'wb').write(bl)
