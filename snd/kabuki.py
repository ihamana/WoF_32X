import sys
def bs1(s,k,sel):
    if sel & (1 << ((k>>0)&7)): s=(s&0xfc)|((s&1)<<1)|((s&2)>>1)
    if sel & (1 << ((k>>4)&7)): s=(s&0xf3)|((s&4)<<1)|((s&8)>>1)
    if sel & (1 << ((k>>8)&7)): s=(s&0xcf)|((s&0x10)<<1)|((s&0x20)>>1)
    if sel & (1 << ((k>>12)&7)): s=(s&0x3f)|((s&0x40)<<1)|((s&0x80)>>1)
    return s
def bs2(s,k,sel):
    if sel & (1 << ((k>>12)&7)): s=(s&0xfc)|((s&1)<<1)|((s&2)>>1)
    if sel & (1 << ((k>>8)&7)): s=(s&0xf3)|((s&4)<<1)|((s&8)>>1)
    if sel & (1 << ((k>>4)&7)): s=(s&0xcf)|((s&0x10)<<1)|((s&0x20)>>1)
    if sel & (1 << ((k>>0)&7)): s=(s&0x3f)|((s&0x40)<<1)|((s&0x80)>>1)
    return s
def rot(s): return ((s&0x7f)<<1)|((s&0x80)>>7)
def bd(s,k1,k2,xk,sel):
    s=bs1(s,k1&0xffff,sel&0xff); s=rot(s); s=bs2(s,k1>>16,sel&0xff); s^=xk; s=rot(s)
    s=bs2(s,k2&0xffff,sel>>8); s=rot(s); s=bs1(s,k2>>16,sel>>8); return s
def decode(src,base,length,k1,k2,ak,xk):
    op=bytearray(src); da=bytearray(src)
    for A in range(length):
        sel=(A+base)+ak; op[A]=bd(src[A],k1,k2,xk,sel&0xffff)
        sel=((A+base)^0x1fc0)+ak+1; da[A]=bd(src[A],k1,k2,xk,sel&0xffff)
    return op,da
if __name__=='__main__':
    src=open(sys.argv[1],'rb').read()
    op,da=decode(src,0,0x8000,0x01234567,0x54163072,0x5151,0x51)
    open('z80_op.bin','wb').write(op); open('z80_da.bin','wb').write(da)
    print(op[:16].hex(), da[:16].hex())
