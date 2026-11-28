/* WoF 32xM - Mega Drive side: stage backgrounds (arcade scroll2 -> plane A, scroll3 -> plane B).
 * Adapted from the Dynasty Wars 32xM MD background (bg.c): each plane shows a 42x29 cell window of the scene map
 * (bg/conv.py + bg/pack.py: 4 palette lines, block maps), cells entering the window are written into the 64x32
 * name table and their tiles pulled into a reference-counted VRAM cache.
 * The scene data is in the cartridge, slot 5 (the scene bank), seen through the 1 MB window (0xA15104 = 2).
 * The camera comes from the master SH-2 when it asks for a frame-buffer flip (COMM2/4/6/14); the scroll registers
 * are written at the next vblank.  The SSF bank switch (COMM12) is done here too. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
typedef signed short s16; typedef signed long s32;
#define VDP_DATA  (*(volatile u16 *)0xC00000)
#define VDP_DATAL (*(volatile u32 *)0xC00000)
#define VDP_CTRL  (*(volatile u16 *)0xC00004)
#define VDP_CTRLL (*(volatile u32 *)0xC00004)
#define COMM(n)   (*(volatile u16 *)(0xA15120 + (n)))
#define VR_PLANE_A 0xC000
#define VR_PLANE_B 0xE000
#define VR_SAT     0xF000
#define VR_HSCROLL 0xF400
#define TILE_BG0   16
#define NBG        1712           /* tiles 16-1535 (0x0200-0xBFFF) + 1664-1791 (0xD000-0xDFFF, between the name tables) + 1984-2047 (0xF800-0xFFFF) */
#define MAXID      8191
#define WIN_W 42
#define WIN_H 29
static const u8 *BGBASE;   /* cart 0x3C0000 (scene image + 0xC0000) through the window; V3.20: or + 0xB0000 (a background over 256 KB) */

static inline void vdp_waddr(u16 a) { VDP_CTRLL = 0x40000000UL | ((u32)(a & 0x3FFF) << 16) | (a >> 14); }
static inline void vdp_reg(u16 r, u16 v) { VDP_CTRL = 0x8000 | (r << 8) | v; }
static inline u16 rd16(const u8 *p) { return ((u16)p[0] << 8) | p[1]; }
static inline u32 rd32(const u8 *p) { return ((u32)rd16(p) << 16) | rd16(p + 2); }
static inline __attribute__((always_inline)) u32 mulu16(u16 a, u16 b) { u32 r = a; __asm__("mulu.w %1,%0" : "+d"(r) : "dm"(b)); return r; }

/* ---- tile cache ---- */
static const u32 *bg_tiles; static const u8 *bg_tline;
static u16 id2slot[MAXID + 1], slot2id[NBG], ref[NBG], fq[2048];
static u16 fq_head, fq_tail, never_used;
u16 cache_full, cache_loads;
static void cache_reset(void)
{
    u16 i;
    for (i = 0; i <= MAXID; i++) id2slot[i] = 0;
    for (i = 0; i < NBG; i++) { slot2id[i] = 0; ref[i] = 0; }
    fq_head = fq_tail = never_used = 0;
}
static u16 alloc_slot(void)
{
    if (never_used < NBG) return never_used++;
    while (fq_head != fq_tail) {
        u16 s = fq[fq_head]; fq_head = (fq_head + 1) & 2047;
        ref[s] &= 0x7FFF;
        if (ref[s] == 0) {
            u16 old = slot2id[s];
            if (old && id2slot[old] == s + 1) id2slot[old] = 0;
            return s;
        }
    }
    cache_full++;
    return 0xFFFF;
}
static inline u16 slot_tile(u16 s) { return s < 1520 ? TILE_BG0 + s : s < 1648 ? 1664 - 1520 + s : 1984 - 1648 + s; }
static void upload_tile(u16 vtile, u16 id)
{
    const u32 *src = bg_tiles + ((u32)(id - 1) << 3);
    vdp_waddr(vtile << 5);
    VDP_DATAL = src[0]; VDP_DATAL = src[1]; VDP_DATAL = src[2]; VDP_DATAL = src[3];
    VDP_DATAL = src[4]; VDP_DATAL = src[5]; VDP_DATAL = src[6]; VDP_DATAL = src[7];
}
static u16 cache_acquire(u16 id)
{
    u16 s1 = id2slot[id], s;
    if (s1) s = s1 - 1;
    else {
        s = alloc_slot();
        if (s == 0xFFFF) return 0;
        id2slot[id] = s + 1; slot2id[s] = id;
        upload_tile(slot_tile(s), id);
        cache_loads++;
    }
    ref[s]++;
    return slot_tile(s);
}
static void cache_release(u16 id)
{
    u16 s1 = id2slot[id];
    if (!s1) return;
    u16 s = s1 - 1, r = ref[s] & 0x7FFF;
    if (!r) return;
    r--;
    if (r == 0 && !(ref[s] & 0x8000)) { fq[fq_tail] = s; fq_tail = (fq_tail + 1) & 2047; ref[s] = 0x8000; }
    else ref[s] = (ref[s] & 0x8000) | r;
}

