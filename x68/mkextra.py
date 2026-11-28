import re, glob, sys
V = sys.argv[1]  # existing split dir (unpatched)
ins_re = re.compile(r'\{ /\* ([0-9A-F]{6}) ')
exist = set(); entries = set()
for f in [g for g in glob.glob(V + '/*.c') if not g.endswith('/p16.c')]:
    s = open(f).read()
    exist |= {int(m, 16) for m in ins_re.findall(s)}
    entries |= {int(m, 16) for m in re.findall(r'case 0x([0-9A-F]+):', s)}
    for tab in re.findall(r'static const u32 hk\[\d+\] = \{([^}]*)\}', s):
        entries |= {int(x, 16) for x in tab.split(',') if x.strip() not in ('0', '0x0')}
import os
P = open(os.environ.get('PROG', 'prog.c')).read()
# blocks per pc
blocks = {}; order = []
cur = None
for line in P.split('\n'):
    m = re.match(r'L_([0-9A-F]{6}):', line)
    m2 = ins_re.search(line)
    if m2:
        pc = int(m2.group(1), 16); cur = pc; blocks[pc] = [line]; order.append(pc)
    elif cur is not None and line.startswith('  pc = 0x'):
        blocks[cur].append(line)
new = set(blocks) - exist
print('prog insns', len(blocks), 'existing', len(exist), 'new', len(new), 'entries', len(entries), file=sys.stderr)
print(' '.join('%X' % a for a in sorted(new)[:80]), file=sys.stderr)
# ---- closure: new insns + whatever they reach that is not an existing dispatch entry ----
idx = {pc: i for i, pc in enumerate(order)}
ENDS = ('bra', 'jmp', 'rts', 'rte', 'trap')
def mnem(pc):
    m = ins_re.search(blocks[pc][0]); t = blocks[pc][0][m.end():]
    return t.split()[0].split('.')[0]
def succ(pc):
    s = [int(x, 16) for x in re.findall(r'goto L_([0-9A-F]{6});', ' '.join(blocks[pc]))]
    s += [int(x, 16) for x in re.findall(r'WL\(C\.a\[7\], 0x([0-9A-F]+)\)', ' '.join(blocks[pc]))]
    i = idx[pc]
    if mnem(pc) not in ENDS and i + 1 < len(order) and 'goto dispatch;' not in blocks[pc][-1]: s.append(order[i + 1])
    return s
E_ = set(); work = sorted(new)
while work:
    pc = work.pop()
    if pc in E_ or pc not in blocks: continue
    if pc in entries and pc not in new: continue
    E_.add(pc); work += succ(pc)
print('extra insns', len(E_), file=sys.stderr)
out = ['/* missing code paths, added after the V1.0 translation (tools: mkextra.py) */', '#include "rt.h"',
       'u32 x_extra(u32 pc)', '{', '    int first = 1;', '    goto dispatch;']
for pc in sorted(E_, key=lambda p: idx[p]):
    out.append('L_%06X:' % pc)
    b = ' \n'.join(blocks[pc])
    b = re.sub(r'goto L_([0-9A-F]{6});', lambda m: m.group(0) if int(m.group(1), 16) in E_ else '{ pc = 0x%X; return pc; }' % int(m.group(1), 16), b)
    b = b.replace('goto bad;', 'return 0xFFFFFFFEu;')
    out.append(b)
    i = idx[pc]
    if mnem(pc) not in ENDS and 'goto dispatch;' not in blocks[pc][-1]:
        nx = order[i + 1]
        if nx not in E_: out.append('  pc = 0x%X; return pc;' % nx)
out.append('dispatch:')
out.append('    switch (pc & 0xFFFFFF) {')
for pc in sorted(E_): out.append('    case 0x%X: first = 0; goto L_%06X;' % (pc, pc))
out.append('    }')
out.append('    return first ? 0xFFFFFFFEu : pc;')
out.append('}')
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
