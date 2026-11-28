/* qsref: CPS1 QSound sound board (wofj) renderer: Z80 (Kabuki opcodes/data) + QSound PCM (16 voices, old MAME model).
   usage: qsref out.wav seconds "c0 c1 .. c14[@sec]" [more commands...]
   env: ROMDIR (tk2_qa.5k, tk2-q1..q4), LOG=file (register writes), RATE (24096) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "z80.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
extern int z80_opfetch;
static u8 rom[0x20000], op[0x8000], da[0x8000], ram1[0x1000], ram2[0x1000], *smp; static int bank, smp_len;
static u16 dh, dl, zpc; static FILE *qlog; static double now;
typedef struct { u32 bank; u16 addr, freq, loop, end, vol; int en; u32 step; int lv, rv; } Ch;
static Ch ch[16]; static int pan_tab[33];
static void qs_write(u8 a, u16 d)
{
    if (qlog) fprintf(qlog, "%.4f %02x %04x\n", now, a, d);
    if (a < 0x80) {
        int c = a >> 3, r = a & 7;
        switch (r) {
        case 0: ch[(c + 1) & 15].bank = (d & 0x7F) << 16; break;
        case 1: ch[c].addr = d; break;
        case 2: ch[c].freq = d; if (!d) ch[c].en = 0; break;
        case 3: ch[c].en = 1; ch[c].step = 0; break;
        case 4: ch[c].loop = d; break;
        case 5: ch[c].end = d; break;
        case 6: ch[c].vol = d; break;
        }
    } else if (a < 0x90) {
        int c = a & 15, p = (d & 0x3F) - 0x10; if (p > 0x20) p = 0x20; if (p < 0) p = 0;
        ch[c].rv = pan_tab[p]; ch[c].lv = pan_tab[0x20 - p];
    }
}
static u8 rd(void *u, u16 a)
{
    if (a < 0x8000) return z80_opfetch ? op[a] : da[a];
    if (a < 0xC000) { int b = bank; if (0x8000 + b * 0x4000 >= 0x20000) b = 0; return rom[0x8000 + b * 0x4000 + (a - 0x8000)]; }   /* file 0x8000+ = 0x10000+ (ROM_CONTINUE) */
    if (a < 0xD000) { if (getenv("RDLOG") && !z80_opfetch) { static int n; if (now > 0.99 && n++ < 60) fprintf(stderr, "R %04x=%02x t=%.3f pc=%04x\n", a, ram1[a - 0xC000], now, zpc); } return ram1[a - 0xC000]; }
    if (a == 0xD007) { static int k; if (getenv("RDLOG") && k++ < 5) fprintf(stderr, "D007 read pc=%04x t=%.3f\n", zpc, now); return 0x80; }
    if (a >= 0xF000) { if (getenv("RD2") && !z80_opfetch && now > 0.999) { static int n; if (zpc != 0xc1 && zpc != 0xc4 && n++ < 300) fprintf(stderr, "R2 %04x=%02x pc=%04x t=%.4f\n", a, ram2[a - 0xF000], zpc, now); } return ram2[a - 0xF000]; }
    return 0xFF;
}
static void wr(void *u, u16 a, u8 v)
{
    if (a >= 0xC000 && a < 0xD000) { ram1[a - 0xC000] = v; return; }
    if (a >= 0xF000) { ram2[a - 0xF000] = v; return; }
    if (a == 0xD000) dh = v; else if (a == 0xD001) dl = v; else if (a == 0xD002) qs_write(v, dh << 8 | dl); else if (a == 0xD003) bank = v & 15;
}
static u8 pin(z80 *z, u8 p) { return 0xFF; } static void pout(z80 *z, u8 p, u8 v) {}
static void mix(short *out, int n)
{
    for (int i = 0; i < n; i++) {
        int l = 0, r = 0;
        for (int c = 0; c < 16; c++) {
            Ch *h = &ch[c]; if (!h->en) continue;
            h->step += h->freq; int adv = h->step >> 12; h->step &= 0xFFF;
            for (; adv > 0; adv--) { h->addr++; if (h->addr >= h->end) { if (!h->loop) { h->en = 0; break; } h->addr = (h->end - h->loop) & 0xFFFF; } }
            if (!h->en) continue;
            int s = (signed char)smp[(h->bank | h->addr) % smp_len];
            l += (s * h->lv * h->vol) >> 14; r += (s * h->rv * h->vol) >> 14;
        }
        if (l > 32767) l = 32767; if (l < -32768) l = -32768; if (r > 32767) r = 32767; if (r < -32768) r = -32768;
        out[2 * i] = l; out[2 * i + 1] = r;
    }
}
static void load(const char *dir, const char *n, u8 *d, int len) { char p[512]; snprintf(p, sizeof p, "%s/%s", dir, n); FILE *f = fopen(p, "rb"); if (!f || fread(d, 1, len, f) != (size_t)len) { fprintf(stderr, "load %s\n", p); exit(1); } fclose(f); }
int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage\n"); return 1; }
    const char *dir = getenv("ROMDIR") ? getenv("ROMDIR") : ".";
    load(dir, "tk2_qa.5k", rom, 0x20000); load(".", "z80_op.bin", op, 0x8000); load(".", "z80_da.bin", da, 0x8000);
    smp_len = 0x200000; smp = malloc(smp_len);
    load(dir, "tk2-q1.1k", smp, 0x80000); load(dir, "tk2-q2.2k", smp + 0x80000, 0x80000); load(dir, "tk2-q3.3k", smp + 0x100000, 0x80000); load(dir, "tk2-q4.4k", smp + 0x180000, 0x80000);
    memset(ram1, 0xFF, sizeof ram1); memset(ram2, 0xFF, sizeof ram2);
    if (getenv("LOG")) qlog = fopen(getenv("LOG"), "w");
    for (int i = 0; i <= 32; i++) pan_tab[i] = (int)(256 / sqrt(32.0) * sqrt((double)i));
    int rate = getenv("RATE") ? atoi(getenv("RATE")) : 24096;
    double secs = atof(argv[2]);
    z80 z; memset(&z, 0, sizeof z); z80_init(&z); z.read_byte = rd; z.write_byte = wr; z.port_in = pin; z.port_out = pout;
    /* commands: "hex bytes[@sec]" */
    int nc = argc - 3; double *ct = calloc(nc + 1, sizeof(double)); u8 (*cb)[16] = calloc(nc + 1, 16);
    for (int i = 0; i < nc; i++) {
        char buf[256]; strncpy(buf, argv[3 + i], 255); buf[255] = 0; char *at = strchr(buf, '@'); ct[i] = at ? atof(at + 1) : 0.5; if (at) *at = 0;
        int k = 0; for (char *t = strtok(buf, " "); t && k < 15; t = strtok(NULL, " ")) cb[i][k++] = strtoul(t, 0, 16);
        for (; k < 15; k++) cb[i][k] = 0xFF;
    }
    long total = (long)(secs * rate); short *out = calloc(total * 2, sizeof(short));
    const double zclk = 8000000.0; double zc = 0; long pos = 0; int nexti = 0; double irq_t = 0;
    int pend = -1;
    for (long s = 0; s < total; s++) {
        now = (double)s / rate;
        /* commands into shared RAM (68000 side 0xF18000..: z80 0xC000..), when the last byte shows taken (0xFF) */
        if (ram1[0xFFF] == 0x77 && now > 0.2) { ram1[0xFFF] = 0xFF; ram1[0xFFD] = 0x88; ram1[0xFFE] = getenv("CFFE") ? strtoul(getenv("CFFE"), 0, 16) : 0; }   /* the 68000 answers the ready flag; 0x88 = sound on */
        if (pend < 0 && nexti < nc && now >= ct[nexti]) pend = nexti++;
        if (pend >= 0 && ram1[0x00F] == 0xFF) { for (int k = 0; k < 15; k++) ram1[k] = cb[pend][k]; ram1[0x00F] = 0; pend = -1; }
        zc += zclk / rate;
        while (zc > 0) {
            if (now >= irq_t) { z80_gen_int(&z, 0xFF); irq_t += 1.0 / 250; }
            unsigned long c0 = z.cyc; zpc = z.pc; if (getenv("PCT") && now >= atof(getenv("PCT")) && now < atof(getenv("PCT")) + 0.017) fprintf(stderr, "%04x ", z.pc); z80_step(&z);  zc -= (double)(z.cyc - c0);
        }
        mix(out + 2 * s, 1);
    }
    if (!strcmp(argv[1], "/dev/null")) return 0;
    FILE *f = fopen(argv[1], "wb");
    u32 db = total * 4, hdr[11] = { 0x46464952, 36 + db, 0x45564157, 0x20746D66, 16, 0x00020001, rate, rate * 4, 0x00100004, 0x61746164, db };
    fwrite(hdr, 4, 11, f); fwrite(out, 4, total, f); fclose(f);
    return 0;
}