/* ---- planes ---- */
typedef struct { const u16 *bmap, *blk; s16 x0, y0; u16 w, h, bs, bm, nby, vram, ring; s16 cx0, cy0; u16 valid, has; } BgPlane;
static BgPlane planeA, planeB;
static u16 shad[2][32][64];                     /* map entry shown in each name table cell */
#define SHD(p, x, y) shad[(p) == &planeB][(y) & 31][(x) & 63]
static inline __attribute__((always_inline)) u16 mcell(const BgPlane *p, s16 x, s16 y)
{
    if ((u16)x >= p->w || (u16)y >= p->h) return 0;
    u16 b = p->bmap[mulu16((u16)x >> p->bs, p->nby) + ((u16)y >> p->bs)];
    return p->blk[((u32)b << (p->bs << 1)) + (((u16)y & p->bm) << p->bs) + ((u16)x & p->bm)];
}
static inline u16 acquire(u16 e)
{
    u16 id = e & 0x1FFF;
    if (!id || id > MAXID) return 0;
    u16 t = cache_acquire(id);
    if (!t) return 0;
    return ((u16)bg_tline[id - 1] << 13) | (((e >> 14) & 1) << 12) | (((e >> 13) & 1) << 11) | t;   /* line, vflip, hflip, tile */
}
static inline void release(u16 e) { u16 id = e & 0x1FFF; if (!(e & 0x8000) && id && id <= MAXID) cache_release(id); }   /* bit 15: never got a tile (V3.17) */
static u16 misses;                               /* V3.17: cells left blank because the tile cache was full (retried) */
/* V3.24: stage 8 breakable scroll3 cells the 32X reported broken (sh2/render.c brk_track; COMM8 0x2000 | show << 12 |
   (32-pixel column & 127) << 5 | (row & 31)): blank in plane B while listed */
