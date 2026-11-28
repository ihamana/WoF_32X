#!/usr/bin/env python3
"""Speed patches for the translated program (idempotent).  usage: perf_p1.py gen_dir
  Native replacements of hot 68000 loops: each runs the whole loop with direct memory pointers (SPANR/SPANW)
  when the data is plain memory, and falls back to the translated instructions otherwise.  Registers, memory
  and the flags the following code can see end exactly as after the original loop (checked on the host
  against the reference emulator: host/build_p1.sh + /tmp/xc.sh).
  - 0x533EC / 0x53432: palette fade (adds 3 deltas per colour; packs the 3 colour nibbles into a CPS colour)
  - 0x582: IRQ task timers (16 tasks, 0x20 bytes each)
  - 0x866: a task's sleep (trap #3) through the scheduler to the next ready task's return
  - 0x712: task scheduler scan (first task with state >= 4, or the idle point)
  - movem.w/.l registers -> memory (sprite table entries): one SPANW check for the whole block"""
import sys, glob, re
d = sys.argv[1]
MARK = '/* PERF '

# loop natives: (label pc, dbra pc, C code).  The code ends with EXIT, replaced by what followed the dbra line.
NAT = {
    0x533EC: (0x533F8, '''{ u32 k = (u16)C.d[0] + 1, a1 = C.a[1], a2 = C.a[2]; u8 *w = SPANW(a1, k * 6); const u8 *r = SPANR(a2, k * 6);
    if (w && r) { u32 v = 0; for (u32 i = 0; i < k * 6; i += 2) { v = MVR(r + i); MVW(w + i, MVR(w + i) + v); }
      C.a[1] = a1 + k * 6; C.a[2] = a2 + k * 6; C.d[1] = (C.d[1] & ~0xFFFF) | v; C.d[0] |= 0xFFFF; EXIT } }'''),
    0x53432: (0x53454, '''{ u32 k = (u16)C.d[0] + 1, a1 = C.a[1], a3 = C.a[3]; const u8 *r = SPANR(a1, k * 6); u8 *w = SPANW(a3, k * 2);
    if (w && r) { u32 v = 0, t = 0; for (u32 i = 0; i < k; i++, r += 6) { t = (MVR(r + 4) & 0xF00) >> 8; v = 0xF000 | (MVR(r) & 0xF00) | ((MVR(r + 2) & 0xF00) >> 4) | t; MVW(w + 2 * i, v); }
      C.a[1] = a1 + k * 6; C.a[3] = a3 + k * 2; C.d[1] = (C.d[1] & ~0xFFFF) | v; C.d[2] = (C.d[2] & ~0xFFFF) | t; C.d[0] |= 0xFFFF; EXIT } }'''),
    0x712: (0x742, '''{ u32 a0 = C.a[0], d0 = (u16)C.d[0]; u8 *t = SPANW(a0, (d0 + 1) * 32);
    if (t) { for (;;) { u32 f = (RB(0xFF6390) & 1) && (RB(0xFF6384) & 0x40);
        if (!f && RB(0xFF5800)) { C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | d0; sr_set(0x2600); goto L_000708; }
        u32 b = t[0]; C.d[1] = (C.d[1] & ~0xFF) | b;
        if (b >= 4) { C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | d0; sr_set(0x2600); C.z = !f; return 0x786; }
        a0 += 32; t += 32; if (!d0) { d0 = 0xFFFF; break; } d0--; }
      C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | d0; sr_set(0x2000); EXIT } }'''),
    0x582: (0x59E, '''{ u32 k = (u16)C.d[0] + 1, a0 = C.a[0]; u8 *w = SPANW(a0, k * 32);
    if (w) { u32 z = 0; for (u32 i = 0; i < k; i++, w += 32) { z = (w[0] == 1); if (z) { w[1]--; z = !w[1]; if (z) w[0] = 4; } }
      C.z = z; C.a[0] = a0 + k * 32; C.d[0] |= 0xFFFF; EXIT } }'''),
}


