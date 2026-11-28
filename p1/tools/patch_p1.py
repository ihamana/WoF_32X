#!/usr/bin/env python3
"""Patch the translated program for the Options (idempotent).  usage: patch_p1.py gen_dir
  Invincible: the game's damage instructions on an object's health (+0x82) ask inv_dmg() for the amount."""
import sys, glob, re
d = sys.argv[1]
sites = {
    0x12A9E: ('u32 s = 0x4; u32 ea = A5C(0xFFFF81B2u);', 'u32 s = inv_time(); u32 ea = A5C(0xFFFF81B2u);'),
    0x2B0A: ('u32 v = 0xD6C40002;', 'u32 v = 0xE0000002;'),   # V2.5: the HUD's 殺 mark in the Chinese font (tools/zh/mkzh.py puts 殺 at 0xE000)
    0x3486: ('u32 v = 0xD6C40002;', 'u32 v = 0xE0000002;'),
    0x3668: ('u32 v = 0xD6C40002;', 'u32 v = 0xE0000002;'),
    0x3848: ('u32 v = 0xD6C40002;', 'u32 v = 0xE0000002;'),
    0x67EA: ('u32 v = 0x78;', 'u32 v = 0x1;'),          # boot: the "TENCHI WO KURAU 2 / 921031 / JAPAN" screen not held 2 seconds (V2.3)
    0x6818: ('u32 v = 0xB4;', 'u32 v = warn_time();'),  # boot: no WARNING screen wait (V2.5: always)
}
done = set()
HP = re.compile(r'(/\* ([0-9A-F]{6}) (sub[a-z]*)\.w +([^,]+), \(\$82,A\d\) \*/.*?)u32 s = ([^;]+); u32 ea = \(C\.a\[(\d)\] \+ 130\);')
def hp_fix(m):      # V2.5: all health subtractions (x6 for hits on enemies with full-screen attack; invincible: none for the players)
    f = 'hit_dmg' if m.group(4).startswith('D') else 'inv_dmg'
    return '%su32 ea = (C.a[%s] + 130); u32 s = %s(ea, %s);' % (m.group(1), m.group(6), f, m.group(5))
for fn in glob.glob(d + '/*.c'):
    s = open(fn).read(); o = s
    s = HP.sub(hp_fix, s)
    s = re.sub(r'(/\* [0-9A-F]{6} sub\.w +D\d, \(\$82,A\d\) \*/[^\n]*?)inv_dmg\(ea', r'\1hit_dmg(ea', s)   # sites patched before V2.5
    if 'hit_dmg(ea' in s and 'u32 hit_dmg(u32' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 hit_dmg(u32 ea, u32 s);\n', 1)
    if 'inv_dmg(ea' in s and 'u32 inv_dmg(u32' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 inv_dmg(u32 ea, u32 s);\n', 1)
    for pc, (a, b) in sites.items():
        tag = '/* %06X ' % pc
        i = s.find(tag)
        while i >= 0:
            j = s.find('\n', i)
            line = s[i:j]
            if a in line: s = s[:i] + line.replace(a, b) + s[j:]; done.add(pc)
            elif b in line: done.add(pc)
            i = s.find(tag, i + 1)
    if 'inv_time()' in s and 'u32 inv_time(void)' not in s:
        s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 inv_time(void);\n', 1)
    if 'warn_time()' in s and 'u32 warn_time(void)' not in s:
        s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 warn_time(void);\n', 1)
    if 'inv_dmg(ea' in s:
        if 'u32 inv_dmg(u32' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 inv_dmg(u32 ea, u32 s);\n', 1)
    if s != o: open(fn, 'w').write(s)
# Full-screen attack: every hitbox overlap test (x: add.w D3,D5 / sub.w D5,D0 / bhi, y: add.w D4,D5 / sub.w D5,D0 / bhi)
# passes when a player (A0) attacks a target (A1) that is on screen -> fsa_force()
FSA = [0x8636, 0x86f8, 0x8906, 0x8a12, 0x8a98, 0x8bce, 0x8d44, 0x8de4, 0x8ea2, 0x909c, 0x9110, 0x939e, 0x93fe, 0x948e, 0x9520,
       0x979c, 0x9822, 0x9954, 0x99b2, 0x9a28, 0x9bac, 0x9c0a, 0x9e22, 0x9ede,
       0x8654, 0x8714, 0x8924, 0x8a2e, 0x8ab6, 0x8bec, 0x8d62, 0x8e02, 0x8ebe, 0x90ba, 0x912e, 0x93bc, 0x941c, 0x94aa, 0x953e,
       0x97ba, 0x9840, 0x996a, 0x99d2, 0x9a42, 0x9bca, 0x9c28, 0x9e3e, 0x9efc]