static u16 brk_n, brk_k[32];
static __attribute__((noinline)) int brk_hidden(const BgPlane *p, s16 x, s16 y)
{
    u16 k = (((u16)((p->x0 + x) >> 2) & 127) << 5) | ((u16)((p->y0 + y) >> 2) & 31), i;
    for (i = 0; i < brk_n; i++) if (brk_k[i] == k) return 1;
    return 0;
}
static void write_run(u16 addr, const u16 *buf, u16 n, u16 inc)
{
    vdp_reg(15, inc);
    vdp_waddr(addr);
    while (n--) VDP_DATA = *buf++;
    vdp_reg(15, 2);
}
static void put_column(BgPlane *p, s16 x, s16 y0, u16 n, u16 *buf)
{
    u16 i; s16 y = y0;
    for (i = 0; i < n; i++, y++) { u16 e = mcell(p, x, y); if (brk_n && p == &planeB && brk_hidden(p, x, y)) e = 0; buf[i] = acquire(e); if (!buf[i] && (e & 0x1FFF)) { e |= 0x8000; misses++; } SHD(p, x, y) = e; }
    u16 px = x & 63, py = y0 & 31;
    u16 first = 32 - py; if (first > n) first = n;
    write_run(p->vram + (py << 7) + (px << 1), buf, first, 128);
    if (first < n) write_run(p->vram + (px << 1), buf + first, n - first, 128);
}
static void drop_column(BgPlane *p, s16 x, s16 y0, u16 n)
{
    u16 i; s16 y = y0;
    for (i = 0; i < n; i++, y++) { release(SHD(p, x, y)); SHD(p, x, y) = 0; }
}
static void put_row(BgPlane *p, s16 y, s16 x0, u16 n, u16 *buf)
{
    u16 i; s16 x = x0;
    for (i = 0; i < n; i++, x++) { u16 e = mcell(p, x, y); if (brk_n && p == &planeB && brk_hidden(p, x, y)) e = 0; buf[i] = acquire(e); if (!buf[i] && (e & 0x1FFF)) { e |= 0x8000; misses++; } SHD(p, x, y) = e; }
    u16 px = x0 & 63, py = y & 31;
    u16 first = 64 - px; if (first > n) first = n;
    write_run(p->vram + (py << 7) + (px << 1), buf, first, 2);
    if (first < n) write_run(p->vram + (py << 7), buf + first, n - first, 2);
}
static void drop_row(BgPlane *p, s16 y, s16 x0, u16 n)
{
    u16 i; s16 x = x0;
    for (i = 0; i < n; i++, x++) { release(SHD(p, x, y)); SHD(p, x, y) = 0; }
}
static void plane_drop(BgPlane *p)
{
    s16 i;
    if (!p->valid) return;
    for (i = 0; i < WIN_W; i++) drop_column(p, p->cx0 + i, p->cy0, WIN_H);
    p->valid = 0;
}
static void set_camera(BgPlane *p, s16 cx, s16 cy)
{
    u16 tmp[64];
    cx >>= 3; cy >>= 3;
    if (!p->valid || cx - p->cx0 > WIN_W || p->cx0 - cx > WIN_W || cy - p->cy0 > WIN_H || p->cy0 - cy > WIN_H) {
        s16 i;
        plane_drop(p);
        p->cx0 = cx; p->cy0 = cy;
        for (i = 0; i < WIN_W; i++) put_column(p, cx + i, cy, WIN_H, tmp);
        p->valid = 1;
        return;
    }
    while (p->cx0 < cx) { drop_column(p, p->cx0, p->cy0, WIN_H); p->cx0++; put_column(p, p->cx0 + WIN_W - 1, p->cy0, WIN_H, tmp); }
    while (p->cx0 > cx) { drop_column(p, p->cx0 + WIN_W - 1, p->cy0, WIN_H); p->cx0--; put_column(p, p->cx0, p->cy0, WIN_H, tmp); }
    while (p->cy0 < cy) { drop_row(p, p->cy0, p->cx0, WIN_W); p->cy0++; put_row(p, p->cy0 + WIN_H - 1, p->cx0, WIN_W, tmp); }
    while (p->cy0 > cy) { drop_row(p, p->cy0 + WIN_H - 1, p->cx0, WIN_W); p->cy0--; put_row(p, p->cy0, p->cx0, WIN_W, tmp); }
}
/* V3.17: cells that got no tile (cache full, e.g. walking back through a busy part) are tried again once tiles are freed
   (they stayed blank: plane B showed through plane A as stripes) */
static void retry_misses(BgPlane *p)
{
    s16 x, y; u16 left = 0;
    for (y = p->cy0; y < p->cy0 + WIN_H; y++)
        for (x = p->cx0; x < p->cx0 + WIN_W; x++) {
            u16 e = SHD(p, x, y);
            if (!(e & 0x8000)) continue;
            u16 t = acquire(e & 0x7FFF);
            if (!t) { left++; continue; }
            SHD(p, x, y) = e & 0x7FFF;
            vdp_waddr(p->vram + ((y & 31) << 7) + ((x & 63) << 1)); VDP_DATA = t;
        }
    misses += left;
}
static __attribute__((noinline)) void brk_set(u16 w)
{
    u16 k = w & 0xFFF, i, tmp[4];
    for (i = 0; i < brk_n && brk_k[i] != k; i++) ;
    if (w & 0x1000) { if (i == brk_n) return; brk_k[i] = brk_k[--brk_n]; }
    else { if (i < brk_n || brk_n >= 32) return; brk_k[brk_n++] = k; }
    BgPlane *p = &planeB; s16 x, y, n;
    if (!p->has || !p->valid) return;
    for (y = p->cy0; y < p->cy0 + WIN_H && ((u16)((p->y0 + y) >> 2) & 31) != (k & 31); y++) ;
    for (n = 0; n < 4 && y + n < p->cy0 + WIN_H && ((u16)((p->y0 + y + n) >> 2) & 31) == (k & 31); n++) ;
    if (!n) return;
    for (x = p->cx0; x < p->cx0 + WIN_W; x++)   /* the cell's 4 columns x (up to) 4 rows in the window: again, with the list */
        if (((u16)((p->x0 + x) >> 2) & 127) == (k >> 5)) { drop_column(p, x, y, n); put_column(p, x, y, n, tmp); }
}
static void clear_planes(void)
{
    u16 i;
    vdp_waddr(VR_PLANE_A);
    for (i = 0; i < 0x1000 / 4; i++) VDP_DATAL = 0;
    vdp_waddr(VR_PLANE_B);
    for (i = 0; i < 0x1000 / 4; i++) VDP_DATAL = 0;
    for (i = 0; i < 32 * 64; i++) { shad[0][0][i] = 0; shad[1][0][i] = 0; }
}
static void plane_init(BgPlane *p, u32 off, u16 vram, u16 ring)
{
    p->valid = 0; p->vram = vram; p->ring = ring;
    if (!off) { p->has = 0; return; }
    const u8 *h = BGBASE + off;
    p->x0 = (s16)rd16(h); p->y0 = (s16)rd16(h + 2); p->w = rd16(h + 4); p->h = rd16(h + 6);
    p->bs = rd16(h + 8); p->bm = (1 << p->bs) - 1; p->nby = rd16(h + 12);
    p->bmap = (const u16 *)(BGBASE + rd32(h + 16)); p->blk = (const u16 *)(BGBASE + rd32(h + 20));
    p->has = 1;
}

