/* WoF 32xM P1 - master/slave SH-2.
 * Master: runs the arcade 68000 program (translated, tools/x68w.py) once per 32X vblank in the
 * vblank interrupt (like the arcade's IRQ2), then both CPUs draw the picture (render.c).
 * COMM0: the MD pad (md/boot.s, raw bits: 0 U 1 D 2 L 3 R 4 A 5 B 6 C 7 START 8 X 9 Y 10 Z 11 MODE). */
#include "rt.h"
#include "mars.h"
#include "layout.h"
#include "render.h"
#include "ui.h"

Cpu C;
u8 *m68_page[256];
u16 io_cpsa[0x20], io_cpsb[0x20];
volatile u32 vcount, lframes, logic_on, snd_count, gfx_bad, gfx_bad_a;
volatile u8 snd_last;

/* ---- palette: latched when the game writes CPS-A register 5 (as the arcade's palette DMA) ---- */
u16 pal_live[4 * 0x200] __attribute__((section(".r2"), aligned(4)));   /* pages 0-3: sprites, scroll1, scroll2, scroll3 */
volatile u32 pal_serial;
static void pal_latch(void)
{
    u32 src = ((u32)io_cpsa[5] << 8) & 0xFFFFFF;
    u16 ctrl = io_cpsb[0x2C / 2];
    for (int page = 0; page < 6; page++) {
        if (!(ctrl & (1 << page))) continue;
        if (page < 4 && src >= 0x900000 && src + 0x400 <= 0x930000) {
            u32 o = src - 0x900000;
            const u16 *s = (const u16 *)(m68_page[0x90 + (o >> 16)] + (o & 0xFFFF));
            u16 *d = pal_live + page * 0x200;
            for (int i = 0; i < 0x200; i++) d[i] = s[i];
        }
        src += 0x400;
    }
    pal_serial++;
}

/* ---- 93C46 EEPROM (port 0xF1C006 write, 0xF1C007 bit 0 read) ---- */
static u8 ee[128]; static u8 ee_cs, ee_clk, ee_do = 1, ee_state, ee_bits, ee_ewen; static u32 ee_sr, ee_addr, ee_out;
enum { EE_IDLE, EE_CMD, EE_READ, EE_WRITE, EE_WRAL, EE_DONE };
__attribute__((section(".romcode3"), noinline)) static void ee_write(u32 v)
{
    int cs = (v >> 7) & 1, clk = (v >> 6) & 1, di = v & 1;
    if (!cs) { ee_state = EE_IDLE; ee_cs = 0; ee_clk = clk; ee_do = 1; goto out; }
    if (cs && !ee_cs) { ee_state = EE_CMD; ee_bits = 0; ee_sr = 0; }
    ee_cs = cs;
    if (clk && !ee_clk) {
        switch (ee_state) {
        case EE_CMD:
            if (ee_bits == 0 && !di) break;
            ee_sr = (ee_sr << 1) | di; ee_bits++;
            if (ee_bits == 10) {
                int op = (ee_sr >> 7) & 3; ee_addr = ee_sr & 0x7F;
                if (op == 2) { ee_state = EE_READ; ee_out = ee[ee_addr]; ee_bits = 0; ee_do = 0; }
                else if (op == 1) { ee_state = EE_WRITE; ee_bits = 0; ee_sr = 0; }
                else if (op == 3) { if (ee_ewen) ee[ee_addr] = 0xFF; ee_state = EE_DONE; ee_do = 1; }
                else { int s = (ee_addr >> 5) & 3;
                    if (s == 3) ee_ewen = 1; else if (s == 0) ee_ewen = 0;
                    else if (s == 2) { if (ee_ewen) for (int i = 0; i < 128; i++) ee[i] = 0xFF; }
                    else if (s == 1) { ee_state = EE_WRAL; ee_bits = 0; ee_sr = 0; break; }
                    ee_state = EE_DONE; }
            }
            break;
        case EE_READ:
            ee_do = (ee_out >> 7) & 1; ee_out <<= 1; ee_bits++;
            if (ee_bits == 8) { ee_bits = 0; ee_addr = (ee_addr + 1) & 0x7F; ee_out = ee[ee_addr]; }
            break;
        case EE_WRITE: case EE_WRAL:
            ee_sr = (ee_sr << 1) | di; ee_bits++;
            if (ee_bits == 8) { if (ee_ewen) { if (ee_state == EE_WRITE) ee[ee_addr] = ee_sr; else for (int i = 0; i < 128; i++) ee[i] = ee_sr; } ee_state = EE_DONE; ee_do = 1; }
            break;
        }
    }
    ee_clk = clk;
out:
    SD_PF1[0xC007] = ee_do;
}

