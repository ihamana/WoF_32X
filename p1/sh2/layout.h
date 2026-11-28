/* WoF 32xM P1 - SDRAM layout (256 KB at 0x06000000) and cartridge layout.
 *
 * SDRAM
 *   0x06000000-0x060007FF  master stack (top 0x06000800)
 *   0x06000800-0x06000FFF  slave stack (top 0x06001000)
 *   0x06001000-0x06006FFF  SH-2 program, data, bss (loaded by the 32X boot ROM)
 *   0x06007000-0x0601C83F  arcade gfx RAM, the three pages overlapped (only the used parts, measured
 *                          over 160K frames: pages 0x90 0x0000-07FF 0x4000-483F 0x7FC0-FFFF,
 *                          0x91 0x0000-57FF 0x8000-97FF 0xC000-D7FF, 0x92 0x0000-07FF 0x4000-4A3F 0x5000-5A3F)
 *                          G91 = block, G90 = block + 0x5840, G92 = block + 0x6080
 *       0x0600D880-0x0600DA7F  page 0x80 read shadow (inputs, CPS-A registers)
 *       holes H1 0x0600DA80-0x0600EFFF, H2 0x06011AC0-0x0601207F, H3 0x06012AC0-0x06012FFF
 *   0x0601C840-0x0601CFFF  H4
 *   0x0601D000-0x0602CFFF  arcade work RAM 0xFF0000-0xFFFFFF (WRAM_BASE)
 *   0x0602D000-0x0603BFEF  hot translated code (copied from the cart)
 *   page 0xF1 base 0x06033FF0: 0xF18000-1F -> 0x0603BFF0, 0xF19FF8-FFF -> 0x0603DFE8, 0xF1C000-7 -> 0x0603FFF0
 *   0x0603C010-0x0603DFE7  R1,  0x0603DFF0-0x0603FFEF  R2
 */
#ifndef LAYOUT_H
#define LAYOUT_H
#define SD_G91   ((u8 *)0x06007000)
#define SD_G90   ((u8 *)0x0600C840)
#define SD_G92   ((u8 *)0x0600D080)
#define SD_P80   ((u8 *)0x0600D880)
#define SD_PF1   ((u8 *)0x06033FF0)
#define SD_WRAM  ((u8 *)0x0601D000)
#define S1SIDE   ((u8 *)0x0601F000)   /* 2 KB: gfx 0x915800-0x915FFF (scroll1 0x914000 columns 48-63, continue screen) in arcade work RAM
                                        0xFF2000-0xFF27FF, never touched by the game (measured: play, attract, story, ending) */

/* cartridge (tools/mkrom.py) */
#define CART      0x02000000u
/* SSF mapper (512 KB slots): slots 0-4 fixed (banks 0-4); slots 5-7 = scene k (banks 5+3k, 6+3k, 7+3k):
   slot 5 scroll1 + MD background, slots 6-7 sprite image; switched by the MD on request (COMM12) */
#define C_HOT     0x010000      /* hot code load image (linker .hot LMA) */
#define C_S1BLANK 0x020000      /* 0x1000 bytes: 1 = both halves transparent (bit 0 left, bit 1 right); cold code 0x21000-0x7FFFF */
#define C_PRG     0x080000      /* arcade program 1 MB (slots 1-2); cold translated code at 0x180000 (slots 3-4) */
#define C_S1      0x280000      /* slot 5: scroll1 codes 0xD000-0xDFFF, 64 bytes each; character tiles (or menu tiles) at 0x2C0000 */
#define C_SPRTAB  0x300000      /* scene image: u32[0x8000] r0 << 28 | r1 << 24 | cart address & 0xFFFFFF, 0 = absent */
#define N_IMAGES  15      /* 0-12 scenes, 13 attract, 14 palace/character select */
#define C_S3TAB   0x320000      /* scene image: u32[0x2000] scroll3 r0 << 27 | r1 << 22 | cart address & 0x3FFFFF */
#endif
