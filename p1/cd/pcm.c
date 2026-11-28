/* WoF 32xM: the arcade's QSound effects and voices on the Mega-CD RF5C164.
 * Every effect was rendered offline from the arcade sound program (snd/ref/qsref: Z80 + QSound, centred) and
 * stored as OKI ADPCM at 16 kHz (snd/mksfx.py), loaded from the CD data track (sub.c load_data):
 * sfx_tab[code] = { u32 address, u32 bytes, u32 loop byte offset (0 = none), u16 signal, u16 step x64 at the loop }.
 * 8 PCM channels, each with an 8 KB ring in wave RAM (ch * 0x2000); the timer IRQ (~3.9 ms) decodes ahead of the
 * play pointer.  The pan comes with the command (the arcade's position byte, 0 left .. 31 right).
 * Main -> sub: 16-bit commands (code 0-0x1EF, 0x1F0 + n = the arcade's 0xFF0n; pan << 9) in a ring of 4 words at
 * CMD_MAIN[6..13], write count at CMD_MAIN[14]; 0xF000 | level = effects volume 0-10. */
#include "sub.h"
#define PCM(r)   (*(vu8 *)(0xFF0001 + ((r) << 1)))
#define RING     0x1FFF
#define FXLEAD   640
extern McdRegs *mcd;
typedef struct { const u8 *p, *end; short g; u16 st; u8 nib, on, vol, cur; u16 wp, quiet; const u8 *lut; u8 kon, pad;   /* pcm_asm.s */
                 const u8 *lp; short lg; u16 lst; u16 code; u16 age; } Voice;
