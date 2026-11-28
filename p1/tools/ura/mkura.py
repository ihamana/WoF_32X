#!/usr/bin/env python3
"""URA mode (Saturn "BLUE FLAME") build step.
usage: mkura.py prg PRG_IN PRG_OUT [PRG2_OUT]   patch the arcade program: hook jsr's + data (PRG2_OUT: + code at 0x100000, for wofref)
       mkura.py gen GEN_DIR                      translate the hook code into GEN_DIR/ura.c (x_ura) and patch the hook sites (idempotent)
The hooks: SITES = (site pc, bytes replaced, hook symbol).  Each site becomes 'jsr hook.l' (+ nops); the hook returns
to site + bytes.  Sites must not be branch targets inside the replaced bytes, and not in the hot region."""
import sys, os, re, subprocess, struct, json
H = os.path.dirname(os.path.abspath(__file__))
T = os.environ.get('TMPU', '/tmp/ura_build'); os.makedirs(T, exist_ok=True)
SITES = [
    (0xACF6, 8, 'ura_flame'),       # title flame (blue)
    (0xAC1A, 6, 'ura_ttl'),         # V3.12: title, the blue flame from the first frame (CPS Changer 0xADD8)
    (0x75B2, 10, 'ura_pal'),        # V3.12: object palette 1 (fire) blue (CPS Changer 0x7710)
    (0x17BE, 8, 'stun'),            # stun build-up halved
    (0x9C48, 6, 'at_c'),            # air throw: the thrower in the air
    (0x9C5C, 8, 'at_s'),            #   sub-state 0x12
    (0x1CA46, 8, 'c2_top'),         # Zhao Yun
    (0x1CBA8, 6, 'c2_std'),
    (0x1CBB4, 6, 'c2_dbs'),
    (0x1CCD6, 6, 'c2_db0'),
    (0x1CF8C, 8, 'c2_0a1'),
    (0x1CFC2, 6, 'c2_0a2'),
    (0x1D1C0, 6, 'c2_grb'),
    (0x1CB58, 8, 'c2_d200'),
    (0x1D146, 8, 'c2_d204'),
    (0x1D34C, 12, 'c2_pul'),
    (0x1D3A2, 6, 'c2_tw'),
    (0x1D424, 8, 'c2_tl'),
    (0x1DE12, 8, 'c4_top'),         # Wei Yan
    (0x1DEC2, 8, 'c4_std'),
    (0x1E002, 10, 'c4_dj'),
    (0x1E352, 6, 'c4_0ae'),
    (0x1E36C, 8, 'c4_0a0'),
    (0x1E390, 10, 'c4_0ab'),
    (0x1E39C, 6, 'c4_0a1'),
    (0x1E3E8, 8, 'c4_0an'),
    (0x1DE72, 8, 'c4_d200'),
    (0x1E562, 8, 'c4_d204'),
    (0x1E5DE, 6, 'c4_grb'),
    (0x1E840, 6, 'c4_t1'),
    (0x1E8DA, 8, 'c4_tl'),
    (0x1E2D4, 6, 'c4_0c'),
    (0x1ADB0, 6, 'c0_top'),         # Guan Yu
    (0x1AE70, 6, 'c0_std'),
    (0x1AEEE, 6, 'c0_dj'),
    (0x1AE18, 8, 'c0_d200'),
    (0x1B556, 8, 'c0_d204'),
    (0x1B336, 6, 'c0_0a0'),
    (0x1B34E, 6, 'c0_0a0b'),
    (0x1B372, 8, 'c0_0a1'),
    (0x1B3B0, 6, 'c0_0an'),
    (0x1B290, 6, 'c0_0c'),
    (0x1B5DA, 6, 'c0_grb'),
    (0x1B76C, 18, 'c0_ta1'),
    (0x1B7A4, 18, 'c0_ta2'),
    (0x1B94C, 6, 'c0_s6a'),
    (0x1B9DA, 6, 'c0_s6b'),
    (0x1D4A2, 8, 'c3_top'),         # Huang Zhong
    (0x1D554, 8, 'c3_std'),
    (0x1D6F0, 6, 'c3_db0'),
    (0x1D730, 6, 'c3_db1'),
    (0x1D88E, 6, 'c3_0c'),
    (0x1D974, 8, 'c3_0a'),
    (0x1D504, 8, 'c3_d200'),
    (0x1DA96, 8, 'c3_d204'),
    (0x1DB12, 6, 'c3_g1'),
    (0x1DBEA, 6, 'c3_g2'),
    (0x1DC74, 8, 'c3_s2a'),
    (0x1DD04, 8, 'c3_tl'),
    (0x1BD10, 6, 'c1_cmd'),         # Zhang Fei
    (0x1BF36, 6, 'c1_ja'),
    (0x1BFE2, 6, 'c1_dji'),
    (0x1BFFA, 8, 'c1_djt'),
    (0x1C006, 6, 'c1_djc'),
    (0x1C516, 6, 'c1_apx'),
    (0x1C59A, 6, 'c1_lnd'),
    (0x1C1CC, 8, 'c1_d204'),
    (0x1BDD8, 6, 'c1_dmg'),         # V3.12: CPS Changer 0x20346
    (0x7FFA, 10, 'atk_a'),          # hit table: the Saturn's entries 0xC10-0xC50
    (0x8AD4, 10, 'atk_c'),
    (0x896A, 10, 'atk_b'),
    (0x114FE, 8, 'dmo'),            # attract demo: the Saturn URA recordings
]
# addresses the hooks return or jump to (besides site + bytes): they must be dispatch entries of their region
ENTRIES = [0x75F0, 0xACF2, 0x1CAD4, 0x1CADE, 0x1CC22, 0x1CBB4, 0x1CCE0, 0x1CFD0, 0x1D1FE, 0x1CB64, 0x1CE4C,
           0x1DFDA, 0x1DED2, 0x1E362, 0x1E3AA, 0x1DE7E, 0x1E56E, 0x1E61C, 0x1E322, 0x1E13A, 0x5E68,
           0x1AED0, 0x1AE7C, 0x1AE24, 0x1B3D6, 0x1B61C, 0x616C,
           0x1D5FC, 0x1D584, 0x1D510, 0x1DAA2, 0x1DB38, 0x1DC1A, 0x2698, 0x2478,
           0x1BD42, 0x1C014, 0x1C1D8]