# lane (depth) pre-checks of the player attack handlers: |target y - attacker y| (cmpi.w #$10,D5 / cmp.w D6,D5 ; bhi)
LANE = [0x8616, 0x86DA, 0x88E6, 0x89F4, 0x8A78, 0x8BAE, 0x8D24, 0x8DC4, 0x8E84, 0x907C, 0x90F0, 0x937E, 0x93DE, 0x9470,
        0x9500, 0x977C, 0x9802, 0x9B8C, 0x9BEA, 0x9E04, 0x9EBE]
BR = {s + 4: s for s in FSA}
BR.update({b: b for b in LANE})
import re as _re
fdone = set()
HP = re.compile(r'(/\* ([0-9A-F]{6}) (sub[a-z]*)\.w +([^,]+), \(\$82,A\d\) \*/.*?)u32 s = ([^;]+); u32 ea = \(C\.a\[(\d)\] \+ 130\);')
def hp_fix(m):      # V2.5: all health subtractions (x6 for hits on enemies with full-screen attack; invincible: none for the players)
    f = 'hit_dmg' if m.group(4).startswith('D') else 'inv_dmg'
    return '%su32 ea = (C.a[%s] + 130); u32 s = %s(ea, %s);' % (m.group(1), m.group(6), f, m.group(5))
for fn in glob.glob(d + '/*.c'):
    s = open(fn).read(); o = s
    s = HP.sub(hp_fix, s)
    s = re.sub(r'(/\* [0-9A-F]{6} sub\.w +D\d, \(\$82,A\d\) \*/[^\n]*?)inv_dmg\(ea', r'\1hit_dmg(ea', s)   # sites patched before V2.5
    if 'hit_dmg(ea' in s and 'u32 hit_dmg(u32' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 hit_dmg(u32 ea, u32 s);\n', 1)
    if 'inv_dmg(ea' in s and 'u32 inv_dmg(u32' not in s: s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 inv_dmg(u32 ea, u32 s);\n', 1)
    for pc, site in BR.items():
        tag = '/* %06X bhi' % pc
        i = s.find(tag)
        if i < 0: continue
        j = s.find('\n', i); line = s[i:j]
        # back to the original condition, then wrap it
        line0 = _re.sub(r'if \(fsa_miss\(C\.a\[0\], C\.a\[1\]\) \|\| \(!fsa_force\(C\.a\[0\], C\.a\[1\], 0x[0-9A-F]+\) && !C\.c && !C\.z\)\)', 'if (!C.c && !C.z)', line)
        line0 = _re.sub(r'if \(!fsa_force\(C\.a\[0\], C\.a\[1\](, 0x[0-9A-F]+)?\) && !C\.c && !C\.z\)', 'if (!C.c && !C.z)', line0)
        cond = 'if (fsa_miss(C.a[0], C.a[1]) || (!fsa_force(C.a[0], C.a[1], 0x%X) && !C.c && !C.z))' % site
        new = line0.replace('if (!C.c && !C.z)', cond, 1)
        if cond in new: fdone.add(site)
        if new != line: s = s[:i] + new + s[j:]
    if 'fsa_force(C.a' in s and 'int fsa_force(u32' not in s:
        s = s.replace('#include "rt.h"\n', '#include "rt.h"\nint fsa_force(u32 a0, u32 a1, u32 site);\nint fsa_miss(u32 a0, u32 a1);\n', 1)
    elif 'int fsa_force(u32 a0, u32 a1, u32 site);' in s and 'int fsa_miss(' not in s:
        s = s.replace('int fsa_force(u32 a0, u32 a1, u32 site);', 'int fsa_force(u32 a0, u32 a1, u32 site);\nint fsa_miss(u32 a0, u32 a1);', 1)
    if s != o: open(fn, 'w').write(s)
fmiss = set(BR.values()) - fdone
print('patch_p1: full-screen attack sites %d (not translated: %s)' % (len(fdone), ' '.join('%X' % x for x in sorted(fmiss))))
miss = set(sites) - done
assert not miss, 'not found: ' + ' '.join('%X' % x for x in miss)
print('patch_p1: invincible sites', len(done))

# untranslated code paths found later (gen/.../p16.c, tools/mkextra.py): every region tries x_extra() before cpu_bad
XB = 'cpu_bad(pc); C.pc = pc; return 0xFFFFFFFF;'
XN = '{ u32 xr = x_extra(pc); if (xr != 0xFFFFFFFEu) return xr; } ' + XB
for fn in glob.glob(d + '/*.c'):
    s = open(fn).read(); o = s
    if XB in s and XN not in s:
        s = s.replace(XB, XN)
        s = s.replace('#include "rt.h"\n', '#include "rt.h"\nu32 x_extra(u32 pc);\n', 1)
    if s != o: open(fn, 'w').write(s)