extern void dec_seg(Voice *w, vu8 *out, int cnt);
static Voice fx[8];
static u8 rd, ready;
const u8 *sfx_tab;
u32 dtab4[49 * 16];                                /* ADPCM: (step, code) -> delta << 16 | next step x64 */
static u8 fxlut[256];
static u8 chmask = 0xFF;                           /* PCM channel on/off (1 = off) */
static u8 lvl = 10;
static u16 agec;
static const short steps[49] = {16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552};
static const signed char sadj[8] = {-1,-1,-1,-1,2,4,6,8};
static const u8 lvv[11] = { 0, 25, 51, 76, 102, 127, 153, 178, 204, 229, 255 };
#define FXENV 0xFF                                  /* effects level at full volume (V1.8: was 0xC0; with the 9/8 sample gain below, +50%) */
static void chan_sel(u16 ch) { PCM(7) = 0xC0 | ch; }
static u32 rd32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
void pcm_init(void)
{
    u16 ch, i, b;
    for (i = 0; i < 49 * 16; i++) {
        u16 st = i >> 4, n = i & 15; short d = ((2 * (n & 7) + 1) * steps[st]) >> 3;
        short t = st + sadj[n & 7];
        dtab4[i] = ((u32)(u16)(n & 8 ? -d : d) << 16) | ((t < 0 ? 0 : t > 48 ? 48 : t) << 6);
    }
    for (b = 0; b < 256; b++) { short o = (short)(signed char)(b - 128); o = (short)(o * 9 / 8); fxlut[b] = o >= 0 ? 0x80 | (o > 0x7E ? 0x7E : o) : (o < -0x7F ? 0x7F : -o); }
    PCM(8) = 0xFF;                                     /* all channels off */
    for (b = 0; b < 16; b++) { PCM(7) = 0x80 | b; for (i = 0; i < 0x1000; i++) *(vu8 *)(0xFF2001 + (i << 1)) = 0; }
    for (ch = 0; ch < 8; ch++) {
        u16 base = ch << 13;
        PCM(7) = 0x80 | ((base + RING) >> 12); *(vu8 *)(0xFF2001 + (((base + RING) & 0xFFF) << 1)) = 0xFF;   /* loop marker */
        chan_sel(ch);
        PCM(0) = FXENV; PCM(1) = 0xFF;                 /* ENV, PAN */
        PCM(2) = 0xEF; PCM(3) = 0x03;                  /* FD 0x3EF: 16000 Hz */
        PCM(4) = 0; PCM(5) = base >> 8;                /* loop start */
        PCM(6) = base >> 8;                            /* start */
        Voice *w = &fx[ch];
        w->wp = 0; w->on = 0; w->kon = 0; w->lut = fxlut + 128; w->code = 0xFFFF;
    }
    chmask = 0xFF; PCM(8) = chmask;                    /* keyed on when an effect starts (pcm_service) */
    PCM(7) = 0x80;
    rd = mcd->CMD_MAIN[14];
    ready = 1;
}
/* pan 0 (left) .. 31 (right): RF5C164 PAN = right << 4 | left */
static u8 pan_reg(u16 p)
{
    static const u8 lv[32] = { 15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15, 15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0 };
    if (p > 31) p = 31;
    return (lv[31 - p] << 4) | lv[p];
}
static void stop_all(void) { u16 i; for (i = 0; i < 8; i++) { fx[i].on = 0; fx[i].code = 0xFFFF; } }
static void fx_cmd(u16 w)
{
    u16 c = w & 0x1FF, pan = (w >> 9) & 31, i, best = 0, bage = 0;
    if (c >= 0x1F0) {   /* 0xFF00 everything, 0xFF01 the effects; V3.17: 0x1FB (arcade FF02) the looping effects */
        if (c == 0x1F0 || c == 0x1F1) stop_all();
        else if (c == 0x1FB) for (i = 0; i < 8; i++) if (fx[i].lp) { fx[i].on = 0; fx[i].code = 0xFFFF; }
        return;
    }
    if (!sfx_tab) return;
    const u8 *e = sfx_tab + c * 16;
    u32 a = rd32(e), n = rd32(e + 4), lo = rd32(e + 8);
    if (!a || !n) return;
    /* the same effect again: its channel; else a free one; else the oldest */
    for (i = 0; i < 8; i++) if (fx[i].code == c && fx[i].on) { best = i; goto got; }
    for (i = 0; i < 8; i++) if (!fx[i].on && !fx[i].kon) { best = i; goto got; }
    for (i = 0; i < 8; i++) if (!fx[i].on) { best = i; goto got; }
    for (i = 0; i < 8; i++) { u16 ag = agec - fx[i].age; if (ag >= bage) { bage = ag; best = i; } }
got:;
    Voice *f = &fx[best];
    chan_sel(best); PCM(1) = pan_reg(pan);
    f->on = 0;
    f->p = (const u8 *)a; f->end = (const u8 *)a + n; f->nib = 0; f->g = 0; f->st = 0; f->lut = fxlut + 128; f->quiet = 0;
    f->lp = lo ? (const u8 *)a + lo : 0; f->lg = (short)((e[12] << 8) | e[13]); f->lst = (e[14] << 8) | e[15];
    f->code = c; f->age = agec++;
    f->on = 1;
}
/* decode n samples into channel ch's ring from w->wp (split at the 4 KB wave RAM banks, the ring end and a loop end) */
static void fill(Voice *w, u16 ch, u16 n)
{
    u16 base = ch << 13, wp = w->wp;
    while (n) {
        u16 a = base + wp, k = 0x1000 - (a & 0xFFF), r = RING - wp;
        if (k > r) k = r;
        if (k > n) k = n;
        if (w->lp && w->on) { u32 left = ((u32)(w->end - w->p) << 1) - w->nib; if (left && k > left) k = left; }
        PCM(7) = 0x80 | (a >> 12);
        dec_seg(w, (vu8 *)(0xFF2001 + ((a & 0xFFF) << 1)), k);
        if (!w->on && w->lp && w->code != 0xFFFF) { w->p = w->lp; w->nib = 0; w->g = w->lg; w->st = w->lst; w->on = 1; }   /* loop */
        if (!w->on) w->quiet += k;
        wp += k; if (wp == RING) wp = 0;
        n -= k;
    }
    w->wp = wp;
}
/* one PCM channel: key on at an effect start (ring primed), keep FXLEAD samples ahead, key off after the tail */
static void service(Voice *w, u16 ch, u16 lead, u16 cap)
{
    if (!w->kon) {
        if (!w->on) return;
        w->wp = 0; w->quiet = 0; fill(w, ch, cap);
        chmask &= ~(1 << ch); PCM(8) = chmask; w->kon = 1;
        return;
    }
    u16 base = ch << 13, hi, lo, p;
    do { hi = PCM(0x11 + (ch << 1)); lo = PCM(0x10 + (ch << 1)); } while (hi != PCM(0x11 + (ch << 1)));
    p = (((hi << 8) | lo) - base) & 0x1FFF;
    if (p >= RING) p = 0;
    u16 ahead = (w->wp + RING - p) % RING;
    if (ahead > lead + 64) { w->wp = p; ahead = 0; }   /* fell behind: restart at the play pointer */
    u16 n = ahead < lead ? lead - ahead : 0;
    if (n > cap) n = cap;                          /* spread a start over several ticks */
    if (n) fill(w, ch, n);
    if (!w->on && w->quiet >= lead + 256) { chmask |= 1 << ch; PCM(8) = chmask; w->kon = 0; w->code = 0xFFFF; }
}
static void set_vol(u8 v)
{
    u16 ch;
    lvl = v > 10 ? 10 : v;
    for (ch = 0; ch < 8; ch++) { chan_sel(ch); PCM(0) = (u16)(FXENV * lvv[lvl]) >> 8; }
}
void pcm_service(void)
{
    if (!ready) return;
    u8 wc = mcd->CMD_MAIN[14];
    while (rd != wc) {
        u16 w = ((u16)mcd->CMD_MAIN[6 + 2 * (rd & 3)] << 8) | mcd->CMD_MAIN[7 + 2 * (rd & 3)];
        if ((w & 0xF000) == 0xF000) set_vol(w & 15); else fx_cmd(w);
        rd++;
    }
    u16 ch;
    for (ch = 0; ch < 8; ch++) service(&fx[ch], ch, FXLEAD, 192);
}
