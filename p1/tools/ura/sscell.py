"""V3.4: Saturn PLn.SPR cell pixels (decoder 0x0600DEE4): table of longs at 6 + W(6) (sec 0 end); >= 0: LZ, < 0: ~off raw 128 bytes"""
import struct, numpy as np
def cell(d, k):
    b = 6 + struct.unpack('>H', d[6:8])[0]
    off = struct.unpack('>i', d[b + 4 * k:b + 4 * k + 4])[0]
    if off < 0: return bytes(d[b + ~off:b + ~off + 128])
    p = b + off; out = bytearray(); flags = d[p]; p += 1; bit = 7
    while len(out) < 128:
        if (flags >> bit) & 1:
            r0 = d[p]; p += 1
            if r0 & 0x80: n = (r0 & 7) + 2; dist = ((r0 >> 3) & 15) + 2
            elif r0 & 0x40: n = (r0 & 63) + 2; dist = 1
            else:
                r7 = d[p]; p += 1; dist = r0 * 2 + (1 if r7 & 0x80 else 0); n = r7 & 0x7F
            for _ in range(n): out.append(out[-dist])
        else:
            out.append(d[p]); p += 1
        bit -= 1
        if bit < 0 and len(out) < 128: flags = d[p]; p += 1; bit = 7
    return bytes(out[:128])
def pens(c):      # 16x16, high nibble first
    a = np.frombuffer(c, np.uint8)
    return np.stack([a >> 4, a & 15], 1).reshape(16, 16)