# URA animations: (label, arcade normal animation, Saturn file, Saturn URA animation, Saturn normal animation)
# the URA one = a "blue flame" copy of the normal one (Saturn timing; the arcade frames for now) + the normal one
ANIMS = [  # (label, Saturn file, URA animation, [(Saturn normal animation, its arcade address), ...])
    ('anim_c2', 'PL2.SPR', 47, [(12, 0x72D40)]),
    ('anim_c0', 'PL0.SPR', 52, [(23, 0x70ACC), (28, 0x70BA0)]),
    ('anim_c0b', 'PL0.SPR', 51, [(13, 0x709BE)]),
    ('anim_c4b', 'PL4.SPR', 52, [(16, 0x7D73E)]),
    ('anim_c3', 'PL3.SPR', 47, [(13, 0x78E62), (18, 0x78D0A), (19, 0x78D54)]),
    ('anim_c3b', 'PL3.SPR', 46, [(9, 0x78F58)]),
    # Zhang Fei: the enhanced butterfly's first throw (idx 25, loops on its last entry: never reached, step 4 sets 22)
    ('anim_c1', 'PL1.SPR', 25, [(22, 0x75BF2), (18, 0x75B7C)]),
    ('anim_c1j', 'PL1.SPR', 54, [(11, 0x75DEA)]),
]
SSFS = os.environ.get('SSFS', '')           # the Saturn disc's files (only to regenerate meta/ura)
META = os.path.join(H, '..', '..', '..', 'meta', 'ura')   # the Saturn-derived data, kept in the repository
ROMDIR = os.environ.get('ROMDIR', os.path.join(H, '..', '..', '..', 'work', 'rom'))
X68 = os.path.join(H, '..', '..', '..', 'x68')

