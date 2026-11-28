#!/usr/bin/env python3
"""WoF 32xM Chinese text.  usage: mkzh.py PRG_IN OUT_DIR
 reads data/zh/wof_zh.xlsx (sheet 遊戲文字: column 中文翻譯; sheet 武將與道具名: names, converted to traditional glyphs)
 writes OUT_DIR/prg_zh.bin (patched arcade program) and OUT_DIR/zh.s1 (scroll1 codes 0xE000-0xEFFF: 0x1000 x 8 rows x 4 bytes)
 Glyphs: Source Han Serif TC SemiBold (wght 600) 16 px, grey coverage -> pens 0 (white) / 9 / B (greys), pen 7 (black) outline,
 15 transparent -- the arcade 16x16 font's pens.  Glyph j uses codes c, c+1, c+0x10, c+0x11, c = 0xE000 + (j / 8) * 0x20 + (j % 8) * 2
 (the 68000 text routine 0xC36 writes the 2x2 block from the top-left code; codes >= 0x8000 are 16x16).
 Messages: lines (position word: column byte, row byte; palette; count-1; codes), pages split by 0xFF00, end 0xFFFF.
 The four word-offset tables below (dialog, defeated generals, game over, ending) are repacked as a whole when a message grows."""
import sys, os, struct, numpy as np, openpyxl
from PIL import Image, ImageDraw, ImageFont
P1 = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PRG, OUT = sys.argv[1:3]
d = bytearray(open(PRG, 'rb').read())
W = lambda a: d[a] << 8 | d[a + 1]
def putw(a, v): d[a] = v >> 8 & 255; d[a + 1] = v & 255
FONT = os.path.join(P1, 'data/font/SourceHanSerifTC-VF.otf')
_F = {}
def font(size, wt):
    if (size, wt) not in _F:
        f = ImageFont.truetype(FONT, size); f.set_variation_by_axes([wt]); _F[size, wt] = f
    return _F[size, wt]
def cov(ch, size=16, wt=600, box=16):           # grey coverage 0..1, ink centred in the box (as Dynasty Wars 32xM V3.3)
    Wd = box * 3; im = Image.new('L', (Wd, Wd), 0); ImageDraw.Draw(im).text((box, box), ch, font=font(size, wt), fill=255)
    a = np.array(im, np.float32) / 255; ys, xs = np.nonzero(a > 0.05)
    c = np.zeros((box, box), np.float32)
    if not len(ys): return c
    oy = (ys.min() + ys.max() + 1) // 2 - box // 2; ox = (xs.min() + xs.max() + 1) // 2 - box // 2
    return a[oy:oy + box, ox:ox + box].copy()
def strip(text, width, size=16, wt=600, sq=1.0, room=None, left=False):  # a whole line drawn into width x 16 (squeezed by sq), ink centred
    Wd = width * 3; im = Image.new('L', (Wd, 48), 0); ImageDraw.Draw(im).text((width, 16), text, font=font(size, wt), fill=255)
    a = np.array(im, np.float32) / 255; ys, xs = np.nonzero(a > 0.05)
    a = a[:, xs.min():xs.max() + 1]
    room = room or width - 2
    if a.shape[1] * sq > room: sq = room / a.shape[1]
    if sq != 1.0:
        im2 = Image.fromarray((a * 255).astype(np.uint8)).resize((max(1, int(round(a.shape[1] * sq))), a.shape[0]), Image.LANCZOS)
        a = np.array(im2, np.float32) / 255
    oy = (ys.min() + ys.max() + 1) // 2 - 8
    c = np.zeros((16, width), np.float32); w = min(width, a.shape[1]); x0 = 1 if left else (width - w) // 2
    c[:, x0:x0 + w] = a[oy:oy + 16, :w]
    return c
def shade(c, hi=0, mid=9, lo=11, ring=7):        # pens; 15 = transparent
    H, Wd = c.shape; p = np.full((H, Wd), 15, np.uint8)
    p[c >= 0.15] = lo; p[c >= 0.35] = mid; p[c >= 0.62] = hi
    ink = c >= 0.15; r = np.zeros_like(ink)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            s = np.zeros_like(ink); s[max(dy, 0):H + min(dy, 0), max(dx, 0):Wd + min(dx, 0)] = ink[max(-dy, 0):H - max(dy, 0), max(-dx, 0):Wd - max(dx, 0)]
            r |= s
    p[r & ~ink] = ring
    return p
