/* WoF 32xM P1 - helpers for the native replacements of hot 68000 loops (p1/tools/perf_p1.py); in the SDRAM hot area */
#include "../gen/rt.h"
extern u8 gfx_used[3][128];
extern u32 s1lo; extern u8 s1dirt[64];
u32 nret = 1;
u8 *spanw(u32 a, u32 n)
{
    u32 p = (a >> 16) & 0xFF, o = a & 0xFFFF;
    if (o + n > 0x10000) return 0;
    if (p == 0xFF) return m68_page[0xFF] + o;
    p -= 0x90;
    if (p > 2) return 0;
    u32 b;
    for (u32 e = (b = o >> 6, (o + n - 1) >> 6); b <= e; b++) if (!(gfx_used[p][b >> 3] & (1u << (b & 7)))) return 0;
    if ((a & 0xFFFFFF) + n > s1lo && (a & 0xFFFFFF) < s1lo + 0x4000) for (b = 0; b < 64; b++) s1dirt[b] = 1;   /* scroll1 rows: all re-read */
    { extern void map_mark(u32 a); extern u32 mtrack; if (mtrack) { for (u32 k = 0; k < n; k += 4) map_mark(a + k); if (n) map_mark(a + n - 1); } }   /* map rows written (band skip) */
    return m68_page[p + 0x90] + o;
}
const u8 *spanr(u32 a, u32 n)
{
    u32 p = (a >> 16) & 0xFF, o = a & 0xFFFF;
    if (o + n > 0x10000) return 0;
    if (p < 0x10 || p == 0xFF || p - 0x90 < 3) return m68_page[p] + o;
    return 0;
}