def ss_anim(d, idx):
    """[(frame, flags, param, time)], offset of the loop target (file offset) or None"""
    W = lambda o: struct.unpack('>H', d[o:o + 2])[0]
    o = 6 + W(6 + 2 * idx); out = []
    while True:
        e = [W(o + 2 * i) for i in range(4)]; out.append(e); o += 8
        if e[3] & 0x8000:
            rel = struct.unpack('>h', d[o:o + 2])[0]
            return out, o + rel
def ss_start(d, idx):
    W = lambda o: struct.unpack('>H', d[o:o + 2])[0]
    return 6 + W(6 + 2 * idx)
def ar_anim(p, a):
    out = []
    while True:
        e = (struct.unpack('>I', p[a:a + 4])[0],) + struct.unpack('>HHH', p[a + 4:a + 10]); out.append(e); a += 10
        if e[3] & 0x8000: return out, struct.unpack('>I', p[a:a + 4])[0]
FRAMES0 = 0x1F2400                      # V3.3: Saturn frames rebuilt for the arcade (ssframes.py), after the demos
def make_anims():
    """V3.12: the CPS Changer's own URA animations (tools/ura/chanim.py output, all frames are wofj's) when present"""
    global FRAMEBLOB
    if os.path.exists(H + '/anims_ch.inc'):
        open(H + '/anims.inc', 'w').write(open(H + '/anims_ch.inc').read())
        FRAMEBLOB = open(H + '/chframes.bin', 'rb').read() if os.path.exists(H + '/chframes.bin') else b''
        tf = 'build/ura_tiles.txt'
        if not os.path.exists(tf) or open(tf).read() != '':
            open(tf, 'w').write('')
            if os.path.exists('build/ssf.img18'): os.remove('build/ssf.img18')
        print('ura animations: CPS Changer (anims_ch.inc), %d bytes of frames' % len(FRAMEBLOB))
        return
    make_anims_ss()
def make_anims_ss():
    """URA animations in the arcade format: the Saturn's timing/flags and its frames, resolved to arcade frames
    (equal arcade frames, or rebuilt ones in the 0x1F2400 blob); its own art (cell grids) -> the nearest resolved frame"""
    global FRAMEBLOB
    if not (SSFS and os.path.isdir(SSFS)):          # no Saturn files: the data made from them (meta/ura, anims.inc)
        FRAMEBLOB = open(os.path.join(META, 'frames.bin'), 'rb').read()
        tl = open(os.path.join(META, 'ura_tiles.txt')).read()
        tf = 'build/ura_tiles.txt'
        if not os.path.exists(tf) or open(tf).read() != tl:
            open(tf, 'w').write(tl)
            if os.path.exists('build/ssf.img18'): os.remove('build/ssf.img18')
        return
    import ssframes
    p = open(os.path.join(ROMDIR, 'prg.bin'), 'rb').read(); o = []
    F = ssframes.Frames(FRAMES0)
    for lab, f, iu, normals in ANIMS:
        c = int(f[2]); d = open(SSFS + '/' + f, 'rb').read()
        su, tgt = ssframes.ent(d, iu); jm = {}
        for inn, aa in normals:
            sn, tn = ssframes.ent(d, inn); ar, ja = ar_anim(p, aa)
            assert len(sn) == len(ar) and all(list(e[1:]) == list(x[1:]) for e, x in zip(sn, ar)), (lab, inn)
            jm[tn] = ja
        fr = [F.resolve(c, d, e[0]) for e in su]
        for k in range(len(fr)):                       # unresolved: the previous resolved frame (else the next)
            if fr[k] is None: fr[k] = next((fr[j] for j in list(range(k - 1, -1, -1)) + list(range(k + 1, len(fr))) if fr[j]), 0)
        assert all(fr), lab
        selfloop = tgt not in jm
        o.append('%s:' % lab)
        for k, e in enumerate(su):
            o.append('        .long 0x%X\n        .word 0x%X, 0x%X, 0x%X' % (fr[k], e[1], e[2], e[3]))
        o.append('        .long %s' % ('%s+%d' % (lab, 10 * (len(su) - 1)) if selfloop else '0x%X' % jm[tgt]))
    open(H + '/anims.inc', 'w').write('| generated by mkura.py (URA animations)\n' + '\n'.join(o) + '\n')
    FRAMEBLOB = bytes(F.blob)
    os.makedirs(META, exist_ok=True); open(os.path.join(META, 'frames.bin'), 'wb').write(FRAMEBLOB)
    # V3.4: tiles of the Saturn's own cell grids (matched to arcade tiles by pixels) -> the character banks (mkgfx_ssf)
    tl = ''.join('%d %X\n' % (c, v) for (c, k), v in sorted(F.cellcode.items()))
    open(os.path.join(META, 'ura_tiles.txt'), 'w').write(tl)
    tf = 'build/ura_tiles.txt'
    if not os.path.exists(tf) or open(tf).read() != tl:
        open(tf, 'w').write(tl)
        if os.path.exists('build/ssf.img18'): os.remove('build/ssf.img18')
    print('ura frames: %s, %d bytes rebuilt' % (dict(F.stats), len(F.blob)))