/* ---- slow-path writes: everything outside work RAM ---- */
void io_wb(u32 a, u32 v)
{
    a &= 0xFFFF; v &= 0xFF;
    if (a >= 0x100 && a < 0x140) { u16 *r = &io_cpsa[(a - 0x100) >> 1]; *r = (a & 1) ? (*r & 0xFF00) | v : (*r & 0xFF) | (v << 8); SD_P80[a] = v; if (a == 0x10B) pal_latch(); return; }
    if (a >= 0x140 && a < 0x180) { u16 *r = &io_cpsb[(a - 0x140) >> 1]; *r = (a & 1) ? (*r & 0xFF00) | v : (*r & 0xFF) | (v << 8); return; }
}
void io_ww(u32 a, u32 v)
{
    a &= 0xFFFF; v &= 0xFFFF;
    if (a >= 0x100 && a < 0x140) { io_cpsa[(a - 0x100) >> 1] = v; SD_P80[a] = v >> 8; SD_P80[a + 1] = v; if (a == 0x10A) pal_latch(); return; }
    if (a >= 0x140 && a < 0x180) { io_cpsb[(a - 0x140) >> 1] = v; return; }
    io_wb(a, v >> 8); io_wb(a + 1, v);
}
/* gfx RAM pages 0x90-0x92: which 64-byte blocks are backed (see layout.h); a write elsewhere would land
   in another page's data, so it is dropped and counted (shown on screen in debug builds) */
u8 gfx_used[3][128];
static const u16 gfx_ranges[] = {   /* page, start, end in 64-byte units */
    0, 0x0000 >> 6, 0x0800 >> 6,  0, 0x4000 >> 6, 0x4840 >> 6,  0, 0x7FC0 >> 6, 0x10000 >> 6,
    1, 0x0000 >> 6, 0x5800 >> 6,  1, 0x8000 >> 6, 0x9800 >> 6,  1, 0xC000 >> 6, 0xD800 >> 6,
    2, 0x0000 >> 6, 0x0800 >> 6,  2, 0x4000 >> 6, 0x4A40 >> 6,  2, 0x5000 >> 6, 0x5A40 >> 6 };