# 0x866 (a task sleeps: movem save, trap #3) through the scheduler to the next ready task, natively; every exit
# returns a pc at which the translated code continues with exactly the same machine state
YIELD = """static u32 nat_yield(u32 kind)   /* PERF yield: kind 3 = trap #3 at 0x866 (sleep D0 frames), 4 = trap #4 at 0x89A (next frame) */
{
    u32 usp = C.a[7] - 60, tsk = RL(0xFF5806), ssp = C.ssp, i;
    u8 *u = SPANW(usp, 60), *t = SPANW(tsk, 12), *ss = SPANW(ssp - 6, 6);
    if (!u || !t || !ss) return 0;
    for (i = 0; i < 8; i++) { MVW(u + 4 * i, C.d[i] >> 16); MVW(u + 4 * i + 2, C.d[i]); }
    for (i = 0; i < 7; i++) { MVW(u + 32 + 4 * i, C.a[i] >> 16); MVW(u + 34 + 4 * i, C.a[i]); }
    u32 old = sr_get();                                   /* trap #3 */
    C.usp = usp; C.s = 1; C.a[7] = ssp;
    u32 ret = kind == 3 ? 0x86C : 0x8A0;
    MVW(ss, old); MVW(ss + 2, 0); MVW(ss + 4, ret);
    if (kind == 3) {                                      /* 0x872 */
        u32 d1 = (C.d[0] & 0xFF) ? 0x100 : 0x1000, d0 = (C.d[0] | d1) & 0xFFFF;
        C.n = (C.d[0] >> 7) & 1; C.z = !(C.d[0] & 0xFF); C.v = 0; C.c = 0;
        MVW(t, d0); C.d[1] = (C.d[1] & ~0xFFFF) | d1; C.d[0] = (C.d[0] & ~0xFFFF) | d0;
    } else { t[0] = 4; C.n = 0; C.z = 0; C.v = 0; C.c = 0; }   /* 0x8A6 */
    MVW(t + 8, usp >> 16); MVW(t + 10, usp); MVW(t + 2, old); MVW(t + 4, 0); MVW(t + 6, ret);
    C.a[0] = tsk; C.a[1] = usp;
    u32 sp = RL(0xFF5802);                                /* 0x7AE */
    C.a[0] = RL(sp); C.d[0] = (C.d[0] & ~0xFFFF) | RW(sp + 4); u32 pc = RL(sp + 6); C.a[7] = sp + 10;
    if (pc != 0x73A) return pc;
    u32 a0 = C.a[0], dd = (u16)C.d[0];
    for (;;) {
        sr_set(0x2000); a0 += 32;                          /* 0x73A .. 0x742 */
        if (!dd) { C.a[0] = a0; C.d[0] |= 0xFFFF; if (!C.ran) { C.pc = 0x746; return 0xFFFFFFFF; } return 0x746; }
        dd--;
        u8 *e = SPANW(a0, 32);
        if (!e) { C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | dd; return 0x712; }
        sr_set(0x2600);                                    /* 0x712 */
        u32 f = (RB(0xFF6390) & 1) && (RB(0xFF6384) & 0x40);
        if (!f && RB(0xFF5800)) { C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | dd; return 0x708; }
        u32 b = e[0]; C.d[1] = (C.d[1] & ~0xFF) | b;
        if (b < 4) continue;
        C.a[0] = a0; C.d[0] = (C.d[0] & ~0xFFFF) | dd; C.z = !f;
        if (b != 4 && b != 8) return 0x786;
        u32 sp2 = C.a[7] - 16; u8 *s2 = SPANW(sp2, 16);
        if (!s2) return 0x786;
        /* 0x786 */
        if (b != 0x10 && !(RL(a0 + 4) == 0x8A0 && RL(RL(a0 + 8) + 60) == 0xD00A && RW(0xFF6338) == RW(0xFF6336))) C.ran = 1;
        MVW(s2 + 12, 0); MVW(s2 + 14, 0x73A); MVW(s2 + 10, dd); MVW(s2 + 6, a0 >> 16); MVW(s2 + 8, a0);
        WL(0xFF5802, sp2 + 6); WL(0xFF5806, a0);
        C.d[1] = (C.d[1] & ~0xFFFF) | b;
        if (b == 4) e[0] = 8;                              /* 0x7B8 */
        u32 rpc = (e[4] << 24) | (e[5] << 16) | (e[6] << 8) | e[7], rsr = (e[2] << 8) | e[3];
        MVW(s2 + 2, rpc >> 16); MVW(s2 + 4, rpc); MVW(s2, rsr);
        u32 nu = (e[8] << 24) | (e[9] << 16) | (e[10] << 8) | e[11];
        C.a[1] = nu; C.usp = nu; C.a[7] = sp2;
        C.a[7] = sp2 + 6; sr_set(rsr);                     /* rte */
        if ((rpc != 0x86C && rpc != 0x8A0) || C.s) return rpc;
        const u8 *r = SPANR(C.a[7], 64);                   /* 0x86C / 0x8A0 movem.l (A7)+, then rts */
        if (!r) return rpc;
        for (i = 0; i < 8; i++) C.d[i] = (MVR(r + 4 * i) << 16) | MVR(r + 4 * i + 2);
        for (i = 0; i < 7; i++) C.a[i] = (MVR(r + 32 + 4 * i) << 16) | MVR(r + 34 + 4 * i);
        pc = (MVR(r + 60) << 16) | MVR(r + 62); C.a[7] += 64;
        return pc;
    }
}
"""

def exit_of(lines, j):
    """what the translated code does after the dbra at line j falls through"""
    nxt = lines[j + 1].strip()
    if nxt.startswith('return ') or nxt.startswith('pc = '): return nxt
    m = re.match(r'(L_[0-9A-F]{6}):', nxt)
    if m: return 'goto %s;' % m.group(1)
    m = re.search(r'/\* ([0-9A-F]{6}) ', nxt)
    if m: return 'goto L_%s;' % m.group(1)
    raise SystemExit('perf_p1: no exit after line %d: %s' % (j, nxt[:80]))