def build():
    make_anims()
    env = dict(os.environ)
    subprocess.check_call(['m68k-elf-as', '-m68000', '--register-prefix-optional', '-I', H, '-o', T + '/ura.o', H + '/ura.s'], env=env)
    subprocess.check_call(['m68k-elf-ld', '-T', H + '/ura.ld', '-o', T + '/ura.elf', T + '/ura.o'], env=env)
    subprocess.check_call(['m68k-elf-objcopy', '-O', 'binary', '-j', '.utext', T + '/ura.elf', T + '/code.bin'], env=env)
    subprocess.check_call(['m68k-elf-objcopy', '-O', 'binary', '-j', '.udata', T + '/ura.elf', T + '/data.bin'], env=env)
    sym = {}
    for l in subprocess.check_output(['m68k-elf-nm', T + '/ura.elf'], env=env, text=True).splitlines():
        a, t, n = l.split(); sym[n] = int(a, 16)
    return open(T + '/code.bin', 'rb').read(), open(T + '/data.bin', 'rb').read(), sym

CODE0, DATA0 = 0x100000, 0xE7900
DATA_END = 0xE7F00                     # zeros (free) up to here: the table at 0xE7F02 follows

DEMO0 = 0x1F0000                        # V3.1: the Saturn URA demos (AREAnS.DAT) in the arcade format, 0x900 each
def demo_data():
    if not (SSFS and os.path.isdir(SSFS)): return open(os.path.join(META, 'demos.bin'), 'rb').read()
    out = bytearray()
    for n in range(4):
        d = open('%s/AREA%dS.DAT' % (SSFS, n + 1), 'rb').read()
        e = b''.join(struct.pack('>H', struct.unpack('<H', d[2 * i:2 * i + 2])[0]) for i in range(4)) + d[8:13]
        for k in range((len(d) - 13) // 3): e += d[13 + 3 * k:16 + 3 * k] + b'\xed'
        assert len(e) <= 0x900
        out += e + b'\x00' * (0x900 - len(e))
    os.makedirs(META, exist_ok=True); open(os.path.join(META, 'demos.bin'), 'wb').write(out)
    return bytes(out)

def page1f():
    """arcade 0x1F0000: the URA demos (0x2400), then the rebuilt Saturn frames"""
    dm = demo_data(); assert len(dm) <= FRAMES0 - DEMO0
    b = dm + bytes(FRAMES0 - DEMO0 - len(dm)) + FRAMEBLOB
    assert len(b) <= 0x3800, 'page 0x1F data %d' % len(b)
    return b

def patch_prg(pin, pout, p2out=None):
    code, data, sym = build()
    p = bytearray(open(pin, 'rb').read())
    assert DATA0 + len(data) <= DATA_END, 'URA data too big %d' % len(data)
    assert all(b == 0 for b in p[DATA0:DATA0 + len(data)]) or p[DATA0:DATA0 + len(data)] == data, 'URA data area not free'
    p[DATA0:DATA0 + len(data)] = data
    for site, n, s in SITES:
        a = sym[s]
        p[site:site + n] = bytes([0x4E, 0xB9]) + struct.pack('>I', a) + b'\x4e\x71' * ((n - 6) // 2)
    open(pout, 'wb').write(p)
    if p2out:
        q = bytearray(p) + bytearray(0x100000)
        q[CODE0:CODE0 + len(code)] = code
        dm = page1f(); q[DEMO0:DEMO0 + len(dm)] = dm
        open(p2out, 'wb').write(q)
    open(os.path.dirname(pout) + '/demo.bin', 'wb').write(page1f())   # cart 0x5000 (mkrom; V3.24, was 0x4800), arcade page 0x1F on the 32X
    print('ura: %d code bytes, %d data bytes, %d sites' % (len(code), len(data), len(SITES)))

def add_entry(gdir, a):
    """make 68000 address a a dispatch entry of the region function holding it (label + switch case)"""
    tr = '{ /* %06X ' % a
    fn = [g for g in os.listdir(gdir) if g.endswith('.c') and g != 'ura.c' and tr in open(gdir + '/' + g).read()]
    assert len(fn) == 1, (hex(a), fn)
    assert fn[0] != 'hot.c', 'entry in the hot region %x' % a
    g = gdir + '/' + fn[0]; s = open(g).read()
    lab = 'L_%06X:' % a
    k = s.index(tr)
    if lab not in s:
        k0 = s.rindex('\n', 0, k) + 1; s = s[:k0] + lab + '\n' + s[k0:]; k = s.index(tr)
    d = s.index('dispatch:', k); sw = s.index('switch (pc & 0xFFFFFF) {', d) + len('switch (pc & 0xFFFFFF) {')
    case = 'case 0x%X: first = 0; goto L_%06X;' % (a, a)
    end = s.index('\n    }', sw)
    if case not in s[sw:end]: s = s[:sw] + '\n    ' + case + s[sw:]
    open(g, 'w').write(s)

def translate(gdir):
    code, data, sym = build()
    sys.path.insert(0, X68); import m68k
    img = m68k.Image(code, CODE0)
    cj = {}; pc = CODE0
    while pc < CODE0 + len(code):
        n, t = img.dasm(pc); cj[str(pc)] = [n, t]; pc += n
    json.dump({'code': cj}, open(T + '/code.json', 'w'))
    prg = bytearray(CODE0 + len(code) + 16); prg[CODE0:CODE0 + len(code)] = code
    open(T + '/prg.bin', 'wb').write(prg)
    open(T + '/empty.txt', 'w').close()
    gl = subprocess.check_output(['m68k-elf-nm', '-g', T + '/ura.elf'], text=True).split('\n')
    gl = [int(l.split()[0], 16) for l in gl if l.strip()]
    open(T + '/disp.txt', 'w').write(''.join('%X\n' % a for a in gl if CODE0 <= a < CODE0 + len(code)))
    env = dict(os.environ, EXECPCS=T + '/empty.txt', DISPLIST=T + '/disp.txt', EXTRASEEDS=T + '/empty.txt')
    env.pop('DISPALL', None)
    env.pop('SPLIT', None)
    subprocess.check_call([sys.executable, X68 + '/x68w.py', T + '/code.json', T + '/prg.bin', T + '/prog.c'], env=env,
                          stderr=open(T + '/x68w.log', 'w'))
    s = open(T + '/prog.c').read()
    s = s.replace('#define IDLE_RET return\n', '#define IDLE_RET return 0xFFFFFFFF\n')
    s = s.replace('void cpu_run(void)\n{\n    u32 pc = C.pc;\n    if (C.irq && (C.irq > ((sr_get() >> 8) & 7))) { pc = exc(24 + C.irq, pc); C.irq = 0; }\n    goto dispatch;\n',
                  '/* URA mode hooks (tools/ura/mkura.py from ura.s); in the character banks (slot 5, 0x2F0000) */\n__attribute__((section(".uratext"))) u32 x_ura(u32 pc)\n{\n    int first = 1;\n    goto dispatch;\n')
    s = re.sub(r'(case 0x[0-9A-F]+: )goto', r'\1first = 0; goto', s)
    s = s.replace('    }\nbad:\n    cpu_bad(pc);\n    C.pc = pc;\n}\n', '    }\n    return first ? 0xFFFFFFFEu : pc;\nbad:\n    return 0xFFFFFFFEu;\n}\n')
    s = s.replace('goto bad;', 'return 0xFFFFFFFEu;')
    assert 'u32 x_ura(u32 pc)' in s and 'return first ?' in s, 'x68w output not as expected'
    defined = set(re.findall(r'^L_([0-9A-F]{6}):', s, re.M))
    s = re.sub(r'goto L_([0-9A-F]{6});', lambda m: m.group(0) if m.group(1) in defined else '{ pc = 0x%X; return pc; }' % int(m.group(1), 16), s)
    open(gdir + '/ura.c', 'w').write(s)
    # x_extra falls back to x_ura
    f = gdir + '/p16.c'; x = open(f).read()
    if 'x_ura(pc)' not in x:
        x = x.replace('#include "rt.h"\n', '#include "rt.h"\nu32 x_ura(u32 pc);\n', 1)
        x = x.replace('    return first ? 0xFFFFFFFEu : pc;\n}', '    return first ? (RB(0xFF2F00) ? x_ura(pc) : 0xFFFFFFFEu) : pc;\n}')
        assert 'x_ura(pc) : 0xFFFFFFFEu' in x
        open(f, 'w').write(x)
    # hook sites: the hook runs only in URA mode (0xFF2F00, set by the SH-2 in play); otherwise the original code
    # (kept as it is) runs, so x_ura (placed in the character banks) is never needed outside the game
    for site, n, sname in SITES:
        h = sym[sname]; ret = site + n
        tag = '{ /* %06X ' % site
        fn = [g for g in os.listdir(gdir) if g.endswith('.c') and g != 'ura.c' and tag in open(gdir + '/' + g).read()]
        assert len(fn) == 1, (hex(site), fn)
        assert fn[0] != 'hot.c', 'hook in the hot region %x' % site
        g = gdir + '/' + fn[0]; s = open(g).read()
        if sname == 'ura_flame':      # title flame: native (the title is not in a character bank); 0xFF2F01 = the option
            newb = '  { /* URA %s */ if (RB(0xFF2F01)) { C.a[3] = 0x%X; C.a[3] += (u32)(s32)(s16)RW(C.a[3] + (u32)(s32)(s16)C.d[6]); goto L_%06X; } }' % (sname, sym['flame_b'], ret)
        else:
            newb = '  { /* URA %s */ if (RB(0xFF2F00)) { C.a[7] -= 4; WL(C.a[7], 0x%X); NEST(x_ura, 0x%X, 0x%X, L_%06X) } }' % (sname, ret, h, ret, ret)
        if newb not in s:
            assert '/* URA %s */' % sname not in s, 'stale hook %s: restore the generated code first' % sname
            i = s.index(tag); i0 = s.rindex('\n', 0, i) + 1
            s = s[:i0] + newb + '\n' + s[i0:]
        if 'u32 x_ura(u32 pc);' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 x_ura(u32 pc);\n', 1)
        open(g, 'w').write(s)
        add_entry(gdir, ret)
    for e in ENTRIES: add_entry(gdir, e)
    print('ura: x_ura %d insns, %d sites' % (len(cj), len(SITES)))

if __name__ == '__main__':
    if sys.argv[1] == 'prg': patch_prg(*sys.argv[2:])
    elif sys.argv[1] == 'gen': translate(sys.argv[2])