/* ---- scene ---- */
static u16 bg_ok, bg_shown;
static void bg_reload(void)
{
    u16 i;
    BGBASE = (const u8 *)0x9C0000;
    if (rd32(BGBASE) != 0x57424731 && rd32((const u8 *)0x9B0000) == 0x57424731) BGBASE = (const u8 *)0x9B0000;
    bg_ok = rd32(BGBASE) == 0x57424731;          /* 'WBG1' */
    bg_shown = 0;
    clear_planes(); cache_reset(); brk_n = 0;
    planeA.valid = planeB.valid = 0; planeA.has = planeB.has = 0;
    if (!bg_ok) return;
    bg_tiles = (const u32 *)(BGBASE + rd32(BGBASE + 8)); bg_tline = BGBASE + rd32(BGBASE + 12);
    plane_init(&planeA, rd32(BGBASE + 16), VR_PLANE_A, 1024);
    plane_init(&planeB, rd32(BGBASE + 20), VR_PLANE_B, 2048);
    VDP_CTRLL = 0xC0000000UL;                      /* CRAM 0: the 4 lines (colour 0 = backdrop black) */
    for (i = 0; i < 64; i++) VDP_DATA = (i & 15) ? rd16(BGBASE + 0x18 + i * 2) : 0;
}
/* plane camera: map-relative pixel of the screen's top left (screen x 0 = arcade x 96, y 0 = arcade y 16) */
static s16 cam_x(const BgPlane *p, u16 sx) { return (s16)(sx + 96) - (p->x0 << 3); }
static s16 cam_y(const BgPlane *p, u16 sy)
{
    s16 y = (s16)(((sy + 16) & (p->ring - 1)) - (p->y0 << 3));
    if (y < 0) y += p->ring;
    if (y > (s16)(p->ring - 224)) y -= p->ring;
    return y;
}
static volatile u16 sc_hA, sc_hB, sc_vA, sc_vB, sc_pend;
static u16 sc_swap, vdp_swap;                  /* V3.18: scroll3 over scroll2: plane A shows the scroll3 name table (VDP regs 2 / 4 swapped) */
extern void bank_switch(u16 image);           /* boot.s */
extern void snd_start(void), snd_poll(void), snd_cmd(u16 w);   /* snd.c */

/* V3.9: players 2 and 3 from port 2: a Sega Team Player (multitap: its ports B, C = players 2, 3) or a plain pad (player 2).
   Called from the vblank (md/boot.s) after port 1.  To the 32X in COMM10, one player per vblank:
   bit 14 = player 3, bit 13 = pad present, bits 0-11 as COMM0 (0 U 1 D 2 L 3 R 4 A 5 B 6 C 7 START 8 X 9 Y 10 Z 11 MODE).
   Bit 15 stays 0 (COMM10 also carries the bank-switch handshake 0xA55A / 0xFFFE). */
