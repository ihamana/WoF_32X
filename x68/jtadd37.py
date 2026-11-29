import re, glob, sys
G=sys.argv[1]; miss=[int(l.split()[0],16) for l in open(sys.argv[2]) if l.strip()]
ins_re=re.compile(r'\{ /\* ([0-9A-F]{6}) ')
entries=set()
for f in glob.glob(G+'/*.c'):
    s=open(f).read()
    entries|={int(m,16) for m in re.findall(r'case 0x([0-9A-F]+):', s)}
    for tab in re.findall(r'static const u32 hk\[\d+\] = \{([^}]*)\}', s):
        entries|={int(x,16) for x in tab.split(',') if x.strip() not in ('0','0x0')}
p16=open(G+'/p16.c').read()
p16lab={int(m,16) for m in re.findall(r'^L_([0-9A-F]{6}):',p16,re.M)}
import os
P=open(os.environ.get('PROG','prog.c')).read()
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
out=['/* V3.7: entries of the scene-event table at 0x1417A that the V1.0 translation never reached',
     '   (0x15C6C: Zhao Yun, scene 8, "cpu_bad 15C6C").  Placed in the character banks (slot 5 + 0x68000), tools: jtadd37.py */',
     '#include "rt.h"','u32 x_extra2(u32 pc)','{','    int first = 1;','    goto dispatch;']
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
out+=['L_01FC28:   /* V3.25: 0x1FC28 is inside "movea.l #$6fd8a, A3" at 0x1FC26; the enemy state table at 0x1CB6C has 9 entries,',
     '               state 0x12 (set to all enemies by 0x3A48 etc. when 0xFF81E2 is set) reads the next word and lands here (stage 7) */',
     '  { /* 01FC28 ori.b   #$8a, D6 */ TR(0x1FC28); C.d[6] |= 0x8A; C.n = 1; C.z = 0; C.v = 0; C.c = 0; }',
     '  { /* 01FC2C jsr     $258a.w */ TR(0x1FC2C); C.a[7] -= 4; WL(C.a[7], 0x1FC30); pc = 0x258A; return pc; }']
out.append('dispatch:'); out.append('    switch (pc) {'); out.append('    case 0x1FC28: first = 0; goto L_01FC28;')
out+=['    case 0x%X: first = 0; goto L_%06X;'%(pc,pc) for pc in sorted(E)]
out+=['    }','    return first ? 0xFFFFFFFEu : pc;','}','']
open(G+'/x37.c','w').write('\n'.join(out))
k=p16.rindex('    return first ? 0xFFFFFFFEu : pc;')
p16=p16[:k]+'    if (first) { u32 r = x_extra2(pc); if (r != 0xFFFFFFFEu) return r; }   /* V3.7 */\n'+p16[k:]
p16=p16.replace('u32 x_extra(u32 pc)\n','u32 x_extra2(u32 pc);\nu32 x_extra(u32 pc)\n',1)
open(G+'/p16.c','w').write(p16)
print('added',len(E),'insns for',len(miss),'targets',file=sys.stderr)