static void gfx_used_init(void)
{
    for (u32 k = 0; k < sizeof gfx_ranges / sizeof gfx_ranges[0]; k += 3)
        for (u32 b = gfx_ranges[k + 1]; b < gfx_ranges[k + 2]; b++) gfx_used[gfx_ranges[k]][b >> 3] |= (u8)(1u << (b & 7));
}
static inline int gfx_ok(u32 a)
{
    u32 p = ((a >> 16) & 0xFF) - 0x90, o = a & 0xFFFF;
    if (p > 2) return 0;
    static const u8 bit8[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
    if (gfx_used[p][o >> 9] & bit8[(o >> 6) & 7]) return 1;
    if (!logic_on) return 1;   /* boot RAM test: writes a pattern, reads it back and restores the old value */
    if (((a & 0xFFF800) == 0x915800)) return 2;   /* scroll1 at 0x914000, columns 48-63 (continue screen): kept in S1SIDE */
    if (a >= 0x924000) return 0;   /* V2.9: 0x127C4 logs a 0xA10-byte record per call into a ring at 0x924000 + n * 0x1000
                                      (reset to 0x924000 at 0x1A4E8); never read back, so records 3+ are dropped silently */
    gfx_bad++; gfx_bad_a = a; return 0;
}
/* sound: the arcade's QSound command (0xF18001.. odd bytes: code hi, lo, .., +0x0D pan mode, +0x0F pan 0-0x20) ->
   0x4000 | pan << 9 | code for the MD (COMM8, md/snd.c), one per vblank (master_vint) */
static u16 sq[16]; static u8 sq_w, sq_r;
static void snd_post(void)
{
    u32 hi = SD_PF1[0x8001], lo = SD_PF1[0x8003], pan = SD_PF1[0x800F], c;
    if (hi == 0xFF) {   /* V3.17: only the arcade's FF00 (all), FF01 (effects), FF05 (music) stops; FF02 (a voice off: the looping
                           effects 0x50 / 0x52 end with it) -> 0x1FB; FF07 dropped (it reached the MD as the options save 0x1F7) */
        if (lo == 0 || lo == 1 || lo == 5) c = 0x1F0 + lo; else if (lo == 2) c = 0x1FB; else return;
    }
    else { c = (hi << 8 | lo) & 0x1FF; if (c >= 0x1F0) return; }
    if (pan > 31) pan = 31;
    if ((u8)(sq_w - sq_r) < 16) sq[sq_w++ & 15] = 0x4000 | pan << 9 | c;
}
void ui_loaded(u32 w);
extern volatile u16 brk_msg;
void snd_send(void)
{
    u32 c = MARS_SYS_COMM8;
    if (c & 0x8000) { MARS_SYS_COMM8 = 0; ui_loaded(c); return; }    /* the MD answers with the saved options */
    if (UI.loadst == 1) return;                                       /* waiting for that answer */
    if (sq_r != sq_w && c == 0) { u16 w = sq[sq_r++ & 15]; MARS_SYS_COMM8 = w; if ((w & 0x1FF) == 0x1F2) UI.loadst = 1; }
    else if (c == 0 && brk_msg) { MARS_SYS_COMM8 = brk_msg; brk_msg = 0; }   /* V3.24: stage 8 breakable cells (render.c brk_track) */
}
void snd_ui(u32 code, u32 level) { if ((u8)(sq_w - sq_r) < 16) sq[sq_w++ & 15] = 0x4000 | (level & 31) << 9 | code; }   /* volume (options) */
static inline void f1_wb(u32 a, u32 v)
{
    u32 o = a & 0xFFFF;
    if (o == 0xC007) { ee_write(v); return; }
    if (o >= 0x8000 && o < 0x8020) {
        SD_PF1[o] = v;
        if (o == 0x801F && (v & 0xFF) == 0) { snd_count++; snd_last = SD_PF1[0x8001]; snd_post(); SD_PF1[0x801F] = 0xFF; }   /* the Z80 takes the command at once */
        return;
    }
    if (o >= 0x9FF8 && o < 0xA000) SD_PF1[o] = v;
}
/* scroll1 rows written since the renderer decoded them (render.c s1_scan); s1lo: the tilemap base it uses */
u32 s1lo = 0xFFFFFFFF; u8 s1dirt[64];
/* V3.6: map rows the game wrote (render.c band skip): bit R of mdirt[2 * layer + R / 32], layer 0 scroll1, 1 scroll2, 2 scroll3 */
volatile u32 mdirt[6]; u32 s2lo = 0xFFFFFFFF, s3lo = 0xFFFFFFFF;
extern const u32 bit32[32];
#define mbit bit32
void map_mark(u32 a)
{
    a &= 0xFFFFFF; u32 o, R, L;
    if ((o = a - s1lo) < 0x4000) { u32 i = o >> 2; R = (i & 31) | ((i >> 6) & 32); L = 0; }
    else if ((o = a - s2lo) < 0x4000) { u32 i = o >> 2; R = (i & 15) | ((i >> 6) & 0x30); L = 2; }
    else if ((o = a - s3lo) < 0x4000) { u32 i = o >> 2; R = (i & 7) | ((i >> 6) & 0x38); L = 4; }
    else return;
    mdirt[L + (R >> 5)] |= mbit[R & 31];
}
u32 mtrack;   /* the band skip is on (32X-drawn backgrounds): track map writes */
static inline void s1mark(u32 a) { u32 o = (a & 0xFFFFFF) - s1lo; if (o < 0x4000) { u32 i = o >> 2; s1dirt[(i & 31) | ((i >> 6) & 32)] = 1; } if (mtrack) map_mark(a); }
void slow_wb(u32 a, u32 v)
{
    u32 p = (a >> 16) & 0xFF;
    if (p == 0x80) { io_wb(a, v); return; }
    if (p == 0xF1) { f1_wb(a, v & 0xFF); return; }
    { int r = gfx_ok(a); if (r) { (r == 2 ? S1SIDE + (a & 0x7FF) : m68_page[p] + (a & 0xFFFF))[0] = v; s1mark(a); } }
}
void slow_ww(u32 a, u32 v)
{
    u32 p = (a >> 16) & 0xFF;
    if (p - 0x90 < 3) { int r = gfx_ok(a); if (r) { *(u16 *)(r == 2 ? S1SIDE + (a & 0x7FE) : m68_page[p] + (a & 0xFFFF)) = v; s1mark(a); } return; }   /* gfx RAM: the usual case */
    if (p == 0x80) { io_ww(a, v); return; }
    if (p == 0xF1) { if ((a & 0xFFFF) == 0xC006) { ee_write(v & 0xFF); return; } f1_wb(a, (v >> 8) & 0xFF); f1_wb(a + 1, v & 0xFF); return; }
    if (gfx_ok(a)) { *(u16 *)(m68_page[p] + (a & 0xFFFF)) = v; s1mark(a); }
}
void slow_wl(u32 a, u32 v)
{
    u32 p = (a >> 16) & 0xFF;
    if (p - 0x90 < 3 && !(a & 2) && gfx_ok(a) == 1) { u16 *q = (u16 *)(m68_page[p] + (a & 0xFFFF)); q[0] = v >> 16; q[1] = v; s1mark(a); return; }
    slow_ww(a, v >> 16); slow_ww(a + 2, v & 0xFFFF);
}

volatile u32 dbg_bad;
void cpu_bad(u32 pc) { dbg_bad = pc | 0x80000000; MARS_SYS_COMM6 = 0xBAD0; MARS_SYS_COMM4 = pc; render_bad(pc); for (;;) ; }
void *memset(void *d, int c, unsigned n) { u8 *p = d; while (n--) *p++ = c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static void cpy(u8 *d, const u8 *s, u32 n) { u32 *dd = (u32 *)d; const u32 *ss = (const u32 *)s; for (n >>= 2; n; n--) *dd++ = *ss++; }
static void fill(u8 *d, u32 v, u32 n) { u32 *dd = (u32 *)d; for (n >>= 2; n; n--) *dd++ = v; }

extern u8 __hot_vma[], __hot_lma[], __hot_end[];
static volatile u32 hot_ready;

void master_pwm(void) {}
#ifdef PROFS
volatile u32 prof_ri, prof_ring[128];
void master_hint(u32 *sp) { prof_ring[prof_ri & 127] = sp[11]; prof_ri++; }
#else
void master_hint(void) {}
#endif
void slave_vint(void) {} void slave_pwm(void) {} void slave_dma(void) {}
extern void cache_purge(void);
/* SSF bank switch (md/boot.s bank_sw): the MD stops both CPUs here (SDRAM code, no cartridge access)
   while it changes the sprite image in slots 6-7, then the caches are purged */
void master_cmd(void) { MARS_SYS_COMM8 = 0xA55A; while (MARS_SYS_COMM8 != 0xFFFE) ; MARS_SYS_COMM8 = 0; cache_purge(); }
void slave_cmd(void) { MARS_SYS_COMM10 = 0xA55A; while (MARS_SYS_COMM10 != 0xFFFE) ; MARS_SYS_COMM10 = 0; cache_purge(); }

/* pause menu "TITLE": the 68000 is reset (boot RAM tests run with logic_on off, as at power on) */
volatile int reset_req;
void game_reset(void)   /* master, from render_loop (not the vblank handler: the boot waits on vblanks) */
{
    fill(SD_WRAM, 0, 0x10000);
    for (int i = 0; i < 8; i++) SD_P80[i] = 0xFF;
    for (int i = 0; i < 0x20; i++) SD_PF1[0x8000 + i] = 0xFF;
    for (int i = 0; i < 8; i++) { SD_PF1[0x9FF8 + i] = 0xFF; SD_PF1[0xC000 + i] = 0xFF; }
    SD_PF1[0x9FFF] = 0x77;                                                  /* Z80 ready */
    SD_PF1[0xC006] = 0; SD_PF1[0xC007] = 1;
    C.s = 1; C.ipl = 7; C.a[7] = RL(0); C.ssp = C.a[7]; C.pc = RL(4); C.irq = 0;
    cpu_run();
    logic_on = 1;
    UI.want_reset = 0; UI.lives_used = 0; UI.cur = 0; UI.rst_t = 0;
    { extern int soft_reset; soft_reset = 1; }
}
#ifdef BENCHGEN   /* measurement builds: a generated pad (skip the intro, START, first hero, then walk right attacking) */
volatile u16 det_pad;
static u16 bench_pad(u32 f)
{
    static const u16 at[6] = { 600, 700, 900, 1100, 1300, 1500 }, b[6] = { 0x20, 0x80, 0x80, 0x20, 0x80, 0x20 };
    for (int i = 0; i < 6; i++) if (f >= at[i] && f < at[i] + 6u) return b[i];
    if (f < 1700) return 0;
    return 8 | ((f / 6) & 1 ? 0x20 : 0) | (f % 240 < 6 ? 0x40 : 0);
}
#define DETP() det_pad = bench_pad(vcount)
#elif defined(BENCHPAD)   /* measurement builds: the pad from a table by vblank (same game whatever the drawing speed) */
#include "../data/benchpad.h"
volatile u16 det_pad;
#define DETP() det_pad = vcount < BENCHPAD_N ? benchpad[vcount] : 0
#elif defined(DETPAD)
volatile u16 det_pad;
#define DETP() det_pad = MARS_SYS_COMM0
#else
#define DETP()
#endif
static void logic_frame(void)
{
    if (UI.want_reset) { logic_on = 0; reset_req = 1; return; }
    if (!ui_frame()) {
        if (UI.want_reset) return;
        render_snapshot(); DETP(); return;   /* Options / pause: the game is paused */
    }
    C.irq = 2;
    cpu_run();
    lframes++;
    render_snapshot();
    DETP();
}
volatile u8 in_logic; volatile u32 logic_missed;
void master_vint(void)
{
    vcount++;
    render_vint();
    snd_send();
    if (!logic_on) return;
    if (in_logic) { logic_missed++; return; }
    in_logic = 1;
#ifdef PROFS
    __asm__ volatile("stc sr,r0; and #0x0F,r0; or #0x90,r0; ldc r0,sr" ::: "r0");   /* level 9: the H interrupt samples the logic too */
    logic_frame();
    __asm__ volatile("stc sr,r0; or #0xF0,r0; ldc r0,sr" ::: "r0");
#elif defined(PROFT)
    { extern volatile u32 prof_clk, prof_t[16]; u32 t = *(volatile u32 *)((u32)&prof_clk | 0x20000000);
      logic_frame(); prof_t[0] += *(volatile u32 *)((u32)&prof_clk | 0x20000000) - t; prof_t[1]++; }
#else
    logic_frame();
#endif
    in_logic = 0;
}

static void map_pages(void)
{
    for (int i = 0; i < 256; i++) m68_page[i] = SD_P80;                   /* unmapped reads: 0xFF scratch */
    for (int i = 0; i < 16; i++) m68_page[i] = (u8 *)(CART + C_PRG + (i << 16));
    m68_page[0x80] = SD_P80; m68_page[0x90] = SD_G90; m68_page[0x91] = SD_G91; m68_page[0x92] = SD_G92;
    m68_page[0xF1] = SD_PF1; m68_page[0xFF] = SD_WRAM;
    m68_page[0x1F] = (u8 *)(CART + 0x5000);   /* V3.1: 0x1F0000 = the URA attract demos, V3.3: + the rebuilt Saturn frames (tools/ura/mkura.py, mkrom; V3.24: 0x4800 -> 0x5000, md.bin grew) */
}
void master_main(void)
{
    cpy(__hot_vma, __hot_lma, (__hot_end - __hot_vma + 3) & ~3);
    *(volatile u32 *)((u32)&hot_ready | 0x20000000) = 0x484F5421;
    map_pages(); gfx_used_init();
    fill(SD_WRAM, 0, 0x10000);
    fill(SD_G91, 0, 0x15840);
    fill(SD_P80, 0xFFFFFFFF, 0x200);
    for (int i = 0; i < 0x20; i++) SD_PF1[0x8000 + i] = 0xFF;
    for (int i = 0; i < 8; i++) { SD_PF1[0x9FF8 + i] = 0xFF; SD_PF1[0xC000 + i] = 0xFF; }
    SD_PF1[0x9FFF] = 0x77;                                                  /* Z80 ready */
    SD_PF1[0xC006] = 0; SD_PF1[0xC007] = 1;
    for (int i = 0; i < 128; i++) ee[i] = 0xFF;
    /* 68000 reset */
    C.s = 1; C.ipl = 7; C.a[7] = RL(0); C.ssp = C.a[7]; C.pc = RL(4); C.irq = 0;
    render_init(); ui_init();
    cpu_run();                                                              /* boot (RAM tests) up to the first idle */
    lframes++;
    render_snapshot();
#ifdef PROFS
    *(volatile u8 *)0x20004005 = 15;                    /* H interrupt every 16 lines */
    MARS_SYS_INTMSK |= 0x04;
#endif
#ifndef LOGICOFF
    *(volatile u32 *)((u32)&logic_on | 0x20000000) = 1;
#endif
    render_loop();
}
void slave_main(void) { while (*(volatile u32 *)((u32)&hot_ready | 0x20000000) != 0x484F5421) ; render_slave(); }
/* V3.13: the code of the last part of stage 8 and of the ending (gen x313.c, 1045 68000 instructions, ~37 KB) is in the
   ending image (image 19, slots 6-7 at 0x023F0000, a magic word first); it is mapped while render.c shows the ending.
   Reached before the switch (the first frame of scene 13): this logic frame ends here (as if the 68000 overran it),
   the next one resumes at the same instruction (up to 4 seconds, then the "NO CODE" screen) */
u32 x_extra3b(u32 pc);
static u16 x3wait;
extern const u32 x313_rng[], x313_nrng;          /* gen x313tab.c: its 68000 address ranges (bank 0) */
u32 x_extra3(u32 pc)
{
    u32 a = pc & 0xFFFFFF, in = 0;
    for (u32 i = 0; i < x313_nrng; i++) if (a >= x313_rng[2 * i] && a <= x313_rng[2 * i + 1]) { in = 1; break; }
    if (!in || ((SD_WRAM[0x7F88] & 15) < 12 && *(u16 *)(SD_WRAM + 0x6322) != 0x10)) return 0xFFFFFFFEu;   /* V3.16: + the map between stages 7 and 8 (mode 0x10) */   /* not ending code (other lookups probe here too), or not stage 8 */
    if (*(volatile u32 *)0x223F0000 != 0x58333133) {             /* cache-through */
        if (++x3wait < 240) { C.pc = pc; return 0xFFFFFFFF; }
        x3wait = 0; return 0xFFFFFFFEu;
    }
    x3wait = 0;
    return x_extra3b(pc);
}