def big(c):                                      # the CONTINUE letters' style (palette 23): white top to blue bottom, pen 1 outline
    p = shade(c, 8, 8, 8, 1)
    for y in range(16):
        g = (8, 8, 7, 7, 6, 6, 5, 5, 4, 4, 3, 3, 3, 2, 2, 2)[y]
        p[y][(p[y] == 8)] = g
    return p

# ---------------- text ----------------
wb = openpyxl.load_workbook(os.path.join(P1, 'data/zh/wof_zh.xlsx'))
rows = [r for r in wb['遊戲文字'].iter_rows(min_row=2, values_only=True)]
CENTRE = ('開場劇情', '結局劇情', '關卡名稱')
JP2TC = str.maketrans('関黄竜剣戦挙触国', '關黃龍劍戰舉觸國')
# dialog lines longer than 14 characters (the box ends 2 px from the right screen edge, render.c window_x): split / shortened
SPLIT = {'唔⋯⋯事到如今，也只好如此了。': ('唔⋯⋯事到如今，', '也只好如此了。'),
         '夫人與幼子之性命，某家收下了！': ('夫人與幼子之性命，', '某家收下了！'),
         '曹操，終究還是被我等追上了吧！': ('曹操，', '終究還是被我等追上了吧！'),
         '此恩銘記在心！後會有期，劉備兄弟！': ('此恩銘記在心！', '後會有期，劉備兄弟！'),
         '竟無一人敢應戰，莫非膽怯了不成？': ('竟無一人敢應戰，', '莫非膽怯了不成？')}
