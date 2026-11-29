import re, glob, sys
G=sys.argv[1]; miss=[int(l.split()[0],16) for l in open(sys.argv[2]) if l.strip()]
ins_re=re.compile(r'\{ /\* ([0-9A-F]{6}) ')
entries=set()
for f in [g for g in glob.glob(G+'/*.c') if not g.endswith(('/x313.c','/x316.c'))]:   # V3.16: x313 is mapped only in the ending
    s=open(f).read()
    entries|={int(m,16) for m in re.findall(r'case 0x([0-9A-F]+):', s)}
    for tab in re.findall(r'static const u32 hk\[\d+\] = \{([^}]*)\}', s):
        entries|={int(x,16) for x in tab.split(',') if x.strip() not in ('0','0x0')}
p16=open(G+'/p16.c').read()
p16lab={int(m,16) for m in re.findall(r'^L_([0-9A-F]{6}):',p16,re.M)}
import os
P=open(os.environ['PROG']).read()
blocks={}; order=[]; cur=None
for line in P.split('\n'):
    m2=ins_re.search(line)
    if m2:
        pc=int(m2.group(1),16); cur=pc; blocks[pc]=[line]; order.append(pc)
    elif cur is not None and line.startswith('  pc = 0x'): blocks[cur].append(line)
idx={pc:i for i,pc in enumerate(order)}
ENDS=('bra','jmp','rts','rte','trap')
def mnem(pc):
    m=ins_re.search(blocks[pc][0]); return blocks[pc][0][m.end():].split()[0].split('.')[0]
def succ(pc):
    t=' '.join(blocks[pc])
    s=[int(x,16) for x in re.findall(r'goto L_([0-9A-F]{6});',t)]
    i=idx[pc]
    if mnem(pc) not in ENDS and i+1<len(order) and 'goto dispatch;' not in blocks[pc][-1]: s.append(order[i+1])
    return s
E=set(); work=list(miss)
while work:
    pc=work.pop()
    if pc in E: continue
    if pc in entries and pc not in miss: continue
    E.add(pc); work+=succ(pc)
known=E
out=['/* V3.16: the stage-start player table at 0x15732 (players 1-3 present: 8 cases); only 1+2 was translated',
     '   ("NO CODE AT 01583A" when three start together).  tools: jtadd316.py */',
     '#include "rt.h"','__attribute__((section(".x316"))) u32 x_extra4(u32 pc)','{','    int first = 1;','    goto dispatch;']
for pc in sorted(E,key=lambda p:idx[p]):
    out.append('L_%06X:'%pc)
    b=' \n'.join(blocks[pc])
    b=re.sub(r'goto L_([0-9A-F]{6});',lambda m:m.group(0) if int(m.group(1),16) in known else '{ pc = 0x%X; return pc; }'%int(m.group(1),16),b)
    b=b.replace('goto bad;','return 0xFFFFFFFEu;')
    out.append(b)
    i=idx[pc]
    if mnem(pc) not in ENDS and 'goto dispatch;' not in blocks[pc][-1]:
        nx=order[i+1]
        if nx not in known: out.append('  pc = 0x%X; return pc;'%nx)
        else: out.append('  goto L_%06X;'%nx)
out+='/* V3.33: 0x1DEEC (Wei Yan, inside the double-deathblow start 0x1DED2): reached once on a user\'s machine as the round 7 map\n   began ("NO CODE AT 01DEEC"), not reproduced; it is ordinary code, so it is an entry now */\nL_01DEEC:   /* (here: rom5 is full) 1DEEC beq 1DF6A / 1DEEE move.w (4,A0),D1 / 1DEF2 move.w ($318,A5),D4 / beq 1DF2E / subq.w #1,D4 / lea ($380,A5),A2 */\n  { if (C.z) { C.a[7] -= 4; WL(C.a[7], 0x1DF6E); return 0x1702; }\n    C.d[1] = (C.d[1] & ~0xFFFF) | RW(C.a[0] + 4); u32 v = RW(0xFF8318);\n    if (!v) { C.d[4] = (C.d[4] & ~0xFFFF) | 2; C.a[1] = 0xFFBE1C; return 0x1DF36; }\n    C.d[4] = (C.d[4] & ~0xFFFF) | ((v - 1) & 0xFFFF); C.a[2] = 0xFF8380; return 0x1DEFE; }'.split('\n')
out.append('dispatch:'); out.append('    switch (pc) {'); out.append('    case 0x1DEEC: first = 0; goto L_01DEEC;')
out+=['    case 0x%X: first = 0; goto L_%06X;'%(pc,pc) for pc in sorted(E)]
out+=['    }','    return first ? 0xFFFFFFFEu : pc;','}','']
open(G+'/x316.c','w').write('\n'.join(out))
k=p16.rindex('    return first ? 0xFFFFFFFEu : pc;')
p16=p16[:k]+'    if (first) { u32 r = x_extra4(pc); if (r != 0xFFFFFFFEu) return r; }   /* V3.16 */\n'+p16[k:]
p16=p16.replace('u32 x_extra(u32 pc)\n','u32 x_extra4(u32 pc);\nu32 x_extra(u32 pc)\n',1)
open(G+'/p16.c','w').write(p16)
print('added',len(E),'insns for',len(miss),'targets',file=sys.stderr)
