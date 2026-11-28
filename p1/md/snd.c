/* WoF 32xM sound (Mega-CD, cartridge mode 1): the sub-CPU program (cd/) plays the music from the CD audio tracks
 * (the Saturn version's CD music, MSU-MD style commands with loop points) and the arcade's effects / voices on the
 * PCM chip (rendered from the arcade sound program, loaded from the CD data track).
 * The 32X sends the arcade's sound commands through COMM8: 0x4000 | pan << 9 | code (code 0-0x1EF, 0x1F0 + n = the
 * arcade's 0xFF0n, 0x1FC music volume / 0x1FD effects volume with the level 0-10 in the pan bits). */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
#define R8(a)  (*(volatile u8 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R32(a) (*(volatile u32 *)(a))
#include "mus_tab.h"          /* tools/mkmus.py: mus_tab[code - 0x60] = { track, mode (0 once, 1 loop from the start, 2 loop start..end), start, end } */
extern const u8 sub_bin[], sub_bin_end[];
static u16 snd_state;               /* 0 none, 1 starting, 2 ready */
static u8 ring_w;
void snd_start(void)
{
    if (R8(0xA10001) & 0x20) return;                    /* no Mega-CD (version register: DISK) */
    R8(0xA12001) = 2;                                   /* sub CPU: reset + bus request */
    { u32 k = 0; while (!(R8(0xA12001) & 2) && ++k < 100000); }
    R8(0xA12002) = 0;                                   /* PRG-RAM write protect off */
    R8(0xA12003) = 0;                                   /* PRG-RAM bank 0 */
    { const u16 *s = (const u16 *)sub_bin; volatile u16 *d = (volatile u16 *)0x420000;
      while (s < (const u16 *)sub_bin_end) *d++ = *s++; }
    { u16 i; for (i = 0; i < 16; i++) R8(0xA12010 + i) = 0; }
    R8(0xA12003) = 2;                                   /* 2M Word RAM to the sub CPU (DMNA): effect data */
    R8(0xA12001) = 1;                                   /* run */
    ring_w = 0;
    snd_state = 1;
}
static void msu_cmd(u16 cmd, u32 arg)
{
    { u32 k = 0; while (R8(0xA12020) != 0 && ++k < 20000); }  /* sub CPU waiting for a command (SUB_STAT_READY) */
    R16(0xA12010) = cmd;
    R32(0xA12012) = arg;
    R8(0xA1201F) = R8(0xA1201F) + 1;
}
static void fx_push(u16 w)
{
    R8(0xA12016 + 2 * (ring_w & 3)) = w >> 8; R8(0xA12017 + 2 * (ring_w & 3)) = w;
    ring_w++;
    R8(0xA1201E) = ring_w;
}
static void opt_reply(void);
volatile u8 snd_dbg[34];             /* the sub CPU's status registers (CMD_SUB 0xA12020..), for debugging */
void snd_poll(void)
{
    { u16 i; for (i = 0; i < 16; i++) snd_dbg[i] = R8(0xA12020 + i); for (i = 0; i < 16; i++) snd_dbg[16 + i] = R8(0xA12010 + i); snd_dbg[32] = snd_state; snd_dbg[33]++; }
    if (snd_state == 1 && R8(0xA12020) == 0 && (R8(0xA12022) & 0x80)) snd_state = 2;   /* sub ready (data loaded, or failed: music only) */
    opt_reply();
}
/* saved options (Mega-CD backup RAM, cd/bram.c): the 32X asks with 0x1F2; the answer goes back through COMM8
   (0x8000 | bits 0-8, then 0xA000 | bits 9-17; 0x9000 = nothing saved). 0x1F3/0x1F4/0x1F6/0x1F7: 5 bits each, then save */
static u8 want_load, ld_ph; static u32 sv;
static void opt_reply(void)
{
    if (!want_load || R16(0xA15128) != 0) return;
    if (snd_state == 1) return;                                           /* the sub CPU is still loading */
    if (snd_state == 0 || R8(0xA1202C) != 0x5A) { R16(0xA15128) = 0x9000; want_load = 0; return; }
    { u32 v = (u32)R8(0xA1202D) << 16 | (u16)R8(0xA1202E) << 8 | R8(0xA1202F);
      if (!ld_ph) { R16(0xA15128) = 0x8000 | (v & 0x1FF); ld_ph = 1; }
      else { R16(0xA15128) = 0xA000 | ((v >> 9) & 0xFFF); want_load = 0; } }   /* V3.7: bits 9-20 (EX at 18) */
}
static const u8 lv[11] = { 0, 25, 51, 76, 102, 127, 153, 178, 204, 229, 255 };
void snd_cmd(u16 w)
{
    u16 c = w & 0x1FF, a = (w >> 9) & 31;
    if (c == 0x1F2) { want_load = 1; ld_ph = 0; return; }
    if (snd_state != 2) return;
    if (c == 0x1F3) { sv = a; return; }
    if (c == 0x1F4) { sv |= (u32)a << 5; return; }
    if (c == 0x1F6) { sv |= (u32)a << 10; return; }
    if (c == 0x1F7) { sv |= (u32)a << 15; msu_cmd(0x3000, sv); return; }
#ifdef SNDTEST
    { static u8 once; if (once) return; once = 1; w = c = SNDTEST; }
#endif
    if (c >= 0x60 && c <= 0x87) {
        const struct mus *m = &mus_tab[c - 0x60];
        if (!m->track) return;
        if (m->mode == 2) msu_cmd(0x1C00 | m->track, ((u32)m->start << 16) | m->end);
        else msu_cmd((m->mode ? 0x1200 : 0x1100) | m->track, 0);
        return;
    }
    if (c == 0x1FC) { msu_cmd(0x1500 | lv[a > 10 ? 10 : a], 0); return; }        /* music volume */
    if (c == 0x1FD) { fx_push(0xF000 | (a > 10 ? 10 : a)); return; }               /* effects volume */
    if (c == 0x1F0 || c == 0x1F5) msu_cmd(0x1300, 0);                              /* 0xFF00 / 0xFF05: the music stops */
    if (c == 0x1F8) { msu_cmd(0x1300, 0); return; }                                 /* sound test: music pause */
    if (c == 0x1F9) { msu_cmd(0x1400, 0); return; }                                 /* sound test: music resume */
    if (c >= 0x1F0 && c != 0x1F0 && c != 0x1F1 && c != 0x1FB) return;   /* V3.17: 0x1FB the looping effects off */
    fx_push(w & 0x3FFF);
}