#define P2D (*(volatile u8 *)0xA10005)
#define P2C (*(volatile u8 *)0xA1000B)
static u16 pext[2]; static u8 palt;
static void pdly(void) { __asm__ volatile("nop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"); }
static u16 pmap(u8 n0, u8 n1, u8 n2, int six)      /* nibbles (active low): R L D U, START A C B, MODE X Y Z */
{
    u8 a = ~n0 & 15, b = ~n1 & 15, c = six ? ~n2 & 15 : 0;
    u16 r = a;
    if (b & 4) r |= 0x10; if (b & 1) r |= 0x20; if (b & 2) r |= 0x40; if (b & 8) r |= 0x80;
    if (c & 1) r |= 0x400; if (c & 2) r |= 0x200; if (c & 4) r |= 0x100; if (c & 8) r |= 0x800;
    return r;
}
static int tp_nib(volatile u8 *d, u8 *tr)           /* next nibble: toggle TR, wait for TL to follow */
{
    *tr ^= 0x20; *d = *tr;
    for (int k = 0; k < 64; k++) { u8 v = *d; if (((v >> 4) & 1) == (*tr >> 5)) return v & 15; }
    return -1;
}
/* V3.11: a Team Player on port d/c?  out[k] = port k's buttons | 0x2000 (present) | 0x8000 (6 buttons), 0 = nothing there */
static int tp_read(volatile u8 *d, volatile u8 *c, u16 *out)
{
    *c = 0x60; *d = 0x60; pdly(); u8 i0 = *d & 15;
    *d = 0x20; pdly(); u8 i1 = *d & 15;
    if (i0 != 3 || i1 != 15) return 0;
    u8 tr = 0x20, ty[4]; int ok = 1;
    for (int k = 0; k < 4; k++) out[k] = 0;
    if (tp_nib(d, &tr) < 0 || tp_nib(d, &tr) < 0) ok = 0;
    for (int k = 0; k < 4 && ok; k++) { int v = tp_nib(d, &tr); if (v < 0) ok = 0; else ty[k] = v; }
    for (int k = 0; k < 4 && ok; k++) {
        if (ty[k] == 15) continue;                       /* nothing on this port */
        if (ty[k] > 1) break;                            /* a mouse etc.: stop */
        int n0 = tp_nib(d, &tr), n1 = tp_nib(d, &tr), n2 = ty[k] ? tp_nib(d, &tr) : 15;
        if (n0 < 0 || n1 < 0 || n2 < 0) break;
        out[k] = pmap(n0, n1, n2, ty[k]) | 0x2000 | (ty[k] ? 0x8000 : 0);
    }
    *d = 0x60;
    return 1;
}
/* V3.11: a Team Player on port 1 (PicoDrive on RetroArch polls 4 pads only for "input1 = team player"): its ports A, B, C =
   players 1, 2, 3 (COMM0 rewritten after the port-1 pad read in boot.s); else port 2: a Team Player (ports B, C = players
   2, 3; on PicoDrive port A repeats player 1's pad) or a plain pad (player 2) */
u8 tp1;                                             /* boot.s: port 1 is a Team Player (COMM0 written here) */
void pads_ext(void)
{
    u16 t[4];
    tp1 = 0;
    if (tp_read((volatile u8 *)0xA10003, (volatile u8 *)0xA10009, t)) {
        tp1 = 1;
        *(volatile u16 *)0xA15120 = (t[0] & 0x0FFF) | (t[0] & 0x8000);
        pext[0] = t[1] & 0x2FFF; pext[1] = t[2] & 0x2FFF;
        *(volatile u8 *)0xA10009 = 0x40; *(volatile u8 *)0xA10003 = 0x40;   /* port 1 back to the pad read (TH output) */
    } else {
        *(volatile u8 *)0xA10009 = 0x40; *(volatile u8 *)0xA10003 = 0x40;
        if (tp_read(&P2D, &P2C, t)) { pext[0] = t[1] & 0x2FFF; pext[1] = t[2] & 0x2FFF; }
        else {                                       /* a plain pad (3 or 6 buttons) */
            P2C = 0x40; P2D = 0x40; pdly(); u8 d0 = P2D;              /* ?1CBRLDU */
            P2D = 0x00; pdly(); u8 d1 = P2D;                           /* ?0SA00DU */
            P2D = 0x40; pdly(); P2D = 0x00; pdly(); P2D = 0x40; pdly(); P2D = 0x00; pdly();
            u8 d3 = P2D; P2D = 0x40; pdly(); u8 d4 = P2D;              /* 0000 on a 6-button pad, then ?1CBMXYZ */
            P2D = 0x00; pdly(); P2D = 0x40;
            int present = (d1 & 0x0C) == 0;                            /* TH=0: L and R read 0 on a pad */
            u8 n0 = d0 & 15, n1 = (u8)(((d1 >> 2) & 0x0C) | ((d0 >> 4) & 3));   /* START A from d1 bits 5,4; C B from d0 bits 5,4 */
            int six = (d3 & 15) == 0;
            pext[0] = present ? pmap(n0, n1, d4 & 15, six) | 0x2000 : 0; pext[1] = 0;
        }
    }
    palt ^= 1;
    *(volatile u16 *)0xA1512A = (u16)(palt << 14) | (pext[palt] & 0x3FFF);
}