SHORT = {'\u3000\u3000、\u3000\u3000、\u3000\u3000，辛苦諸位了。': '\u3000\u3000、\u3000\u3000、\u3000\u3000，辛苦了。'}
EXTRA = {0x6A414: '連續技之快，無人能及。', 0x6A960: '連續技加投技，猛攻到底！'}   # profile lines missing from the translation sheet
glyphs = {}                                      # key -> pens 16x16
order = []
# V3.11: which scroll1 half cells the game needs in play (sh2 can then keep the others in the menu banks only):
# glyphs of the in-play text (CUR 'G'), and the arcade's own codes measured in play minus the Japanese text replaced here
CUR = 'G'; usedG = set()
MENU = {'開場劇情', '武將簡介／名次'}   # story, profiles: menus only ('名次畫面' has the stage result's 戰功; the ending and credits: kept in play to be safe)
d0 = bytes(d)
def gl(key, pens=None):
    if key not in glyphs:
        glyphs[key] = pens if pens is not None else shade(cov(key)); order.append(key)
    if CUR == 'G': usedG.add(key)
    j = order.index(key); return 0xE000 + (j // 8) * 0x20 + (j % 8) * 2
def codes_of(t):
    return [0xD020 if ch in '　 ' else gl(ch) for ch in t]
def strip_codes(name, text, n, sq=1.0, style=None, room=None, left=False):
    c = strip(text, 16 * n, sq=sq, room=room, left=left); out = []
    for i in range(n):
        p = (style or shade)(c[:, 16 * i:16 * i + 16]); out.append(gl('%s#%d' % (name, i), p))
    return out
gl('殺')                                          # 0xE000: the HUD's 殺 mark (code immediates 0xD6C40002 -> 0xE0000002, tools/patch_p1.py)
newline = {}                                     # line address (record start) -> (pos, pal, codes)
for r in rows:
    a = int(r[2], 16) - 6; zh = r[9]
    CUR = 'M' if r[1] in MENU and not (r[1] == '武將簡介／名次' and int(r[2], 16) < 0x6A5CC) else 'G'   # the ranking (after a game over too) in play
    if a + 6 in EXTRA: zh = EXTRA[a + 6]
    if zh is None: continue
    pos, pal, n = W(a), W(a + 2), W(a + 4) + 1
    old = r[8]
    if r[1] == '接關（英文大字）':                  # CONTINU -> 續戰 in the big letters' style, centred in the 8 cells
        cs = [0xD020] * 3 + [gl('續@', big(cov('續'))), gl('戰@', big(cov('戰')))] + [0xD020] * 3
    elif r[1] == '製作人員' and zh.isascii():
        cs = strip_codes('credit', zh, n)
    elif r[1] == 'HUD':                         # のこり: 3 cells, the 4 characters squeezed in
        cs = strip_codes('nokori', zh, n, sq=0.72)
    elif zh in SPLIT:                            # a second line two rows lower (the dialog's second row)
        newline[a] = [(pos, pal, codes_of(SPLIT[zh][0])), (pos + 2, pal, codes_of(SPLIT[zh][1]))]; continue
    else:
        cs = codes_of(SHORT.get(zh, zh))
        if r[1] in CENTRE:
            sp = [i for i, ch in enumerate(old) if ch != '　']
            ctr = (pos >> 8) + sp[0] + sp[-1] + 1
            pos = ((ctr - len(cs)) & 0xFF) << 8 | (pos & 0xFF)
    newline[a] = (pos, pal, cs)
CUR = 'M'
for a, t in EXTRA.items():
    if a - 6 not in newline: newline[a - 6] = (W(a - 6), W(a - 4), codes_of(t))
CUR = 'G'
def parse(s):                                    # tokens of the message stream at s: ('L', addr, length) / ('T', word)
    out = []
    while True:
        w = W(s)
        if w & 0x8000:                           # the reader stops at a negative column byte; 0xFF00 = next page
            out.append(('T', w)); s += 2
            if w != 0xFF00: return out, s
            continue
        n = W(s + 4) + 1; out.append(('L', s, 6 + 2 * n)); s += 6 + 2 * n
def emit(toks):
    b = bytearray()
    for t in toks:
        if t[0] == 'T': b += struct.pack('>H', t[1])
        elif t[1] in newline:
            for pos, pal, cs in (newline[t[1]] if isinstance(newline[t[1]], list) else [newline[t[1]]]):
                b += struct.pack('>3H', pos, pal, len(cs) - 1) + struct.pack('>%dH' % len(cs), *cs)
        else: b += d[t[1]:t[1] + t[2]]
    return b
done = set()
TABLES = (0x56B06, 0x57A8A, 0xDAA6, 0xEC7C)
for T in TABLES:                                 # repack: messages in table order of first use, offsets rewritten
    offs = [W(T + 2 * i) for i in range(W(T) // 2)]
    starts = sorted(set(T + o for o in offs)); lo = starts[0]; hi = 0; blobs = {}
    for s in starts:
        toks, e = parse(s); hi = max(hi, e); blobs[s] = emit(toks)
        done.update(t[1] for t in toks if t[0] == 'L')
    buf = bytearray(); at = {}
    for s in starts: at[s] = lo + len(buf); buf += blobs[s]
    assert len(buf) <= hi - lo, 'table %X: %d > %d bytes' % (T, len(buf), hi - lo)
    d[lo:hi] = buf + b'\xff' * (hi - lo - len(buf))
    for i, o in enumerate(offs): putw(T + 2 * i, at[T + o] - T)
    print('table %05X: %d messages, %d / %d bytes' % (T, len(starts), len(buf), hi - lo))
# the other lines: in place, padded with blanks to the original length (other table entries may point into the same stream)
todo = sorted(a for a in newline if a not in done)
for a in todo:
    pos, pal, cs = newline[a]; n = W(a + 4) + 1
    assert len(cs) <= n, 'line %X: %d > %d characters' % (a, len(cs), n)
    sh = ((pos >> 8) - (W(a) >> 8)) & 0xFF; sh = sh - 256 if sh > 127 else sh   # centred line: leading blanks + 0/1 cell shift
    lead = max(0, min(sh // 2, n - len(cs))); pos = W(a) + ((sh - 2 * lead) << 8) if sh else pos
    newline[a] = (pos, pal, [0xD020] * lead + cs + [0xD020] * (n - len(cs) - lead))
for a in todo:
    if a in done: continue
    if W(a) == 0xFFFF:                           # a single record without position (ranking words 0x181FC): same length
        pos, pal, cs = newline[a]; assert len(cs) == W(a + 4) + 1; d[a + 6:a + 6 + 2 * len(cs)] = struct.pack('>%dH' % len(cs), *cs); done.add(a); continue
    toks, e = parse(a); b = emit(toks)
    assert len(b) <= e - a, 'message %X: %d > %d bytes' % (a, len(b), e - a)
    d[a:e] = b + b'\xff' * (e - a - len(b))
    done.update(t[1] for t in toks if t[0] == 'L')
# names (HUD names, weapons, name lists): same length, traditional glyphs
nn = 0
for r in wb['武將與道具名'].iter_rows(min_row=2, values_only=True):
    a, n, jp = int(r[2], 16), int(r[4]), r[6]
    if a in EXTRA: continue
    for i, ch in enumerate(jp):
        if ch in '?？': continue
        tc = (r[8] or jp)[i] if r[8] else ch.translate(JP2TC)
        putw(a + 2 * i, gl(tc)); nn += 1
for a in (0x68EFE, 0x69042, 0x691B0): d[a + 3] = 0xFF   # WARNING screens (0x68EF8 table #0-2): empty (V2.5)
for a in (0x5D8DC, 0x5D9B0, 0x5DA76):            # V3.13: palace scenes, the guard at the top right (type 4, x 0x160): 24 px left, inside the 320 window
    assert d[a:a + 4] == b'\x01\x60\x00\x90'; d[a:a + 2] = b'\x01\x48'
d[0x68126] = 0xFF                                # boot screen text (0x676B6 table #0x16 "TENCHI WO KURAU 2 / 921031 / JAPAN"): empty (V2.3)
open(os.path.join(OUT, 'prg_zh.bin'), 'wb').write(d)
# ---------------- 8x8 text (V2.4): data/zh/wof_zh8.xlsx ----------------
# profile pages: 16-bit records (positive code = one 8x8 cell 0xD000+code, negative = 16x16): the Chinese as 16x16 glyphs,
# padded with 8x8 blanks (0x0020); the ranking line (byte string, 0x676B6 table #58): 8-pixel glyphs (fusion-pixel 8 px)
# put over unused blank 8x8 kana cells 0xD100+k (bytes 0x80+k)
z8 = [r for r in openpyxl.load_workbook(os.path.join(P1, 'data/zh/wof_zh8.xlsx'))['8x8文字'].iter_rows(min_row=2, values_only=True)]
def bdf(path):
    g = {}; cur = None; bb = None; rows = None
    for L in open(path, encoding='utf-8', errors='ignore'):
        t = L.split()
        if not t: continue
        if t[0] == 'ENCODING': cur = int(t[1]); bb = None; rows = None
        elif t[0] == 'BBX': bb = list(map(int, t[1:5]))
        elif t[0] == 'BITMAP': rows = []
        elif t[0] == 'ENDCHAR':
            if cur is not None and bb and rows is not None: g[cur] = (bb, rows)
            rows = None
        elif rows is not None: rows.append(int(t[0], 16) << (16 - 4 * len(t[0])))
    return g
F8 = bdf(os.path.join(P1, 'data/font/fusion-pixel-8px-monospaced-zh_tw.bdf'))
def g8(ch):                                      # 8x8 pens: ink 0, shadow 7 right / below (the 8x8 kana style), 15 transparent
    (w, h, ox, oy), rows = F8[ord(ch)]
    ink = np.zeros((8, 8), bool)
    for i, r in enumerate(rows):
        y = 7 - 1 - oy - (h - 1 - i)             # baseline at row 6
        for x in range(w):
            if r >> (15 - x) & 1 and 0 <= y < 8 and 0 <= ox + x < 8: ink[y, ox + x] = True
    p = np.full((8, 8), 15, np.uint8); p[ink] = 0
    for y in range(8):
        for x in range(8):
            if not ink[y, x] and ((x and ink[y, x - 1]) or (y and ink[y - 1, x])): p[y, x] = 7
    return p
SLOTS8 = [0x26, 0x28, 0x3A, 0x4F, 0x5E, 0x5F, 0x34, 0x35]   # blank / never seen kana cells (wofref usage)
d8 = {}                                          # kana index -> 8x8 pens
def b8(ch):
    if ch.isascii(): return ord(ch)
    for k, c in d8.items():
        if c[0] == ch: return 0x80 + k
    k = SLOTS8[len(d8)]; d8[k] = (ch, g8(ch)); return 0x80 + k
rk = {r[2]: r for r in z8 if r[1].startswith('名次')}
if rk:
    # "あなたの 1COIN が / きよき 1 ぴょう…": 你的 1枚代幣 / 計為 1票 (the digits in palette 0, as the arcade's)
    t1 = (rk['0x686E6'][7] or ''); t2 = str(rk['0x686EE'][7] or ''); t4 = str(rk['0x686FC'][7] or '')
    pre, coin = t1, t2.lstrip('0123456789'); post = t4.split('0')
    segs = [(11 - len(pre), 0x1A, 2, pre), (11, 0x1A, 0, '1'), (12, 0x1A, 2, coin),
            (11 - len(post[0]), 0x1B, 2, post[0]), (11, 0x1B, 0, '1'), (12, 0x1B, 2, post[1] if len(post) > 1 else '')]
    b = bytearray()
    for i, (x, y, at, t) in enumerate(s for s in segs if s[3]):
        if i: b.append(0x2F)
        b += bytes((x, y, at)) + bytes(b8(c) for c in t)
    b.append(0xFF)
    a = 0x686E6; e = a
    while d[e] != 0xFF: e += 1
    e += 1
    assert len(b) <= e - a, 'ranking line: %d > %d bytes' % (len(b), e - a)
    d[a:e] = b + b'\xff' * (e - a - len(b))
# profile records: each page stream (0x693FC table #95-100) rebuilt with the Chinese records (no padding), 0xFF after its end
prof = [r for r in z8 if r[1].startswith('武將列傳')]
newrec = {}; prev = None
for r in prof:
    a = int(r[2], 16); x = W(a) >> 8; y = W(a) & 0xFF; n = W(a + 4) + 1; t = r[7] or ''   # the sheet gives the record start
    cont = isinstance(r[8], str) and '併入' in r[8]
    if cont and x < 30:                          # left column: one line with the line above, this record dropped
        pa, pt = prev; t0 = pt + t; slots = (30 - (W(pa) >> 8)) // 2
        newrec[pa] = (W(pa), codes_of(t0) if len(t0) <= slots else strip_codes('p%X' % pa, t0, slots, room=16 * slots - 4, left=True))
        newrec[a] = None; prev = None; continue
    pos = (W(prev[0]) & 0xFF00) | ((y + 1) & 0xFF) if cont else W(a)   # right column: own line 2 rows below, same column
    slots = 99 if x >= 30 or y in (13, 16) or '欄位' in r[1] else max(1, (30 - x) // 2)
    if slots < 99 and x + 2 * len(t) > 29: slots = min(slots, len(t)); room = (30 - x) * 8 - 8   # would touch the right labels: squeezed
    else: room = 16 * slots - 4
    newrec[a] = (pos, codes_of(t) if len(t) <= slots and (slots == 99 or x + 2 * len(t) <= 29) else strip_codes('p%X' % a, t, slots, room=room, left=True))
    prev = (a, t)
for P0 in (0x6A5C6, 0x6A640, 0x6A6C8, 0x6A74A, 0x6A7DA, 0x6A854):
    toks, e = parse(P0); b = bytearray()
    for tk in toks:
        if tk[0] == 'T': b += struct.pack('>H', tk[1]); continue
        a = tk[1]
        if a in newrec:
            if newrec[a] is None: continue
            pos, cs = newrec[a]; b += struct.pack('>3H', pos, W(a + 2), len(cs) - 1) + struct.pack('>%dH' % len(cs), *cs)
        else:
            n = W(a + 4) + 1; cs0 = [W(a + 6 + 2 * i) for i in range(n)]
            if P0 != 0x6A5C6 and all(0x20 <= c < 0x80 for c in cs0):   # height / age: 16-pixel digits (V2.5), centred on the Chinese
                t = ''.join(chr(c) for c in cs0); sl = max(1, (len(t) * 9 + 8) // 16)
                cs = strip_codes('n%X' % a, t, sl, room=16 * sl - 2, left=True)
                b += struct.pack('>3H', W(a), W(a + 2), len(cs) - 1) + struct.pack('>%dH' % len(cs), *cs)
            else: b += d[a:a + tk[2]]
    assert len(b) <= e - P0, 'profile page %X' % P0
    d[P0:e] = b + b'\xff' * (e - P0 - len(b))
open(os.path.join(OUT, 'prg_zh.bin'), 'wb').write(d)
# V3.11: OUT/s1_game.txt: half cells k (code - 0xD000; 0x1000+ = Chinese glyph cells) needed in play
W0 = lambda a: d0[a] << 8 | d0[a + 1]
Jr, Kp = set(), set()                            # codes of the replaced Japanese lines / of the lines kept in Japanese
for r in rows:
    a = int(r[2], 16) - 6; n = W0(a + 4) + 1
    for i in range(n):
        c = W0(a + 6 + 2 * i); (Jr if r[9] else Kp).update({c, c + 1, c + 0x10, c + 0x11})
        if r[8] and len(r[8]) == n:                  # punctuation, digits, letters: the game's own strings use them too (HURRY UP!)
            o = ord(r[8][i])
            if not (0x3040 <= o <= 0x30FF or 0x4E00 <= o <= 0x9FFF or o == 0xFF0A): Kp.update({c, c + 1, c + 0x10, c + 0x11})   # V3.12: ＊ = a hidden one (repository sheet)
for r in wb['武將與道具名'].iter_rows(min_row=2, values_only=True):
    a, n, jp = int(r[2], 16), int(r[4]), r[6]
    if a in EXTRA: continue
    for i in range(n):
        c = W0(a + 2 * i)
        if i < len(jp) and jp[i] in '?？': Kp.update({c, c + 1, c + 0x10, c + 0x11})   # kept (not replaced above)
        else: Jr.update({c, c + 1, c + 0x10, c + 0x11})
S1u = np.load(os.path.join(P1, 'data/use/S1.npy'))[:13].any(0)
game = {c - 0xD000 for c in range(0xD000, 0xE000) if (S1u[c] and not (c in Jr and c not in Kp)) or c in Kp or c < 0xD200}
for key in usedG:
    j = order.index(key); c = 0xE000 + (j // 8) * 0x20 + (j % 8) * 2
    game.update({c - 0xD000, c + 1 - 0xD000, c + 0x10 - 0xD000, c + 0x11 - 0xD000})
open(os.path.join(OUT, 's1_game.txt'), 'w').write(''.join('%04X\n' % k for k in sorted(game) if 0 <= k < 0x2000))
print('in play: %d half cells (%d glyphs)' % (len(game), len(usedG)))
g8b = bytearray()
for k, (ch, p) in d8.items():
    g8b += struct.pack('>H', 0xD100 + k) + bytes((int(p[y, 2 * i]) << 4) | int(p[y, 2 * i + 1]) for y in range(8) for i in range(4))
open(os.path.join(OUT, 'zh8.d'), 'wb').write(bytes(g8b))
print('zh8: ranking %d 8-px glyphs, %d profile records' % (len(d8), len(prof)))

# ---------------- glyph data ----------------
assert len(order) <= 1024, 'too many glyphs: %d' % len(order)
s1 = bytearray(b'\xff' * (0x1000 * 32))
for j, k in enumerate(order):
    p = glyphs[k]; c = (j // 8) * 0x20 + (j % 8) * 2
    for q, (dy, dx) in enumerate(((0, 0), (0, 8), (8, 0), (8, 8))):
        code = c + (0, 1, 0x10, 0x11)[q]
        for y in range(8):
            row = p[dy + y, dx:dx + 8]
            s1[code * 32 + y * 4: code * 32 + y * 4 + 4] = bytes((int(row[2 * i]) << 4) | int(row[2 * i + 1]) for i in range(4))
open(os.path.join(OUT, 'zh.s1'), 'wb').write(s1)
print('zh: %d lines, %d name glyph cells, %d glyphs (%d codes of 4096)' % (len(newline), nn, len(order), len(order) * 4))
# preview sheet
sh = np.full(((len(order) + 31) // 32 * 17, 32 * 17), 15, np.uint8)
for j, k in enumerate(order): sh[(j // 32) * 17:(j // 32) * 17 + 16, (j % 32) * 17:(j % 32) * 17 + 16] = glyphs[k]
PAL = {15: (40, 60, 90), 0: (255, 255, 255), 7: (17, 17, 17), 8: (238, 238, 238), 9: (204, 204, 204), 10: (170, 170, 170), 11: (136, 136, 136)}
img = np.array([[PAL.get(int(v), (60 + 25 * int(v), 120, 220)) for v in r] for r in sh], np.uint8)
Image.fromarray(img).resize((img.shape[1] * 2, img.shape[0] * 2), Image.NEAREST).save(os.path.join(OUT, 'zh_glyphs.png'))

