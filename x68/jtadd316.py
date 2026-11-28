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
out.append('dispatch:'); out.append('    switch (pc) {')
out+=['    case 0x%X: first = 0; goto L_%06X;'%(pc,pc) for pc in sorted(E)]
out+=['    }','    return first ? 0xFFFFFFFEu : pc;','}','']
open(G+'/x316.c','w').write('\n'.join(out))
k=p16.rindex('    return first ? 0xFFFFFFFEu : pc;')
p16=p16[:k]+'    if (first) { u32 r = x_extra4(pc); if (r != 0xFFFFFFFEu) return r; }   /* V3.16 */\n'+p16[k:]
p16=p16.replace('u32 x_extra(u32 pc)\n','u32 x_extra4(u32 pc);\nu32 x_extra(u32 pc)\n',1)
open(G+'/p16.c','w').write(p16)
print('added',len(E),'insns for',len(miss),'targets',file=sys.stderr)