void md_main(void)
{
    u16 last = 0xFFFF;
    *(volatile u8 *)0xA15105 = 3;                   /* 1 MB window 0x900000 = cart 0x300000-0x3FFFFF (scene image, slots 6-7) */
    vdp_reg(2, VR_PLANE_A >> 10); vdp_reg(4, VR_PLANE_B >> 13); vdp_reg(5, VR_SAT >> 9); vdp_reg(13, VR_HSCROLL >> 10);
    vdp_reg(16, 0x01); vdp_reg(11, 0x00); vdp_reg(7, 0x00);
    vdp_reg(12, 0x81);
    bg_reload();
    snd_start();
    u16 pend = 0, pseq = 0;
    for (;;) {
        { u16 am = COMM(8); if ((am & 0xC000) == 0x4000) { COMM(8) = 0; snd_cmd(am); } else if ((am & 0xE000) == 0x2000) { COMM(8) = 0; brk_set(am); } }   /* arcade sound command from the 32X */
        snd_poll();
        u16 r = COMM(12);
        if (r & 0x8000) {   /* V3.11: only the slot-5 character bank changed (a player joined): the planes stay */
            static u16 img_last1; u16 img1 = (r & 0xFF) + 1;          /* image + 1 (0 = none yet: bss) */
            bank_switch(r & 0x7FFF); COMM(12) = 0;
            if (img1 != img_last1) { bg_reload(); last = 0xFFFF; pend = 0; }
            img_last1 = img1;
        }
        /* the 32X shows the frame this camera was prepared for: write the scroll now (we are in that vblank).
           V3.7: or a later frame (the planes took longer than a frame to prepare, e.g. a scroll3 jump to a new
           part of the map): write it at once instead of waiting until the 4-bit sequence comes round again
           (the planes then stood still for 16 frames at a time while the sprites moved on) */
        if (pend && ((COMM(6) >> 12) - pseq & 15) <= 13) {
            if (sc_swap != vdp_swap) {
                vdp_swap = sc_swap;
                if (sc_swap) { vdp_reg(2, VR_PLANE_B >> 10); vdp_reg(4, VR_PLANE_A >> 13); }
                else { vdp_reg(2, VR_PLANE_A >> 10); vdp_reg(4, VR_PLANE_B >> 13); }
            }
            if (!sc_swap) {
                vdp_waddr(VR_HSCROLL); VDP_DATA = sc_hA & 0x3FF; VDP_DATA = sc_hB & 0x3FF;
                VDP_CTRLL = 0x40000010UL; VDP_DATA = sc_vA & 0x3FF; VDP_DATA = sc_vB & 0x3FF;
            } else {
                vdp_waddr(VR_HSCROLL); VDP_DATA = sc_hB & 0x3FF; VDP_DATA = sc_hA & 0x3FF;
                VDP_CTRLL = 0x40000010UL; VDP_DATA = sc_vB & 0x3FF; VDP_DATA = sc_vA & 0x3FF;
            }
            pend = 0;
        }
        if (pend) continue;
        u16 c = COMM(2);
        if (c == last) continue;
        last = c;
        if (!(c & 0x8000) || !bg_ok) {
            if (bg_shown) { plane_drop(&planeA); plane_drop(&planeB); clear_planes(); bg_shown = 0; }
            continue;
        }
        u16 s2x = COMM(4), s2y = COMM(6) & 0x7FF, s3x = COMM(14), s3y = c & 0x7FF;
        s16 ax = 0, ay = 0, bx = 0, by = 0;
        if (planeA.has) { ax = cam_x(&planeA, s2x); ay = cam_y(&planeA, s2y); set_camera(&planeA, ax, ay); }
        if (planeB.has) { bx = cam_x(&planeB, s3x); by = cam_y(&planeB, s3y); set_camera(&planeB, bx, by); }
        if (misses && (fq_head != fq_tail || never_used < NBG)) { misses = 0; if (planeA.has) retry_misses(&planeA); if (planeB.has) retry_misses(&planeB); }   /* V3.18: only when a slot is free (the scan is slow) */
        bg_shown = 1;
        sc_hA = -ax; sc_hB = -bx; sc_vA = ay; sc_vB = by;
        sc_swap = (COMM(6) >> 11) & 1;
        pseq = (c >> 11) & 15; pend = 1;
    }
}