MV = re.compile(r'u32 ea = ([^;]+); ((?:W([WL])\(ea \+ \d+, [^;]+\); ){2,})}')
def movem(m):
    ea, body, sz = m.group(1), m.group(2), m.group(3)
    ws = re.findall(r'W[WL]\(ea \+ (\d+), ([^;]+)\);', body)
    n = int(ws[-1][0]) + (2 if sz == 'W' else 4)
    if sz == 'W': fast = ' '.join('MVW(q + %s, %s);' % (o, v) for o, v in ws)
    else: fast = ' '.join('MVW(q + %s, (%s) >> 16); MVW(q + %d, %s);' % (o, v, int(o) + 2, v) for o, v in ws)
    return '%sMOVEM */ u32 ea = %s; { u8 *q = SPANW(ea, %d); if (q) { %s } else { %s} } }' % (MARK, ea, n, fast, body)

RTS = 'pc = RL(C.a[7]); C.a[7] += 4; goto dispatch;'
CALL = re.compile(r'C\.a\[7\] -= 4; WL\(C\.a\[7\], 0x([0-9A-F]+)\); goto (L_[0-9A-F]{6});')
FN = re.compile(r'(u32 r_\d{3}\(u32 pc\)\n\{\n    int first = 1;\n)(.*?\n)(\}\n)', re.S)
def rets(m):
    global nlc
    head, body, tail = m.groups()
    labels = set(re.findall(r'^(L_[0-9A-F]{6}):', body, re.M))
    def call(c):
        global nlc
        r = 'L_%06X' % int(c.group(1), 16)
        if r not in labels: return c.group(0)
        nlc += 1
        return 'C.a[7] -= 4; WL(C.a[7], 0x%s); RSPUSH(0x%s, %s); goto %s;' % (c.group(1), c.group(1), r, c.group(2))
    b = CALL.sub(call, body) if RING and (RING_ALL or CUR.endswith('hot.c')) else body
    ring = b != body
    pop = '{ u32 _k = (rs_n - 1) & 7; if (rs_n && rs_p[_k] == pc) { rs_n--; goto *rs_l[_k]; } } ' if ring else ''
    if RTS in b:
        b = b.replace(RTS, 'pc = RL(C.a[7]); C.a[7] += 4; goto rts_x;')
        b = b.replace('\ndispatch:\n', '\nrts_x:   /* PERF rts */\n    %sif (pc == nret) return pc;\ndispatch:\n' % pop, 1)
    if ring: head += '    u32 rs_p[8]; void *rs_l[8]; u32 rs_n = 0;   /* PERF ring */\n'
    return head + b + tail
import os
RING = os.environ.get('PERFRING', '1') != '0'
RING_ALL = os.environ.get('PERFRING') == 'all'
nlc = 0
done = set(); nmv = 0
for fn in sorted(glob.glob(d + '/*.c')):
    CUR = fn
    s = open(fn).read(); o = s
    if MARK not in s:
        L = s.split('\n')
        for pc, (dpc, code) in NAT.items():
            lab = 'L_%06X:' % pc
            if lab not in L: continue
            i = L.index(lab)
            if '/* %06X ' % pc not in L[i + 1]: continue
            j = next(k for k in range(i, len(L)) if '/* %06X dbra' % dpc in L[k])
            L.insert(i + 1, '  %s%06X */ %s' % (MARK, pc, code.replace('EXIT', exit_of(L, j))))
            done.add(pc)
        s = '\n'.join(L)
        y = 0
        for ypc, kind in ((0x866, 3), (0x89A, 4)):
            lab = 'L_%06X:\n  { /* %06X movem.l' % (ypc, ypc)
            if lab in s:
                s = s.replace(lab, 'L_%06X:\n  %s%06X */ if (!C.s && !C.irq) { u32 n = nat_yield(%d); if (n) return n; }\n  { /* %06X movem.l' % (ypc, MARK, ypc, kind, ypc), 1)
                done.add(ypc); y = 1
        if y: s = s.replace('#include "rt.h"\n', '#include "rt.h"\n' + YIELD, 1)
        s, k = MV.subn(movem, s); nmv += k
        s = FN.sub(rets, s)
        if 'RSPUSH' in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\n#define RSPUSH(p, l) { rs_p[rs_n & 7] = (p); rs_l[rs_n & 7] = &&l; rs_n++; }\n', 1)
    else:
        done |= {int(x, 16) for x in re.findall(r'/\* PERF ([0-9A-F]{6}) \*/', s)}
        nmv += s.count(MARK + 'MOVEM')
    if s != o: open(fn, 'w').write(s)
miss = (set(NAT) | {0x866, 0x89A}) - done
if miss: raise SystemExit('perf_p1: loops not found: %s' % ' '.join('%X' % x for x in sorted(miss)))
sys.stderr.write('perf_p1: %d loops, %d movem, %d local calls\n' % (len(done), nmv, nlc))
