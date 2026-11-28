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
    if pc in E or pc in p16lab: continue
    if pc in entries and pc not in miss: continue
    E.add(pc); work+=succ(pc)
known=E|p16lab
out=['/* V2.9: jump-table targets missed by the V1.0 translation (0x30FE2: scene 5 enemy, NO CODE AT 30FE2) */']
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
cases=['    case 0x%X: first = 0; goto L_%06X;'%(pc,pc) for pc in sorted(E) if pc in miss or True]
assert p16.count('\ndispatch:')==1
p16=p16.replace('\ndispatch:','\n'+'\n'.join(out)+'\ndispatch:')
k=p16.rindex('    }\n    return first')
p16=p16[:k]+'\n'.join(cases)+'\n'+p16[k:]
open(G+'/p16.c','w').write(p16)
print('added',len(E),'insns for',len(miss),'targets',file=sys.stderr)
