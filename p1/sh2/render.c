/* WoF 32xM P1 v0.1 - 32X renderer: sprites + scroll1 (text / HUD layer), CPS-B layer order.
 * Backgrounds (scroll2/3) will be drawn by the Mega Drive (not yet).
 * The arcade screen is 384x224 (x 64-447, y 16-239); the 32X shows x 96-415 (32 px cut on each side).
 * Packets: the vblank interrupt (master) copies the sprite list, the layer registers and the palette
 * colours into the packet the renderer is not using; the master then gives the bottom part of the
 * picture to the slave and draws the top itself, and asks for the flip.  The CRAM is written in the
 * vblank of the flip. */
#include "rt.h"
#include "mars.h"
#include "layout.h"
#include "render.h"
#include "font.h"
#include "ui.h"

#define CT(p) ((volatile __typeof__(*(p)) *)((u32)(p) | 0x20000000))
#define SCR_W 320
#ifndef PUNCHV
#define PUNCHV 0
#endif
#define SCR_H 224
#define XOFS 96          /* arcade x of the 32X's left edge (default; menus pick their own, pk.xo) */
#define YOFS 16
#define FB  ((volatile u8 *)0x24000200)
#define OVR ((volatile u8 *)0x24020200)
#define R1 __attribute__((section(".r1"), aligned(4)))
#define R2 __attribute__((section(".r2"), aligned(4)))

extern u16 io_cpsa[0x20], io_cpsb[0x20]; extern u16 pal_live[];
extern volatile int reset_req; void game_reset(void);
extern volatile u32 mdirt[6]; extern volatile u32 pal_serial, lframes, vcount, gfx_bad, gfx_bad_a, snd_count, logic_missed, dbg_bad;
extern void cache_purge(void);

/* ---- packets ---- */
/* scroll1 cell idx of map m; the 0x914000 map's columns 48-63 live in S1SIDE (see main.c gfx_ok) */
#define G914 ((const u16 *)(SD_G91 + 0x4000))
static inline const u16 *S1P(const u16 *m, u32 idx) { return m == G914 && idx - 0x600u < 0x200u ? (const u16 *)S1SIDE + (idx - 0x600) * 2 : m + idx * 2; }
typedef struct { u32 serial, palser, s1base, s2base, s3base; u16 nspr, lctl, s1x, s1y, s2x, s2y, s3x, s3y, bgon, img; s16 xo; u16 pm[4]; s16 dxo, dbx, dy0, dy1, dtr; u32 dpm; u16 fen, sq, sm, mp; } pk_t;   /* fen: stage 8 fence drawn; sq: the ending's throne room, side sprites moved in by this */   /* dtr: the dialog box's right column moved left by this (box ends 2 px from the right edge) */   /* dpm: palettes of the dialog portrait */
static u16 pk_spr[2][256 * 4] R1;
__attribute__((section(".hottext"))) static int dlg_spr(const pk_t *h, const u16 *t);
static u16 pk_col[2][0x400] R2;          /* pages 0 (sprites) and 1 (scroll1) as 32X colours */
static pk_t pk[2];
static volatile u32 pk_seq; static volatile int pk_last = 1, pk_draw, pk_want = 1;   /* pk_want: the renderer will take the next snapshot */
static u8 lut[0x800] __attribute__((section(".h1"), aligned(4)));   /* CPS colour entry (pages 0-3) -> CRAM slot for the frame being drawn */
static u16 cram[256] R1;
static u32 ch_k[512] R1;                 /* colour hash: 0 empty, else colour + 1 << 16 | slot */
static int nslots;
static const u16 ui_cols[12];
static u8 t5[16][16];                    /* CPS brightness, level -> 5 bit */

static inline const u8 *gptr(u32 a) { u32 o = (a - 0x900000) & 0x3FFFF; return m68_page[0x90 + (o >> 16)] + (o & 0xFFFF); }
static void crowd_fen(pk_t *h, u32 sc);
__attribute__((section(".romcode"), noinline)) static void ending_extra(pk_t *h, u32 mode, u32 sc)
{
    h->sm = sc == 10 && (u16)(h->s3y - 0x6E0) < 0x40 && (u16)(h->s2x - 0xE00) < 0x800;   /* (V3.33: + the screen shake 0x6F5-0x700: the MD kept jumping between the smoke stretch and the room) */   /* V3.25: stage 7's last room: the smoke band (scroll3 rows 56-57, 256 px period) scrolls on and on: the MD gets it at a clean stretch of the background (cam_publish) */
    {   /* V3.16: the ending over (mode 0x10 -> another mode, with credits and ranking seen): the port's credit page before the title */
        static u16 inend;
        if (mode == 0x10 && SD_WRAM[0x63AA]) { if (inend < 0xFFFF) inend++; }
        else if (inend) { if (inend > 600 && UI.page == UI_NONE) { UI.cred_t = 0; UI.page = UI_CRED; } inend = 0; }
    }
        h->sq = h->img == 19 && mode == 0x10 && sc == 14 && h->s2x == 0 ? 32 : mode == 0x18 && (h->img == 2 || h->img == 9) ? 24 : 0;   /* V3.23: the bonus stages only (mode 0x18; the palace talk in scene 2 tore Zhang Fei apart) */   /* V3.16: the ending's throne room: the heroes at the sides 32 pixels in */
        h->fen = 0;
        if (h->bgon && sc == 12 && (h->lctl & 0x04) && h->img < 13) h->fen = 1;   /* V3.22: always (the MD background has the fence and scaffold cells blank): drawn as the tilemap has them, standing or broken */
        if (0) {   /* V3.16: stage 8's wooden fence (objects 0xFFDE3C + 0xC0 k, type 1, broken by the boulders / the players)
                                        is scroll3 tiles 0x1DA0-0x1DE5; the MD background holds the broken state: the 32X draws those cells over it */
            for (int k = 0; k < 8; k++) {
                const u8 *E = SD_WRAM + 0xDE3C + k * 0xC0;
                if (E[0] && !E[0x20] && E[0x21] == 1) { h->fen = 1; break; }
            }
        }
        if (h->bgon && sc == 10 && (h->lctl & 0x04) && h->img < 13) h->fen = !h->sm && (u16)(h->s3y - 0x6E0) < 0x40 ? 3 : 2;   /* (V3.32: the screen shakes: 0x6F5-0x700) */
        crowd_fen(h, sc);   /* V3.27: 3 = + the smoke band 0x1CF0-0x1CFF (it drifts in and out of scroll3 rows 56-57, the top of the screen at scroll3 y 0x700: the MD has them blank there, bg/conv.py SKIP3 / SKIP3ROWS; elsewhere these codes are flames); the last room (sm): the MD's smoke */
}

/* V3.26: the round map is on screen: scroll1 codes 0xD500-0xDFFF across screen line 56 (stage 7 stays in mode 0x14 after its
   map has gone; scroll1 y is 0 or 0x100 while it shows).  In SDRAM (lo): the cart code regions are full */
__attribute__((noinline, optimize("Os"))) static int map_on(const pk_t *h)
{
    const u16 *m = (const u16 *)gptr(h->s1base); u32 c0 = (64 + h->s1x) >> 3, n = 0;
    u32 R = ((YOFS + h->s1y + 56) >> 3) & 63, rb = (R & 0x1F) + ((R & 0x20) << 6);
    for (u32 c = 0; c < 48; c++) if (m[(rb + (((c0 + c) & 63) << 5)) * 2] - 0xD500u < 0xB00u) n++;
    return n >= 6;
}
/* V3.32: the round map: the game writes the scroll1 half it does not show and flips scroll1 y (0 / 0x100) every frame; the 32X draws
   for longer than two frames, so the bands drawn later showed newer cells (the panels split at band edges).  The shown 32-row half
   (64 columns, 8 KB) is copied at the snapshot and drawn from there (page 0x93, unmapped for the game: its writes there are dropped).
   The copy is in arcade work RAM 0xFF3000-0xFF4FFF: zero in every measured run, no fixed address of the program in it */
#define S1SH ((u32 *)(SD_WRAM + 0x3000))
__attribute__((noinline, optimize("Os"))) static void s1_shadow(pk_t *h)
{
    static u8 on;
    u32 r = (YOFS + h->s1y) >> 3, half = r & 32;
    if (!h->mp || (r & 31) > 32 - 29) { if (on) { on = 0; for (int i = 0; i < 64 * 32; i++) S1SH[i] = 0; } return; }
    const u32 *src = (const u32 *)gptr(h->s1base) + (half << 6);
    for (int i = 0; i < 64 * 32; i++) S1SH[i] = src[i];
    on = 1; m68_page[0x93] = (u8 *)(S1SH - (half << 6)); h->s1base = 0x930000;
}
__attribute__((section(".romcode"))) void render_snapshot(void)
{
    if (!pk_want) return;          /* only the snapshot the renderer takes next is needed */
    pk_want = 0;
    int w = pk_draw ^ 1;
    pk_t *h = &pk[w];
    u32 ob = ((u32)io_cpsa[0] << 8) & 0xFFFFFF;
    const u16 *s = (const u16 *)gptr(ob); u16 *d = pk_spr[w];
    int n = 0;
    if (ob >= 0x900000 && ob < 0x930000)
        for (; n < 256; n++) {
            u16 a = s[n * 4 + 3];
            if ((a & 0xFF00) == 0xFF00) break;
            d[n * 4] = s[n * 4]; d[n * 4 + 1] = s[n * 4 + 1]; d[n * 4 + 2] = s[n * 4 + 2]; d[n * 4 + 3] = a;
        }
    h->nspr = n;
    for (int i = 0; i < 4; i++) h->pm[i] = i ? io_cpsb[0x24 / 2 + i] : 0;   /* (group 0: never over the sprites here; V3.24: punch_scroll3 relies on it) */
    h->lctl = io_cpsb[0x22 / 2]; h->s1x = io_cpsa[6]; h->s1y = io_cpsa[7]; h->s1base = ((u32)io_cpsa[1] << 8) & 0xFFFFFF;
    h->s2x = io_cpsa[8]; h->s2y = io_cpsa[9]; h->s3x = io_cpsa[10]; h->s3y = io_cpsa[11];
    h->s2base = ((u32)io_cpsa[2] << 8) & 0xFFFFFF; h->s3base = ((u32)io_cpsa[3] << 8) & 0xFFFFFF;
    {   /* the MD shows scroll2/3 while a stage is played (scenes with a converted background);
           everything else (title, story, palace, character select, bonus stages) the 32X draws, from image 13 or the scene's */
        u32 mode = *(u16 *)(SD_WRAM + 0x6322), sc = SD_WRAM[0x7F88] & 15;
        int stage = mode == 4 || mode == 8 || mode == 0x0C || mode == 0x14 || mode == 0x18;
        if (!SD_WRAM[0x63AA] && (SD_WRAM[0x641A] || SD_WRAM[0x633B])) stage = 0;   /* attract: everything but the demo play (mode stays 8; 0xFF633B is 0 only while a demo plays) */
        h->bgon = stage && mode != 0x18 && sc < 13 && sc != 2 && sc != 9 && (h->lctl & 0x0C) ? 1 : 0;
        if (SD_WRAM[0x8293] == 0xFF && h->lctl == 0x18DC) h->bgon = 0;   /* V3.10: only the countdown screen itself (0x8293 = 0xFF already while the player falls) */   /* V3.7: the continue countdown (mode 8): the 32X draws its soldiers (the MD
                                                        background has them only as stray captured cells, in the stage's colours) */
        h->img = stage && sc < 13 ? sc : (SD_WRAM[0x63AA] || SD_WRAM[0x641A]) ? 14 : 13;   /* 13 attract, 14 palace / character select / continue */
        if (stage && sc < 13 && !SD_WRAM[0x63AA])            /* attract demos (two players): images 15-18 hold both characters */
            h->img = sc == 0 ? 15 : sc == 3 ? 16 : sc == 7 ? 17 : sc == 10 ? 18 : sc;
        {   /* V3.13: from scene 13 (the last part of stage 8) to the end of the ending (back to mode 0): image 19, all drawn by the 32X */
            static u8 endon;
            if (SD_WRAM[0x63AA] && sc >= 13) endon = 1;
            if (mode == 0) endon = 0;
            if (endon) { h->img = 19; h->bgon = 0; }
            if (SD_WRAM[0x63AA] && mode == 0x10) { h->img = 19; h->bgon = 0; }
            {   /* V3.19: stage 7's round intro: the map pans in mode 0x14 (scene 10 already set) after mode 4 until play starts:
                   the 32X draws it from image 14 (the MD has the stage there).  Stage 6's end: the palace talk (mode 0x0C, scene
                   still 8) is drawn where the boss fight was: scroll2 palace tiles 0x58xx-0x5Bxx in the middle of the screen */
                static u8 intro;
                if (mode == 4) intro = 1; else if (mode != 0x14) intro = 0;
                h->mp = (mode == 0x14 || mode == 8) && SD_WRAM[0x63AA] && h->img != 19 && (h->lctl & 0x10) && map_on(h);   /* V3.33: rounds 2, 3, 6, 9: their map shows in mode 8 (play).  V3.31: the map of every round (rounds 5-7 come from a cut scene, not mode 4: their ROUND / title rows were moved by text_fit) */
                if (intro && h->mp) { h->img = 14; h->bgon = 0; }
                s1_shadow(h);   /* V3.26 mp: the map is in scroll1 (map_on: stage 7 stays in mode 0x14 after its map): no text fitting */   /* V3.20: only the map's pan (V3.19 also caught the bonus stage after stage 1: mode 4 -> 0x18, and the stage 8 tally: mode 4 in scene 13 took image 19 away) */
                if (h->bgon && (h->lctl & 0x0C) == 0x04) h->bgon = 0;   /* V3.20: scroll2 off (V3.22: and scroll3 on; both off = a flash of a few frames: keep the MD planes, their reload takes longer) in a stage = a picture in scroll3 (the burning ships before round 8): the 32X draws it */
                if (SD_WRAM[0x63AA] && sc == 8 && mode == 0x0C && h->s2base >= 0x900000 && h->s2base < 0x930000) {
                    u32 wx = h->s2x + 64 + 192, wy = (h->s2y + 16 + 112) & 0x3FF, col = (wx >> 4) & 63, row = (wy >> 4) & 63;
                    u32 c = *(const u16 *)gptr(h->s2base + (((row & 0xF) + (col << 4) + ((row & 0x30) << 6)) << 2));
                    if ((c & 0xFC00) == 0x5800) { h->img = 14; h->bgon = 0; }
                }
            }   /* V3.16: the map between stages 7 and 8 (the ending's code + pictures) */
        }
        ending_extra(h, mode, sc);   /* V3.16: the port's credit page, the throne room, the stage 8 fence */
    }
    if (h->palser != pal_serial) {
        h->palser = pal_serial;
        const u16 *p = pal_live; u16 *c = pk_col[w];
        for (int i = 0; i < 0x400; i++) {
            u32 v = p[i]; const u8 *t = t5[v >> 12];
            c[i] = (t[v & 15] << 10) | (t[(v >> 4) & 15] << 5) | t[(v >> 8) & 15];
        }
    }
    h->serial = pk_seq + 1;
    pk_last = w; pk_seq = pk_seq + 1;
}

/* ---- palette for the frame: CPS colours -> CRAM slots (stable while there is room) ---- */
static u8 slot_full;
__attribute__((noinline)) static u32 slot_of(u32 c)   /* (V3.31: not inline: lo room) */
{
    u32 h = (c ^ (c >> 6) ^ (c >> 11)) & 511;
    for (;;) {
        u32 k = ch_k[h];
        if (!k) break;
        if ((k >> 8) == c + 1) return k & 0xFF;
        h = (h + 1) & 511;
    }
    if (nslots < 242) { int s = ++nslots; cram[s] = c; ch_k[h] = ((c + 1) << 8) | s; return s; }
    /* full: nearest colour (V3.31: build_palette starts again with empty slots, once) */
    slot_full = 1;
    int best = 1, bd = 1 << 30;
    for (int s = 1; s < 243; s++) {
        u32 o = cram[s]; int dr = (int)(o & 31) - (int)(c & 31), dg = (int)((o >> 5) & 31) - (int)((c >> 5) & 31), db = (int)((o >> 10) & 31) - (int)((c >> 10) & 31);
        int dd = dr * dr + dg * dg + db * db; if (dd < bd) { bd = dd; best = s; }
    }
    return best;
}
/* scroll1 blank halves, copied from the cart (C_S1BLANK) into the SDRAM hole H2: 2 bits per code */
#define S1BL ((u8 *)0x06011AC0)
static const u8 s1bm[2][4] = { { 1, 4, 16, 64 }, { 2, 8, 32, 128 } };
/* codes 0xD000-0xDFFF: left halves (both halves of every arcade code are the same); 0xE000-0xEFFF (Chinese glyphs): right halves.
   S1BL: 1 bit per code 0xD000-0xEFFF, set = blank */
static inline int s1_code_ok(u32 code, u32 half) { u32 k = code - 0xD000; (void)half; return k < 0x2000 && !(S1BL[k >> 3] & (1 << (k & 7))); }
/* V3.11: scroll1 half cells (32 bytes: 8 rows x 4 bytes), u16 index at cart 0xD000 by k = code - 0xD000 (tools/mkrom.py):
   v < 0x1000: cart v << 5 (bank 0), else 0x260000 + (v << 5) (slot 5 part B, image part C) */
#ifdef S1MCHK   /* test builds: a half cell kept for the menus only (part M) drawn while a character bank is mapped */
volatile u32 s1m_n; volatile u16 s1m_k[32];
extern int s1m_game(void);
__attribute__((section(".romcode3"), noinline)) static void s1m_add(u32 k) { CT(&s1m_n)[0]++; for (int i = 0; i < 32; i++) { u16 v = CT(&s1m_k[i])[0]; if (v == k + 1) return; if (!v) { CT(&s1m_k[i])[0] = k + 1; return; } } }
__attribute__((section(".romcode3"), noinline)) static const u8 *s1half(u32 k) { u32 v = ((const u16 *)(CART + 0xD000))[k & 0x1FFF]; u32 a = CART + (v < 0x1000 ? 0 : 0x260000) + (v << 5);
    if (a >= *(const u32 *)(CART + 0x2F17E0) && a < CART + 0x2C0000 && s1m_game()) s1m_add(k & 0x1FFF);
    return (const u8 *)a; }
#else
static inline const u8 *s1half(u32 k) { u32 v = ((const u16 *)(CART + 0xD000))[k & 0x1FFF]; return (const u8 *)(CART + (v < 0x1000 ? 0 : 0x260000) + (v << 5)); }
#endif
#define S1SRC(code) s1half((code) - 0xD000)
/* per frame (hole H4): scroll1 cells that are not blank (arcade rows 0-28, columns 0-55), the palettes they use,
   and the scroll2 tiles under sprites (where the priority punch can matter) */
#define S1R 29
typedef unsigned long long u64_t;
typedef struct { u64_t occ[S1R]; u32 used1; u32 cov[16]; } scan_t;
#define SCAN ((scan_t *)0x0601C840)
#define HUD_ROWS 28
#define HUD_MAXC 160
typedef struct { s16 x; u8 y, half; u16 code, attr; } hcell_t;
typedef unsigned long long u64;
#define FIT_N 8
#define FIT_NONE (-128)
typedef struct { u64 sup[HUD_ROWS]; u16 n, nt; hcell_t c[HUD_MAXC]; struct { s16 x; u8 y; char t[14]; } txt[6]; } hud_t;
/* fit: text rows r0..r1 redrawn with arcade column c at window x X + 8*x[c]; ps: PRESS START at (psx, psy) */
typedef struct { u16 nf; s16 psx; s16 psy; u16 psa; struct { u8 r0, r1, w, pad; s16 X; signed char x[48]; } fit[FIT_N]; } fit_t;   /* w: still wider than 40 cells, x = column index, drawn narrowed */
static fit_t fitd[2];
static int win_box[2];
static hud_t hud[2] __attribute__((section(".h1"), aligned(8)));
static u64 fsup[2][HUD_ROWS] __attribute__((section(".r1"), aligned(8)));   /* cells text_fit draws itself (not suppressed: drawn moved) */
const u32 bit32[32] = { 1u<<0,1u<<1,1u<<2,1u<<3,1u<<4,1u<<5,1u<<6,1u<<7,1u<<8,1u<<9,1u<<10,1u<<11,1u<<12,1u<<13,1u<<14,1u<<15,
    1u<<16,1u<<17,1u<<18,1u<<19,1u<<20,1u<<21,1u<<22,1u<<23,1u<<24,1u<<25,1u<<26,1u<<27,1u<<28,1u<<29,1u<<30,1u<<31 };
/* scroll1 cache in tilemap space (direction 3): per tilemap row R, which cells are not blank (one byte per 8 columns)
   and the palettes they use (per 8 columns).  A row is decoded again only after the game wrote into it
   (main.c s1mark: s1dirt[R]) or when the tilemap base changes; the visible window is then put together from
   whole 8-column groups.  A window not on an 8-column boundary takes the full scan (s1_scan_full). */
extern u32 s1lo; extern u8 s1dirt[64];
static u8 s1c_ob[64][8] __attribute__((section(".hotbss")));
static u32 s1c_grp[64][8] __attribute__((section(".hotbss")));
static u32 s1c_base = 0xFFFFFFFF;
#ifdef S1CHK
volatile u32 s1chk_n, s1chk_bad, s1chk_badu, s1chk_row;
#endif
__attribute__((section(".romcode"), noinline)) static void s1_scan_full(int d);
__attribute__((section(".hottext"), noinline)) static void s1_row(const u16 *m, u32 R)
{
    u32 rb = (R & 0x1F) + ((R & 0x20) << 6);
    const u16 *e = m + rb * 2;
    u8 *ob = s1c_ob[R]; u32 *gr = s1c_grp[R];
    for (int g = 0; g < 8; g++) {
        u32 o = 0, gu = 0;
        for (int j = 0; j < 8; j += 2) {
            const u16 *e0 = e, *e1 = e + 64;
            if (m == G914 && g >= 6) { e0 = S1P(m, rb + (g * 8 + j) * 32); e1 = S1P(m, rb + (g * 8 + j + 1) * 32); }
            if (s1_code_ok(e0[0], 0)) { o |= bit32[j]; gu |= bit32[e0[1] & 31]; }
            if (s1_code_ok(e1[0], 1)) { o |= bit32[j + 1]; gu |= bit32[e1[1] & 31]; }
            e += 128;
        }
        ob[g] = o; gr[g] = gu;
    }
}
__attribute__((section(".hottext"), noinline)) static void s1_scan(int d)
{
    scan_t *S = &SCAN[d]; u32 used = 0;
    if (!(pk[d].lctl & 0x10)) { for (int r = 0; r < S1R; r++) S->occ[r] = 0; S->used1 = 0; return; }
#ifdef NOS1C
    s1_scan_full(d); return;
#endif
#ifdef S1CHK
    __asm__ volatile("stc sr,r0; or #0xF0,r0; ldc r0,sr" ::: "r0");
#endif
    u32 base = pk[d].s1base;
    if (base != s1c_base || pk[d].mp) { s1c_base = base; s1lo = base; for (int i = 0; i < 64; i++) s1dirt[i] = 1; }   /* (V3.32: the map's shadow copy changes every frame) */
    u32 s1x = pk[d].s1x, s1y = pk[d].s1y, c0 = ((64 + s1x) >> 3) & 63;
    if (c0 & 7) { s1_scan_full(d); return; }
    const u16 *m = (const u16 *)gptr(base);
    u32 g0 = c0 >> 3;
    for (int r = 0; r < S1R; r++) {
        u32 R = ((YOFS + s1y + r * 8) >> 3) & 63;
        if (s1dirt[R]) { s1dirt[R] = 0; s1_row(m, R); }
        const u8 *ob = s1c_ob[R]; const u32 *gr = s1c_grp[R];
        u32 g = g0, lo = 0, hi = 0;
        lo = ob[g]; used |= gr[g]; g = (g + 1) & 7;
        lo |= ob[g] << 8; used |= gr[g]; g = (g + 1) & 7;
        lo |= ob[g] << 16; used |= gr[g]; g = (g + 1) & 7;
        lo |= (u32)ob[g] << 24; used |= gr[g]; g = (g + 1) & 7;
        hi = ob[g]; used |= gr[g]; g = (g + 1) & 7;
        hi |= ob[g] << 8; used |= gr[g]; g = (g + 1) & 7;
        hi |= ob[g] << 16; used |= gr[g];
        S->occ[r] = (u64_t)hi << 32 | lo;
    }
    S->used1 = used;
#ifdef S1CHK   /* test build: the full scan must give the same */
    { static u64_t o2[S1R]; for (int r = 0; r < S1R; r++) o2[r] = S->occ[r]; u32 u2 = S->used1;
      s1_scan_full(d); s1chk_n++;
      for (int r = 0; r < S1R; r++) if (o2[r] != S->occ[r]) { s1chk_bad++; s1chk_row = r; }
      if (u2 != S->used1) s1chk_badu++; }
    __asm__ volatile("stc sr,r0; and #0x0F,r0; ldc r0,sr" ::: "r0");
#endif
}
__attribute__((section(".romcode"), noinline)) static void s1_scan_full(int d)
{
    scan_t *S = &SCAN[d]; u32 used = 0;
    const u16 *m = (const u16 *)gptr(pk[d].s1base);
    u32 s1x = pk[d].s1x, s1y = pk[d].s1y, c0 = ((64 + s1x) >> 3) & 63;
    u32 blank = 0xFFFFFFFF;                               /* last code seen blank in both halves */
    for (int r = 0; r < S1R; r++) {
        u32 R = ((YOFS + s1y + r * 8) >> 3) & 63, rb = (R & 0x1F) + ((R & 0x20) << 6);
        const u16 *e = m + (rb + (c0 << 5)) * 2, *wrap = m + (rb + (63 << 5)) * 2;
        u32 lo = 0, hi = 0, bm = 1, hf = c0 & 1;
        for (int c = 0; c < 56; c++) {
            const u16 *ep = m == G914 ? S1P(m, rb + (((c0 + c) & 63) << 5)) : e;
            u32 v = ep[0];
            if (v != blank) {
                u32 k = v - 0xD000;
                if (k < 0x2000) {
                    if (!(S1BL[k >> 3] & (1 << (k & 7)))) { if (c < 32) lo |= bm; else hi |= bm; used |= bit32[ep[1] & 31]; }
                    else blank = v;
                }
            }
            e = e == wrap ? e - 63 * 64 : e + 64;
            hf ^= 1;
            bm <<= 1; if (!bm) bm = 1;
        }
        S->occ[r] = (u64_t)hi << 32 | lo;
    }
    S->used1 = used;
}
__attribute__((section(".romcode"), noinline)) static void cov_build(int d)
{
    scan_t *S = &SCAN[d];
    for (int j = 0; j < 16; j++) S->cov[j] = 0;
    const u16 *pm = pk[d].pm;
    if (!pk[d].bgon || !(pm[1] | pm[2] | pm[3])) return;
    int fxo = (pk[d].xo + pk[d].s2x) & 15, fyo = (YOFS + pk[d].s2y) & 15;
    const u16 *e = pk_spr[d];
    for (int i = 0; i < pk[d].nspr; i++) {
        const u16 *t = e + i * 4;
        int nx = ((t[3] >> 8) & 15) + 1, ny = ((t[3] >> 12) & 15) + 1;
        int xo = pk[d].dxo && dlg_spr(&pk[d], t) ? pk[d].dxo : pk[d].xo;
        for (int by = 0; by < ny; by++) {
            int py = (int)((t[1] + by * 16) & 0x1FF) - YOFS;
            if (py >= SCR_H || py + 16 <= 0) continue;
            int j0 = (py + fyo) >> 4, j1 = (py + fyo + 15) >> 4;
            if (j0 < 0) j0 = 0;
            if (j1 > 15) j1 = 15;
            for (int bx = 0; bx < nx; bx++) {
                int px0 = (int)((t[0] + bx * 16) & 0x1FF) - xo;
                if (px0 >= SCR_W || px0 + 16 <= 0) continue;
                int c0 = (px0 + fxo) >> 4, c1 = (px0 + fxo + 15) >> 4;
                if (c0 < 0) c0 = 0;
                if (c1 > 20) c1 = 20;
                u32 b = (c1 == 31 ? 0 : bit32[c1 + 1]) - bit32[c0];
                for (int j = j0; j <= j1; j++) S->cov[j] |= b;
            }
        }
    }
}
/* V3.22: stage 7 (scene 10): the burning scroll3 cells (tools: data/use/anim10.txt) animate; the MD background has them blank (bg/conv.py ANIM3)
   and the 32X draws them like the stage 8 fence (pk.fen 2) */
static u8 fenm;
static const u8 anim10bm[35] = {   /* V3.24: data/use/anim10.txt (0x1C2C + bit): the codes the fire cells cycle through */
    0x01, 0x00, 0x01, 0x00, 0x40, 0xCC, 0xFF, 0x1F, 0x41, 0x1F, 0x0F, 0x00, 0xC0, 0xF0, 0x30, 0x00, 0xC0, 0xF8, 0x0F, 0x00,
    0x00, 0x40, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x70, 0x03 };
/* V3.29: stages 5-6 (scenes 7, 8): the soldier crowd (scroll3, data/use/anim78.txt; V3.30: + its static edge cells, so it is all one 32X picture) cheers: an animation the MD background cannot
   show (it has these cells blank, bg/conv.py ANIM3): the 32X draws them (pk.fen 4), again over the sprites where their priority group says so */
static const u8 anim78bm[40] = { 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x88, 0xFF, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFD, 0xFF, 0xFB, 0x00, 0x00, 0xCC, 0x33, 0x00, 0x88, 0xFF, 0x1F, 0x00, 0x00, 0x00, 0x00, 0xF0, 0xFE, 0xFF, 0xF7, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x7F, 0xEF, 0xFF };
__attribute__((noinline)) static int fen_code(u32 c) { c &= 0x1FFF; if (fenm >= 2 && c - 0x1E00 < 320 && (anim78bm[(c - 0x1E00) >> 3] >> (c & 7) & 1)) return 1; if (fenm == 4) return 0;   /* (V3.32: + stage 7's flag: the same scroll3 tiles) */ if (fenm >= 2) { c -= 0x1C2C; return c < 274 && ((anim10bm[c >> 3] >> (c & 7) & 1) || (fenm == 3 && c - 0xC4 < 16)); }   return (c & 0x1FBA) == 0x1DA0 || (c - 0x1DAA < 0x0B && ((0x5A1u >> (c - 0x1DAA)) & 1)) || c == 0x1DEB; }   /* scene 10 (V3.24: only the codes the fire cycles through; static ship tiles in the old range are the MD's); 12: fence + scaffold 0x1DAA/AF/B1/B2/B4/EB; V3.29: in SDRAM (lo; the cart code regions are full) */
/* V3.24: stage 8: the MD background has the breakable fence / scaffold cells standing (bg/conv.py ANIM3PREF; the list is
   data/use/brk12.txt -> build/brk12.h).  When the tilemap no longer has a fence / scaffold code in one of them the MD is
   told to blank it (md/bg.c brk_set), and to show it again if it comes back: the 32X no longer draws them every frame.
   One message at a time: brk_msg, sent through COMM8 by main.c snd_send (0x2000 | show << 12 | col & 127 << 5 | row & 31) */
#include "brk12.h"
static u8 brk_hid[64], brk_img;
volatile u16 brk_msg;
__attribute__((section(".romcode3"), noinline, optimize("Os"))) static void brk_track(int d)
{
    if (brk_img != pk[d].img) { brk_img = pk[d].img; for (int i = 0; i < 64; i++) brk_hid[i] = 0; }
    if (brk_msg) return;
    const u16 *m = (const u16 *)gptr(pk[d].s3base);
    int c0 = (int)(((pk[d].xo + pk[d].s3x) & 0xFFFF) >> 5), r0 = (int)(((YOFS + pk[d].s3y) >> 5) & 63);
    for (int i = 0; i < NBRK12; i++) {
        int col = brk12[i][0], row = brk12[i][1];
        if ((unsigned)(col - c0 + 1) > 12 || ((row - r0) & 63) > 7) continue;
        u32 Cc = col & 63, R = row & 63, idx = (R & 7) + (Cc << 3) + ((R & 0x38) << 6);
        u32 hid = !fen_code(m[idx * 2]);
        if (hid != brk_hid[i]) { brk_hid[i] = hid; brk_msg = 0x2000 | (hid ^ 1) << 12 | (col & 127) << 5 | (row & 31); return; }
    }
}
__attribute__((section(".romcode3"), noinline, optimize("Os"))) static u32 fen_pals(int d)
{
    u32 u = 0; const u16 *m = (const u16 *)gptr(pk[d].s3base);
    u32 wx = pk[d].xo + pk[d].s3x, wy = YOFS + pk[d].s3y;
    for (int r = 0; r < 8; r++) {
        u32 R = ((wy >> 5) + r) & 63;
        for (int c = 0; c < 11; c++) { u32 Cc = ((wx >> 5) + c) & 63, i = (R & 7) + (Cc << 3) + ((R & 0x38) << 6); if (fen_code(m[i * 2])) u |= 1u << (m[i * 2 + 1] & 31); }
    }
    return u;
}
static void build_palette(int d)
{
    u32 used0 = 0, used1 = 0;
    const u16 *e = pk_spr[d];
    for (int i = 0; i < pk[d].nspr; i++) used0 |= bit32[e[i * 4 + 3] & 31];
    used1 = SCAN[d].used1;
    for (int i = 0; i < hud[d].n; i++) used1 |= bit32[hud[d].c[i].attr & 31];
    u32 used2 = 0, used3 = 0;
    if (!pk[d].bgon) {
        int xo = pk[d].xo;
        if (pk[d].lctl & 0x08) {
            const u16 *m = (const u16 *)gptr(pk[d].s2base);
            u32 wx = xo + pk[d].s2x, wy = YOFS + pk[d].s2y;
            for (int r = 0; r < 15; r++) {
                u32 R = ((wy >> 4) + r) & 63;
                for (int c = 0; c < 21; c++) { u32 Cc = ((wx >> 4) + c) & 63; used2 |= 1u << (m[((R & 0xF) + (Cc << 4) + ((R & 0x30) << 6)) * 2 + 1] & 31); }
            }
        }
        if (pk[d].lctl & 0x04) {
            const u16 *m = (const u16 *)gptr(pk[d].s3base);
            u32 wx = xo + pk[d].s3x, wy = YOFS + pk[d].s3y;
            for (int r = 0; r < 8; r++) {
                u32 R = ((wy >> 5) + r) & 63;
                for (int c = 0; c < 11; c++) { u32 Cc = ((wx >> 5) + c) & 63; used3 |= 1u << (m[((R & 7) + (Cc << 3) + ((R & 0x38) << 6)) * 2 + 1] & 31); }
            }
        }
    }
    if (pk[d].fen && (pk[d].lctl & 0x04)) { fenm = pk[d].fen; if (fenm == 1) brk_track(d); else used3 |= fen_pals(d); }   /* V3.16: the fence cells' scroll3 palettes (V3.24: stage 8: the MD has them) */
    cram[0] = pk[d].bgon ? 0x8000 : 0;    /* colour 0: through (the MD planes show) */
    int again = nslots != 0;
    if (nslots > 220) { again = 0;
fresh: for (int i = 0; i < 512; i++) ch_k[i] = 0; nslots = 0; }
    slot_full = 0;
    const u16 *col = pk_col[d];
    for (int pg = 0; pg < 2; pg++) {
        u32 u = pg ? used1 : used0;
        for (int p = 0; p < 32; p++) {
            if (!(u & (1u << p))) continue;
            u8 *L = lut + pg * 0x200 + p * 16; const u16 *cc = col + pg * 0x200 + p * 16;
            for (int k = 0; k < 15; k++) L[k] = slot_of(cc[k]);
            L[15] = 0;
        }
    }
    for (int pg = 2; pg < 4; pg++) {      /* scroll2/3 colours straight from the live palette */
        u32 u = pg == 2 ? used2 : used3;
        for (int p = 0; p < 32; p++) {
            if (!(u & (1u << p))) continue;
            u8 *L = lut + pg * 0x200 + p * 16; const u16 *pp = pal_live + pg * 0x200 + p * 16;
            for (int k = 0; k < 15; k++) {
                u32 v = pp[k]; const u8 *t = t5[v >> 12];
                L[k] = slot_of((t[v & 15] << 10) | (t[(v >> 4) & 15] << 5) | t[(v >> 8) & 15]);
            }
            L[15] = 0;
        }
    }
    if (slot_full && again) { again = 0; goto fresh; }   /* V3.31: the colours of earlier frames had filled the slots: this frame's colours got the nearest stale ones (the round map's panels changed colour every other frame) */
}

/* ---- drawing ---- */
/* ---- PROFT: the slave counts as a clock, the master draws everything and times its sections ---- */
#ifdef PROFT
volatile u32 prof_clk __attribute__((section(".h1"))), prof_t[16] __attribute__((section(".h1"))), prof_n __attribute__((section(".h1")));   /* (lo is full) */
#define PCLK() (*(volatile u32 *)((u32)&prof_clk | 0x20000000))
#define PT0() u32 _pt = PCLK()
#define PT(i) do { u32 _q = PCLK(); prof_t[i] += _q - _pt; _pt = _q; } while (0)
#else
#define PT0() do {} while (0)
#define PT(i) do {} while (0)
#endif
/* dirty spans (direction 2): what was drawn into each of the two frame buffers, per line, in 4-pixel units
   (l > r: nothing).  A band clears only what its buffer got two frames ago.  lsp: this frame's marks, by line
   (each line belongs to one CPU in a frame; the cache is write-through), copied to dsp (read cache-through by
   whichever CPU owns the line next time).  Frames where the 32X draws the backgrounds (bgon 0) clear all. */
#ifdef DIRTY
static u8 dsp_raw[2][SCR_H][2] __attribute__((section(".hotbss"), aligned(4)));
static u8 lsp[SCR_H][2] __attribute__((section(".hotbss"), aligned(4)));
#else
#define dsp_raw ((u8 (*)[SCR_H][2])0)
#endif
#define DSP ((volatile u8 (*)[SCR_H][2])((u32)dsp_raw | 0x20000000))
static int cur_b;                                        /* buffer of the frame being drawn (master) */
#ifdef DIRTYCHK
volatile u32 dchk_bad, dchk_y, dchk_n;
#endif
#ifndef DIRTY
#define mk(ya, yb, xa, xb) do {} while (0)
#else
static inline void mk(int ya, int yb, int xa, int xb)
{
    if (xa < 0) xa = 0;
    if (xb > SCR_W - 1) xb = SCR_W - 1;
    if (xa > xb) return;
    u32 l = xa >> 2, r = xb >> 2;
    for (int y = ya; y < yb; y++) { u8 *t = lsp[y]; if (l < t[0]) t[0] = l; if (r > t[1]) t[1] = r; }
}
#endif
static void dmark(int ya, int yb, int xa, int xb)      /* master, after both bands: straight into dsp */
{
#ifndef DIRTY
    return;
#endif
    if (ya < 0) ya = 0;
    if (yb > SCR_H) yb = SCR_H;
    if (xa < 0) xa = 0;
    if (xb > SCR_W - 1) xb = SCR_W - 1;
    if (xa > xb) return;
    u32 l = xa >> 2, r = xb >> 2;
    for (int y = ya; y < yb; y++) { volatile u8 *t = DSP[cur_b][y]; if (l < t[0]) t[0] = l; if (r > t[1]) t[1] = r; }
}
static void clear_band(int d, int b, int y0, int y1)
{
#ifdef DIRTY
    if (pk[d].bgon) {
        for (int y = y0; y < y1; y++) {
            u32 l = DSP[b][y][0], r = DSP[b][y][1];
            if (l <= r) { volatile u32 *p = (volatile u32 *)(FB + y * SCR_W) + l; for (u32 k = l; k <= r; k++) *p++ = 0; }
            lsp[y][0] = 255; lsp[y][1] = 0;
        }
#ifdef DIRTYCHK   /* test build: the band must now be all clear */
        for (int y = y0; y < y1; y++) { volatile u32 *p = (volatile u32 *)(FB + y * SCR_W); for (int k = 0; k < SCR_W / 4; k++) if (p[k]) { CT(&dchk_bad)[0]++; CT(&dchk_y)[0] = y; break; } }
        CT(&dchk_n)[0]++;
#endif
        return;
    }
#endif
    volatile u32 *p = (volatile u32 *)(FB + y0 * SCR_W);
    for (int n = (y1 - y0) * (SCR_W / 32); n; n--) { p[0] = 0; p[1] = 0; p[2] = 0; p[3] = 0; p[4] = 0; p[5] = 0; p[6] = 0; p[7] = 0; p += 8; }
#ifdef DIRTY
    for (int y = y0; y < y1; y++) { lsp[y][0] = 0; lsp[y][1] = SCR_W / 4 - 1; }
#endif
}
static void band_done(int b, int y0, int y1)
{
#ifdef DIRTY
    for (int y = y0; y < y1; y++) { DSP[b][y][0] = lsp[y][0]; DSP[b][y][1] = lsp[y][1]; }
#endif
}
static inline void px(volatile u8 *d, int x, u32 v) { if ((u32)x < SCR_W) d[x] = v; }
/* pixel-pair tables: byte of two 4-bit pens -> the two CRAM slots as one word, for the palette last used
   (one per CPU: each draws its own band; rebuilt when the palette changes, reset every frame) */
typedef struct { const u8 *key; int c; u16 t[256]; } ptab_t;
static ptab_t ptab[2] R1;
#define PTAB2 ((ptab_t *)0x06012AC0)     /* a second table per CPU in the SDRAM hole H3 (0x06012AC0-0x06012FFF) */
static u8 ptab_old[2];                    /* which of the two was used less recently */
static const u8 *ptab_miss[2];
static const u16 *pair_tab(ptab_t *P, const u8 *L);
/* small cells (8x8): building 256 entries costs more than one cell, so only after the same palette came twice */
static inline const u16 *pair_try(ptab_t *P, const u8 *L)
{
    int c = P->c;
    if (P->key == L) { ptab_old[c] = 1; return P->t; }
    if (PTAB2[c].key == L) { ptab_old[c] = 0; return PTAB2[c].t; }
    if (ptab_miss[c] != L) { ptab_miss[c] = L; return 0; }
    return pair_tab(P, L);
}
static const u16 *pair_tab(ptab_t *P, const u8 *L)
{
    int c = P->c;
    if (P->key == L) { ptab_old[c] = 1; return P->t; }
    ptab_t *Q = &PTAB2[c];
    if (Q->key == L) { ptab_old[c] = 0; return Q->t; }
    ptab_t *N = ptab_old[c] ? Q : P;      /* rebuild the older one; it becomes the newer */
    ptab_old[c] = N == P;
    N->key = L; u16 *t = N->t;
    for (int h = 0; h < 16; h++) { u32 hv = (u32)L[h] << 8; for (int l = 0; l < 16; l++) *t++ = hv | L[l]; }
    return N->t;
}
/* V3.11: base of character c's tiles in the slot-5 bank mapped now (0 = not there), from the bank's table at +0x6FFC0 */
static u32 chb[8];
static inline u32 sw8(u32 v) { u32 r; __asm__("swap.b %1,%0" : "=r"(r) : "r"(v)); return r; }
static void draw_tile16(u32 code, int sx, int sy, const u8 *L, const u16 *T, int fx, int fy, int y0, int y1)
{
    code &= 0x7FFF; if (code >= 0x6800) return;          /* V3.11: table entries 0x6800-0x7FFF hold scroll1 cells */
    u32 ent = ((const u32 *)(CART + C_SPRTAB))[code];
    if (!ent) return;
    int r0 = ent >> 28, r1 = (ent >> 24) & 15;
    const u8 *src;
    if (ent & 0x800000) { u32 b = CT(&chb[(ent >> 20) & 7])[0]; if (!b) return; src = (const u8 *)(b + (ent & 0xFFFFF)); }   /* V3.11: character c's tiles */
    else src = (const u8 *)(CART | (ent & 0xFFFFFF));
    int clip = sx < 0 || sx > SCR_W - 16;
    { int ya = fy ? sy + 15 - r1 : sy + r0, yb = (fy ? sy + 15 - r0 : sy + r1) + 1; if (ya < y0) ya = y0; if (yb > y1) yb = y1; mk(ya, yb, sx, sx + 15); }
    for (int r = r0; r <= r1; r++, src += 8) {
        int y = fy ? sy + 15 - r : sy + r;
        if (y < y0 || y >= y1) continue;
        volatile u8 *d = OVR + y * SCR_W;
        if (!clip) {
            d += sx;
            if (!(sx & 1)) {   /* word writes (the overwrite area skips 0 bytes inside a word too) */
                volatile u16 *w = (volatile u16 *)d;
                if (!fx) { w[0] = T[src[0]]; w[1] = T[src[1]]; w[2] = T[src[2]]; w[3] = T[src[3]]; w[4] = T[src[4]]; w[5] = T[src[5]]; w[6] = T[src[6]]; w[7] = T[src[7]]; }
                else { w[7] = sw8(T[src[0]]); w[6] = sw8(T[src[1]]); w[5] = sw8(T[src[2]]); w[4] = sw8(T[src[3]]); w[3] = sw8(T[src[4]]); w[2] = sw8(T[src[5]]); w[1] = sw8(T[src[6]]); w[0] = sw8(T[src[7]]); }
            } else {
                volatile u16 *w = (volatile u16 *)(d + 1);   /* V3.6: odd x through the pair table too (the middle byte of two) */
                if (!fx) {
                    u32 p = L[src[0] >> 4]; d[0] = p;
                    for (int i = 0; i < 7; i++) w[i] = T[(u8)((src[i] << 4) | (src[i + 1] >> 4))];
                    d[15] = L[src[7] & 15];
                } else {
                    d[0] = L[src[7] & 15];
                    for (int i = 0; i < 7; i++) w[i] = T[(src[7 - i] & 0xF0) | (src[6 - i] & 15)];
                    d[15] = L[src[0] >> 4];
                }
            }
        } else {
            if (!fx) for (int i = 0; i < 8; i++) { u32 b = src[i]; px(d, sx + 2 * i, L[b >> 4]); px(d, sx + 2 * i + 1, L[b & 15]); }
            else for (int i = 0; i < 8; i++) { u32 b = src[i]; px(d, sx + 15 - 2 * i, L[b >> 4]); px(d, sx + 14 - 2 * i, L[b & 15]); }
        }
    }
}
/* scroll2 pixels drawn over the sprites (CPS-B priority masks: pens set in mask[group] of a tile's group, attr bits 7-8):
   on the MD background they are punched through (colour 0) so the MD plane A tree / pillar shows over the 32X sprite;
   on a 32X-drawn background they are drawn again */
static void draw_tile16_hi(u32 code, int sx, int sy, const u8 *L, int fx, int fy, u32 mask, int punch, int y0, int y1)
{
    code &= 0x7FFF; if (code >= 0x6800) return;          /* V3.11: table entries 0x6800-0x7FFF hold scroll1 cells */
    u32 ent = ((const u32 *)(CART + C_SPRTAB))[code];
    if (!ent) return;
    int r0 = ent >> 28, r1 = (ent >> 24) & 15;
    const u8 *src;
    if (ent & 0x800000) { u32 b = CT(&chb[(ent >> 20) & 7])[0]; if (!b) return; src = (const u8 *)(b + (ent & 0xFFFFF)); }   /* V3.11: character c's tiles */
    else src = (const u8 *)(CART | (ent & 0xFFFFFF));
    u8 mb[16]; for (int p = 0; p < 16; p++, mask >>= 1) mb[p] = mask & 1;
    mb[15] = 0;
    for (int r = r0; r <= r1; r++, src += 8) {
        int y = fy ? sy + 15 - r : sy + r;
        if (y < y0 || y >= y1) continue;
        if (punch) {   /* V3.6: the row's punched pixels as a mask, then whole words: 0 where both pixels go, read-modify-write
                          only where one does (word writes: byte writes of 0 do not reach the frame buffer) */
            u32 bits = 0;
            if (!fx) for (int i = 7; i >= 0; i--) { u32 b = src[i]; bits = (bits << 2) | mb[b >> 4] | (mb[b & 15] << 1); }
            else for (int i = 0; i < 8; i++) { u32 b = src[i]; bits = (bits << 2) | (mb[b >> 4] << 1) | mb[b & 15]; }
            if (!bits) continue;
#ifdef PUNCHNOWRITE
            { extern volatile u32 pn_cnt; pn_cnt++; continue; }
#endif
            int xb = sx & ~1;                       /* bit k = screen pixel sx + k */
            if (sx & 1) bits <<= 1;
            volatile u16 *w = (volatile u16 *)(FB + y * SCR_W + xb);
            for (int k = 0; bits; k++, bits >>= 2) {
                u32 v = bits & 3; if (!v) continue;
                int x = xb + 2 * k; if ((u32)x >= SCR_W) continue;
                if (v == 3) w[k] = 0; else w[k] = v == 1 ? (w[k] & 0x00FF) : (w[k] & 0xFF00);
            }
            continue;
        }
        volatile u8 *d = OVR + y * SCR_W;
        for (int i = 0; i < 16; i++) {
            u32 b = src[i >> 1], p = (i & 1) ? b & 15 : b >> 4;
            if (!mb[p]) continue;
            int x = sx + (fx ? 15 - i : i);
            if ((u32)x >= SCR_W) continue;
            if (punch) {   /* word read-modify-write: byte writes of 0 do not reach the frame buffer */
                volatile u16 *w = (volatile u16 *)((u32)(FB + y * SCR_W + x) & ~1u);
                *w = (x & 1) ? (*w & 0xFF00) : (*w & 0x00FF);
            } else d[x] = L[p];
        }
    }
}
static void draw_scroll2_hi(int d, int y0, int y1)
{
    const u16 *pm = pk[d].pm;
    if (!(pm[1] | pm[2] | pm[3])) return;
    const u16 *m = (const u16 *)gptr(pk[d].s2base);
    u32 wx = pk[d].xo + pk[d].s2x, wy0 = YOFS + pk[d].s2y;
    int fxo = wx & 15, punch = pk[d].bgon;
    const u32 *cov = SCAN[d].cov; int fyo = wy0 & 15;
    for (int ys = y0 - (int)((wy0 + y0) & 15); ys < y1; ys += 16) {
        u32 R = ((wy0 + ys) >> 4) & 63;
        int j = (ys + fyo) >> 4; u32 cv = j >= 0 && j < 16 ? cov[j] : 0;
        if (!cv) continue;
        for (int c = 0; c < 21; c++) {
            u32 Cc = ((wx >> 4) + c) & 63, idx = (R & 0xF) + (Cc << 4) + ((R & 0x30) << 6);
            u32 hit = cv & 1; cv >>= 1;
            if (!hit) continue;
            u32 attr = m[idx * 2 + 1], g = (attr >> 7) & 3;
            if (!g || !pm[g]) continue;
            draw_tile16_hi(m[idx * 2], c * 16 - fxo, ys, lut + 0x400 + (attr & 31) * 16, attr & 0x20, attr & 0x40, pm[g], punch, y0, y1);
        }
    }
}
/* dialog parts (see window_x): box frame sprites, and the portrait left of the box beside its rows */
__attribute__((section(".hottext"))) static int dlg_spr(const pk_t *h, const u16 *t)
{
    u32 c = t[2];
    if (c == 0x39E2 || c == 0x39E3 || c == 0x2627 || c == 0x39F2 || c == 0x2508 || c == 0x2607 || c == 0x23FC || c == 0x2617 || c == 0x23EC) return 1;
    if (c == 0x39E4 || c == 0x39F4) return 1;   /* V3.7: the box's tail (below the box rows): was drawn with the camera window, over the portrait */
    int x = (t[0] & 0x1FF) - 64, y = t[1] & 0x1FF, w = (((t[3] >> 8) & 15) + 1) * 16, hh = (((t[3] >> 12) & 15) + 1) * 16;
    if (x + w > h->dbx + 8 || x < -32) return 0;
    if (x + w >= h->dbx - 80 && y + hh > h->dy0 && y < h->dy1) return 1;
    /* a piece of the portrait above / below the box rows (taller portraits): same palette, close to the box */
    return (h->dpm >> (t[3] & 31)) & 1 && y + hh > h->dy0 - 48 && y < h->dy1 + 48;
}
__attribute__((section(".romcode"), noinline)) static void draw_box_right(int d, int y0, int y1, ptab_t *P)
{
    const u16 *e = pk_spr[d];
    for (int i = pk[d].nspr - 1; i >= 0; i--) {   /* the box's right column (16x16 single tiles) */
        const u16 *s = e + i * 4; u32 code = s[2], attr = s[3];
        if (code != 0x2627 && code != 0x2607 && code != 0x23EC) continue;
        int py = (int)(s[1] & 0x1FF) - YOFS, pxx = (int)(s[0] & 0x1FF) - pk[d].dxo - pk[d].dtr;
        if (py >= y1 || py + 16 <= y0 || pxx >= SCR_W || pxx + 16 <= 0) continue;
        const u8 *L = lut + (attr & 31) * 16;
        draw_tile16(code, pxx, py, L, (const u16 *)pair_tab(P, L), attr & 0x20, attr & 0x40, y0, y1);
    }
}
static void draw_sprites(int d, int y0, int y1, ptab_t *P)
{
    const u16 *e = pk_spr[d]; int xo0 = pk[d].xo;
    for (int i = pk[d].nspr - 1; i >= 0; i--) {
        const u16 *s = e + i * 4;
        u32 x = s[0], y = s[1], code = s[2], attr = s[3];
        int nx = ((attr >> 8) & 15) + 1, ny = ((attr >> 12) & 15) + 1, fx = attr & 0x20, fy = attr & 0x40;
        const u8 *L = lut + (attr & 31) * 16, *T = 0;
        int dl = pk[d].dxo && dlg_spr(&pk[d], s), xo = dl ? pk[d].dxo : xo0, mid = 0;
        if (dl && pk[d].dtr) {                                 /* box too wide: right column drawn last (moved left), middle cut */
            if (code == 0x2627 || code == 0x2607 || code == 0x23EC) continue;
            mid = code == 0x39E3 || code == 0x2508 || code == 0x2617;
        }
        if (!dl && pk[d].sq) {   /* bonus stages: the side players (and their plates) 24 pixels closer (V3.16: the ending's throne room 32) */
            int ax = (int)(x & 0x1FF) - 64 + nx * 8, q = pk[d].sq;
            if (ax < 128) xo -= q; else if (ax >= 256) xo += q;
        }
        for (int by = 0; by < ny; by++) {
            int py = (int)((y + (fy ? ny - 1 - by : by) * 16) & 0x1FF) - YOFS;
            if (py >= y1 || py + 16 <= y0) continue;
            for (int bx = 0; bx < nx; bx++) {
                int pxx = (int)((x + (fx ? nx - 1 - bx : bx) * 16) & 0x1FF) - xo;
                if (pxx >= SCR_W || pxx + 16 <= 0) continue;
                if (mid && pxx >= SCR_W - 18) continue;
                u32 c = (code & ~0xFu) + ((code + bx) & 0xF) + 0x10 * by;
                if (!T) T = (const u8 *)pair_tab(P, L);
                draw_tile16(c, pxx, py, L, (const u16 *)T, fx, fy, y0, y1);
            }
        }
    }
    if (pk[d].dtr) draw_box_right(d, y0, y1, P);
}
#define UI_SHADOW 243
#define UI_BOX 244
#define UI_NORM 245
#define UI_HI 250
static void draw_cell8x(ptab_t *P, u32 code, u32 attr, u32 half, int sx, int ys, int y0, int y1)
{
    if (!s1_code_ok(code, half)) return;
    const u8 *src = S1SRC(code);
    const u8 *L = lut + 0x200 + (attr & 31) * 16;
    int fx = attr & 0x20, fy = attr & 0x40;
    int clip = sx < 0 || sx > SCR_W - 8;
    { int ya = ys < y0 ? y0 : ys, yb = ys + 8 > y1 ? y1 : ys + 8; mk(ya, yb, sx, sx + 7); }
    const u16 *T = !clip ? pair_try(P, L) : 0;
    for (int r = 0; r < 8; r++) {
        int y = ys + r; if (y < y0 || y >= y1) continue;
        const u8 *s = src + (fy ? 7 - r : r) * 4;
        volatile u8 *o = OVR + y * SCR_W;
        if (!clip) {
            o += sx;
            if (T && (sx & 1)) {   /* V3.6: odd x: the middle bytes through the pair table */
                volatile u16 *w = (volatile u16 *)(o + 1);
                if (!fx) { o[0] = L[s[0] >> 4]; w[0] = T[(u8)((s[0] << 4) | (s[1] >> 4))]; w[1] = T[(u8)((s[1] << 4) | (s[2] >> 4))]; w[2] = T[(u8)((s[2] << 4) | (s[3] >> 4))]; o[7] = L[s[3] & 15]; }
                else { o[0] = L[s[3] & 15]; w[0] = T[(s[3] & 0xF0) | (s[2] & 15)]; w[1] = T[(s[2] & 0xF0) | (s[1] & 15)]; w[2] = T[(s[1] & 0xF0) | (s[0] & 15)]; o[7] = L[s[0] >> 4]; }
            }
            else if (T) {   /* word writes (the overwrite area skips 0 bytes inside a word too) */
                volatile u16 *w = (volatile u16 *)o;
                if (!fx) { w[0] = T[s[0]]; w[1] = T[s[1]]; w[2] = T[s[2]]; w[3] = T[s[3]]; }
                else { w[3] = sw8(T[s[0]]); w[2] = sw8(T[s[1]]); w[1] = sw8(T[s[2]]); w[0] = sw8(T[s[3]]); }
            }
            else if (!(sx & 1)) {
                volatile u16 *w = (volatile u16 *)o;
                if (!fx) for (int i = 0; i < 4; i++) { u32 b = s[i]; w[i] = (L[b >> 4] << 8) | L[b & 15]; }
                else for (int i = 0; i < 4; i++) { u32 b = s[i]; w[3 - i] = (L[b & 15] << 8) | L[b >> 4]; }
            }
            else if (!fx) for (int i = 0; i < 4; i++) { u32 b = s[i]; o[2 * i] = L[b >> 4]; o[2 * i + 1] = L[b & 15]; }
            else for (int i = 0; i < 4; i++) { u32 b = s[i]; o[7 - 2 * i] = L[b >> 4]; o[6 - 2 * i] = L[b & 15]; }
        } else {
            if (!fx) for (int i = 0; i < 4; i++) { u32 b = s[i]; px(o, sx + 2 * i, L[b >> 4]); px(o, sx + 2 * i + 1, L[b & 15]); }
            else for (int i = 0; i < 4; i++) { u32 b = s[i]; px(o, sx + 7 - 2 * i, L[b >> 4]); px(o, sx + 6 - 2 * i, L[b & 15]); }
        }
    }
}

/* cell k of a w-cell text line narrowed to the 320-pixel window (pixel columns dropped evenly) */
/* narrowed text: window x of pixel column i of a w-cell line = i * 40 / w, built in frame_prep for the w in use */
static u16 xm[48 * 8]; static int xm_w;
__attribute__((section(".romcode"), noinline)) static void draw_cell8_sq(u32 code, u32 attr, u32 half, int k, int w, int ys, int y0, int y1)
{
    if (!s1_code_ok(code, half)) return;
    const u8 *src = S1SRC(code);
    const u8 *L = lut + 0x200 + (attr & 31) * 16;
    int fx = attr & 0x20, fy = attr & 0x40;
    { int ya = ys < y0 ? y0 : ys, yb = ys + 8 > y1 ? y1 : ys + 8; mk(ya, yb, k * 8 * 40 / w, (k * 8 + 7) * 40 / w); }
    for (int r = 0; r < 8; r++) {
        int y = ys + r; if (y < y0 || y >= y1) continue;
        const u8 *s = src + (fy ? 7 - r : r) * 4;
        volatile u8 *o = OVR + y * SCR_W;
        for (int p = 0; p < 8; p++) {
            int q = fx ? 7 - p : p; u32 b = s[q >> 1]; b = q & 1 ? b & 15 : b >> 4;
            px(o, w == xm_w ? xm[k * 8 + p] : (k * 8 + p) * 40 / w, L[b]);
        }
    }
}

/* ---- HUD re-layout (arcade: three 16-column player blocks in the top 6 scroll1 rows, 384 wide) ----
   per block, 13 columns at x 2 / 108 / 214: portrait, kanji name, lives right after it (English name dropped),
   life bar 3/4 as long (same health, scaled), score ending at the bar's end; enemy name and bar under it;
   JOIN IN / INSERT COIN (16x16 letters) in the title-menu 8x8 font */
static inline int is_ascii_cell(u32 c) { return c >= 0xD020 && c <= 0xD07F; }
static inline int is_digit_cell(u32 c) { return c >= 0xD000 && c <= 0xD009; }
__attribute__((section(".romcode"), noinline)) static void hud_build(int d)
{
    hud_t *H = &hud[d];
    H->n = 0; H->nt = 0;
    for (int r = 0; r < HUD_ROWS; r++) H->sup[r] = 0;
    if (!(pk[d].lctl & 0x10)) return;
    const u16 *m = (const u16 *)gptr(pk[d].s1base);
    /* cells read straight from the map (no copy: the master stack is small) */
    u32 s1x = pk[d].s1x, s1y = pk[d].s1y;
#define CIDX(r, c) ((((YOFS + s1y + (r) * 8) >> 3) & 0x1F) + ((((64 + s1x + (c) * 8) >> 3) & 63) << 5) + ((((YOFS + s1y + (r) * 8) >> 3) & 0x20) << 6))
#define code(r, c) ((u32)S1P(m, CIDX(r, c))[0])
#define attr(r, c) ((u32)S1P(m, CIDX(r, c))[1])
#define half(r, c) ((((64 + s1x + (c) * 8) >> 3) & 1))
#define PUT(X, Y, R, C) do { if (H->n < HUD_MAXC) { hcell_t *o = &H->c[H->n++]; o->x = (X); o->y = (Y); o->code = code(R, C); o->attr = attr(R, C); o->half = half(R, C); } } while (0)
#define PUTC(X, Y, CODE, ATTR, HALF) do { if (H->n < HUD_MAXC) { hcell_t *o = &H->c[H->n++]; o->x = (X); o->y = (Y); o->code = (CODE); o->attr = (ATTR); o->half = (HALF); } } while (0)
    /* 8x8 text "INSERT COIN" and "CREDIT n" (title, attract, continue): not shown (no coins on the MD) */
    for (int r = 0; r < HUD_ROWS; r++) {
        for (int c = 0; c + 4 <= 48; c++) {
            u32 c0 = code(r, c);
            if (c0 != 0xD000 + 'I' && c0 != 0xD000 + 'C') continue;
            int w = 0;
            if (c0 == 0xD000 + 'I' && code(r, c + 1) == 0xD000 + 'N' && code(r, c + 2) == 0xD000 + 'S' && code(r, c + 3) == 0xD000 + 'E') w = 11;       /* INSERT COIN */
            else if (c0 == 0xD000 + 'C' && code(r, c + 1) == 0xD000 + 'R' && code(r, c + 2) == 0xD000 + 'E' && code(r, c + 3) == 0xD000 + 'D') {   /* CREDIT nn */
                w = 6; while (c + w < 48 && (code(r, c + w) == 0xD000 + ' ' || code(r, c + w) == 0 || is_digit_cell(code(r, c + w)) ||
                                            (code(r, c + w) >= 0xD030 && code(r, c + w) <= 0xD039)) && w < 10) w++;
            }
            if (w) { int e = c + w > 48 ? 48 : c + w; H->sup[r] |= ((e >= 64 ? ~0ull : (1ull << e) - 1)) & ~((1ull << c) - 1); c = e - 1; }
        }
    }
    if (pk[d].img == 13) return;
    for (int k = 0; k < 3; k++) {
        int S = 16 * k, X = 2 + 106 * k;
        u64 blk = 0xFFFFull << S;
        /* bar: left cap (r, S+2) .. right cap; fill cells D080+n; scaled to `cells` fill cells */
        /* bar: left cap D090+n (n of 4 pixels filled) at B0, cells D080+n (n of 8), right cap; scaled to `cells` cells */
        #define BAR(r, cells, B0) do { \
            int e = (B0) + 1, fill = code(r, B0) - 0xD090, cap = 4; \
            while (e < 48 && code(r, e) >= 0xD080 && code(r, e) <= 0xD088) { fill += code(r, e) - 0xD080; cap += 8; e++; } \
            int nc = (cap - 4) / 8, out = nc > (cells) ? (cells) : nc, ncap = 4 + 8 * out; \
            int nf = (fill * ncap + cap / 2) / cap; if (fill > 0 && nf == 0) nf = 1; \
            int bx = X + ((B0) - S) * 8; \
            PUTC(bx, (r) * 8, 0xD090 + (nf > 4 ? 4 : nf), attr(r, B0), half(r, B0)); nf -= 4; \
            for (int i = 0; i < out; i++) { int v = nf - 8 * i; v = v < 0 ? 0 : v > 8 ? 8 : v; \
                PUTC(bx + 8 + 8 * i, (r) * 8, 0xD080 + v, attr(r, (B0) + 1), half(r, (B0) + 1 + (i & 1))); } \
            if (e < 48) PUTC(bx + 8 + 8 * out, (r) * 8, code(r, e), attr(r, e), half(r, e)); \
        } while (0)
        if (code(2, S + 2) >= 0xD090 && code(2, S + 2) <= 0xD094) {   /* player block, rows 0-2 */
            for (int r = 0; r < 3; r++) H->sup[r] |= blk;
            for (int c = 0; c < 6; c++) { PUT(X + c * 8, 0, 0, S + c); }
            for (int c = 6; c < 16; c++) if (is_digit_cell(code(0, S + c)) && c >= 9) PUT(X + (c - 3) * 8, 0, 0, S + c);
            PUT(X, 8, 1, S); PUT(X + 8, 8, 1, S + 1);
            int c = 2; while (c < 16 && !is_ascii_cell(code(1, S + c)) && code(1, S + c) != 0) { PUT(X + c * 8, 8, 1, S + c); c++; }
            int lx = c;
            for (int j = c; j < 16; j++) if (code(1, S + j) == 0xD078) {
                PUT(X + lx * 8, 8, 1, S + j); lx++;
                for (int q = j + 1; q < j + 3 && q < 16 && is_digit_cell(code(1, S + q)); q++) { PUT(X + lx * 8, 8, 1, S + q); lx++; }
                break;
            }
            PUT(X, 16, 2, S); PUT(X + 8, 16, 2, S + 1);
            BAR(2, 9, S + 2);
        } else {                                                /* JOIN IN / INSERT COIN: 16x16 letters */
            int nl = 0;
            for (int r = 0; r < 3; r++) {
                char t[14]; int n = 0, last = -9, first = -1;
                for (int c = S; c < S + 16 && c < 47; c++) {
                    u32 v = code(r, c);
                    if (v >= 0xD400 && v <= 0xD4FF && !(v & 0x11) && code(r + 1, c) == v + 0x10) {
                        int L = ((v >> 5) & 7) * 8 + ((v >> 1) & 7);
                        if (first < 0) first = c;
                        if (n && c - last > 2 && n < 12) t[n++] = ' ';
                        if (n < 12) t[n++] = 'A' + L;
                        last = c;
                    }
                }
                if (n) {
                    t[n] = 0;
                    if (t[0] != 'J') { for (int rr = r; rr < r + 2; rr++) H->sup[rr] |= blk; r++; continue; }   /* INSERT COIN: not shown */
                    for (int rr = r; rr < r + 2; rr++) H->sup[rr] |= blk;
                    if (H->nt < 6) { int i = H->nt++; for (int q = 0; q <= n; q++) H->txt[i].t[q] = t[q];
                        H->txt[i].x = X + (104 - n * 8) / 2; H->txt[i].y = r * 8 + 4; }
                    nl++; r++;
                }
            }
        }
        int b5 = -1;                                            /* enemy block, rows 3-5: bar cap at S+2 (portrait) or S+0 (boss) */
        for (int c = S; c <= S + 2; c++) if (code(5, c) >= 0xD090 && code(5, c) <= 0xD094) { b5 = c; break; }
        if (b5 >= 0) {
            for (int r = 3; r < 6; r++) H->sup[r] |= blk;
            for (int c = S; c < b5; c++) { PUT(X + (c - S) * 8, 32, 4, c); PUT(X + (c - S) * 8, 40, 5, c); }
            int c = b5; while (c < S + 16 && !is_ascii_cell(code(4, c)) && code(4, c) != 0) { PUT(X + (c - S) * 8, 32, 4, c); PUT(X + (c - S) * 8, 24, 3, c); c++; }
            BAR(5, 11 - (b5 - S), b5);
        }
    }
    /* boss: kanji name (2 rows) + bar at the bottom-left, no portrait */
    for (int rb = 22; rb < HUD_ROWS && pk[d].img < 13; rb++) {   /* stages only (story kanji can look like a bar) */
        int b = -1;
        for (int c = 0; c <= 2; c++) if (code(rb, c) >= 0xD090 && code(rb, c) <= 0xD094 && code(rb, c + 1) >= 0xD080 && code(rb, c + 1) <= 0xD088) { b = c; break; }
        if (b < 0) continue;
        int S = 0, X = 2;
        u64 blk = 0;
        { int e = b + 1; while (e < 47 && code(rb, e) >= 0xD080 && code(rb, e) <= 0xD088) e++; blk = (2ull << e) - 1; }
        for (int r = rb - 2; r <= rb; r++) if (r >= 0) H->sup[r] |= blk;
        int c = b; while (c < 47 && !is_ascii_cell(code(rb - 1, c)) && code(rb - 1, c) != 0) { PUT(X + (c - S) * 8, (rb - 1) * 8, rb - 1, c); PUT(X + (c - S) * 8, (rb - 2) * 8, rb - 2, c); c++; }
        BAR(rb, 37 - b, b);                                     /* ends 2 pixels inside the right edge */
        if (rb + 1 < HUD_ROWS) for (int c2 = 0; c2 <= 2; c2++)  /* a second bar (more lives) on the next row: same left end (V2.6) */
            if (code(rb + 1, c2) >= 0xD090 && code(rb + 1, c2) <= 0xD094 && code(rb + 1, c2 + 1) >= 0xD080 && code(rb + 1, c2 + 1) <= 0xD088) {
                int e = c2 + 1; while (e < 47 && code(rb + 1, e) >= 0xD080 && code(rb + 1, e) <= 0xD088) e++;
                H->sup[rb + 1] |= (2ull << e) - 1;
                int X0 = X; X = X0 + (b - c2) * 8; BAR(rb + 1, 37 - b, c2); X = X0; break;
            }
        break;
    }
#undef PUT
#undef PUTC
#undef code
#undef attr
#undef half
#undef CIDX
}
/* ---- text rows that do not fit the 320-pixel window (the arcade screen is 384 wide) ----
   per run of text rows (or per 2-row line when the run is too wide): shifted into the window when narrow enough,
   else the blank columns between words squeezed (longest gaps first, one kept), else centred.
   The attract "INSERT COIN" (16x16 letters) becomes "PRESS START". */
/* lowest / highest set bit of a row mask (columns 0-55), -1 if none: no variable shifts (the SH-2 has no barrel shifter) */
__attribute__((section(".romcode"), noinline)) static int bit_lo(u64_t v) { if (!v) return -1; int c = 0; u32 w = (u32)v; if (!w) { w = (u32)(v >> 32); c = 32; } while (!(w & 1)) { w >>= 1; c++; } return c; }
__attribute__((section(".romcode"), noinline)) static int bit_hi(u64_t v) { if (!v) return -1; int c = 31; u32 w = (u32)(v >> 32); if (w) c = 63; else w = (u32)v; while (!(w & 0x80000000u)) { w <<= 1; c--; } return c; }
__attribute__((section(".romcode"), noinline)) static u64_t span(int a, int b) { u64_t m = 0, k = 1; for (int c = 0; c <= b; c++, k <<= 1) if (c >= a) m |= k; return m; }
__attribute__((section(".romcode"), noinline)) static void text_fit(int d)
{
    hud_t *H = &hud[d]; fit_t *F = &fitd[d]; const scan_t *S = &SCAN[d];
    F->nf = 0; F->psy = -1;
    for (int r = 0; r < HUD_ROWS; r++) fsup[d][r] = 0;
    if (!(pk[d].lctl & 0x10) || win_box[d] || pk[d].mp) return;   /* V3.25: + the round intro's map (its outline rows were squeezed like text) */
    const u16 *m = (const u16 *)gptr(pk[d].s1base);
    u32 s1x = pk[d].s1x, s1y = pk[d].s1y, c0 = (64 + s1x) >> 3;
#define RBASE(r) ((((YOFS + s1y + (r) * 8) >> 3) & 0x1F) + ((((YOFS + s1y + (r) * 8) >> 3) & 0x20) << 6))
#define CELL(rb, c) S1P(m, (rb) + (((c0 + (c)) & 63) << 5))
    int x0 = 64 - pk[d].xo - (int)(s1x & 7);                    /* window x of arcade column 0 */
#define CUTL(c) (x0 + (c) * 8 < 0)
#define CUTR(c) (x0 + (c) * 8 + 8 > 320)
    /* 16x16 letters (codes d4xx): stages, HUD rows: the orange INSERT COIN of slots 2/3 removed;
       a 10-letter INSERT COIN below the HUD becomes PRESS START */
    for (int r = 0; r < HUD_ROWS - 1; r++) {
        u64_t bits = S->occ[r] & ~H->sup[r];
        if (!bits) continue;
        u32 rb = RBASE(r), rb1 = RBASE(r + 1);
        int n = 0, first = -1, lastc = -1; u32 at = 0; char t[12];
        u64_t k = 1;
        for (int c = 0; c < 47; c++, k <<= 1) {
            if (!(bits & k)) continue;
            u32 v = CELL(rb, c)[0];
            if (v < 0xD400 || v > 0xD4FF || (v & 1) || CELL(rb1, c)[0] != v + 0x10) continue;
            if (pk[d].img < 13 && r < 8) {
                if (CELL(rb, c + 1)[0] == v + 1) { H->sup[r] |= 3ull * k; H->sup[r + 1] |= 3ull * k; bits &= ~(3ull * k); c++; k <<= 1; }
                continue;
            }
            if (v & 0x10) continue;
            if (first < 0) { first = c; at = CELL(rb, c)[1]; }
            if (n < 11) t[n++] = 'A' + ((v >> 5) & 7) * 8 + ((v >> 1) & 7);
            lastc = c;
        }
        if (n != 10 || t[0] != 'I' || t[6] != 'C') continue;
        u64_t sp = span(first, lastc + 1);
        H->sup[r] |= sp; H->sup[r + 1] |= sp;
        if (r < 8) { r++; continue; }                            /* in the HUD rows: removed (JOIN IN only) */
        F->psx = x0 + (first + lastc + 2) * 4 - 11 * 8; F->psy = r * 8; F->psa = at;   /* 11 letters at 16 pixels, centred */
        r++;
    }
    /* anything outside the window? */
    u64_t om = 0, k = 1;
    for (int c = 0; c < 56; c++, k <<= 1) if (CUTL(c) || CUTR(c)) om |= k;
    int rs = pk[d].img < 13 ? 6 : 0;                             /* stages: below the HUD */
    u64_t RBm[HUD_ROWS]; int out = 0;
    u64_t s47 = span(0, 47);
    for (int r = 0; r < HUD_ROWS; r++) {
        RBm[r] = r >= rs ? S->occ[r] & ~H->sup[r] & s47 : 0;
        if (RBm[r]) {   /* a row filled across the whole screen is a backdrop (the title's sky), not text */
            int n = 0; u32 w = (u32)RBm[r], v = (u32)(RBm[r] >> 32);
            while (w) { n += w & 1; w >>= 1; }
            while (v) { n += v & 1; v >>= 1; }
            if (n >= 47) RBm[r] = 0;
            /* a row reaching both arcade edges is a picture (the title logo over its sky), not a line of text */
            else if ((u32)RBm[r] & 1 && (u32)(RBm[r] >> 32) & 0x8000) RBm[r] = 0;
        }
        if (RBm[r] & om) out = 1;
    }
    if (!out) return;
    /* blocks of text rows (up to 2 blank rows inside) */
    for (int r = rs; r < HUD_ROWS && F->nf < FIT_N; ) {
        if (!RBm[r]) { r++; continue; }
        u64_t u = RBm[r]; int r1 = r;
        for (int q = r + 1; q < HUD_ROWS && q <= r1 + 3; q++) if (RBm[q]) { u |= RBm[q]; r1 = q; }
        int a = bit_lo(u), b = bit_hi(u);
        int u0 = r, u1 = r1;
        if (CUTL(a) && 47 - a > b) b = 47 - a;                  /* cut on the left: a centred line (still being typed) */
        if ((CUTL(a) || CUTR(b)) && b - a + 1 > 40 && r1 > r + 1) {                    /* too wide: per line of 2 rows */
            u1 = r + 1; u = RBm[u0] | RBm[u1];
            a = bit_lo(u); b = bit_hi(u);
            if (b >= 0 && CUTL(a) && 47 - a > b) b = 47 - a;
        }
        r = u1 + 1;
        if (b < 0 || (!CUTL(a) && !CUTR(b))) continue;
        signed char keep[48], blank[48]; int w = b - a + 1, X;
        int wt = !CUTL(a) ? (320 - x0 - a * 8) >> 3 : 40;       /* width allowed: right overflow keeps its left edge */
        k = 1;
        for (int c = 0; c < 48; c++, k <<= 1) { keep[c] = c >= a && c <= b; blank[c] = !(u & k); }
        while (w > wt) {                                        /* squeeze the blank columns, longest gaps first */
            int bs = -1, bl = 0;
            for (int c = a; c <= b; ) {
                if (!(blank[c] && keep[c])) { c++; continue; }
                int e = c; while (e <= b && blank[e] && keep[e]) e++;
                if (e - c > bl) { bl = e - c; bs = c; }
                c = e;
            }
            if (bl <= 1) break;                                 /* single gaps kept: words never merge */
            keep[bs + bl / 2] = 0; w--;
        }
        if (!CUTL(a)) X = w <= wt ? x0 + a * 8 : 320 - w * 8;   /* left edge kept, or shifted just inside */
        else X = (320 - w * 8) / 2;                             /* centred */
        int i = F->nf++; F->fit[i].r0 = u0; F->fit[i].r1 = u1; F->fit[i].w = w > 40 ? w : 0; F->fit[i].X = X;
        for (int c = 0, kk = 0; c < 48; c++) F->fit[i].x[c] = keep[c] ? kk++ : FIT_NONE;
        u64_t sp = span(a, b > 55 ? 55 : b);
        for (int q = u0; q <= u1; q++) fsup[d][q] |= sp;
    }
#undef CUTL
#undef CUTR
#undef RBASE
#undef CELL
}
static void hud_char(int x, int y, u32 ch, int y0, int y1)
{
    if (ch <= 0x20 || ch > 0x7F) return;
    const u8 *g = s1half(ch);
    { int ya = y < y0 ? y0 : y, yb = y + 8 > y1 ? y1 : y + 8; mk(ya, yb, x, x + 7); }
    for (int r = 0; r < 8; r++) {
        int yy = y + r; if (yy < y0 || yy >= y1) continue;
        volatile u8 *o = OVR + yy * SCR_W + x;
        for (int i = 0; i < 4; i++) {
            u32 b = g[r * 4 + i], p0 = b >> 4, p1 = b & 15;
            if (p0 != 15) o[2 * i] = p0 == 13 ? UI_SHADOW : (p0 >= 1 && p0 <= 5) ? UI_NORM + p0 - 1 : UI_NORM + 4;
            if (p1 != 15) o[2 * i + 1] = p1 == 13 ? UI_SHADOW : (p1 >= 1 && p1 <= 5) ? UI_NORM + p1 - 1 : UI_NORM + 4;
        }
    }
}
#define draw_cell8(...) draw_cell8x(P, __VA_ARGS__)
#ifdef S1MCHK
__attribute__((section(".romcode3"), noinline))
#else
__attribute__((section(".hottext"), noinline))
#endif
static void draw_scroll1(int d, int y0, int y1, ptab_t *P)
{
    const u16 *m = (const u16 *)gptr(pk[d].s1base);
    u32 wxn = pk[d].xo + pk[d].s1x, wy0 = YOFS + pk[d].s1y;
    const hud_t *H = &hud[d];
#ifdef PROFT
    u32 pt0 = *(volatile u32 *)((u32)&prof_clk | 0x20000000);
#endif
    int dlo = pk[d].dxo ? pk[d].dy0 - YOFS : 9999, dhi = pk[d].dy1 - YOFS;   /* the dialog's rows: its own window */
    for (int ys = y0 - (int)((wy0 + y0) & 7); ys < y1; ys += 8) {
        u32 wx = ys + 8 > dlo && ys < dhi ? pk[d].dxo + pk[d].s1x : wxn;
        int fxo = wx & 7;
        int acb = (int)(((wx >> 3) - ((64 + pk[d].s1x) >> 3)) & 63);   /* arcade column of window cell 0 */
        u32 R = ((wy0 + ys) >> 3) & 63;
        int hy = ys + (int)(pk[d].s1y & 7), hr = hy >= 0 && hy < HUD_ROWS * 8 ? hy >> 3 : -1;
        /* stages: the big JOIN IN / INSERT COIN letters never shown in the HUD rows (the game rewrites them while
           this frame is drawn, so the HUD pass can miss a blink) */
        int nolet = pk[d].img < 13 && hr >= 0 && hr < 5;
        if (hr < 0 || hr >= S1R) continue;
        u64_t bits = SCAN[d].occ[hr] & ~(hr < HUD_ROWS ? H->sup[hr] | fsup[d][hr] : 0);
        if (!bits) continue;
        bits >>= acb;
        u32 blo = (u32)bits, bhi = (u32)(bits >> 32) & 0x1FF;
        for (int c = 0; c < 41; c++) {
            if (c == 32) blo = bhi;
            u32 hit = blo & 1; blo >>= 1;
            if (!hit) continue;
            u32 Cc = ((wx >> 3) + c) & 63;
            u32 idx = (R & 0x1F) + (Cc << 5) + ((R & 0x20) << 6);
            const u16 *cp = S1P(m, idx);
            if (nolet && cp[0] - 0xD400u < 0x100u) continue;
            draw_cell8(cp[0], cp[1], Cc & 1, c * 8 - fxo, ys, y0, y1);
        }
    }
#ifdef PROFT
    u32 pq = *(volatile u32 *)((u32)&prof_clk | 0x20000000); prof_t[15] += pq - pt0;
#endif
    const fit_t *F = &fitd[d];
    for (int i = 0; i < F->nf; i++) {
        u32 s1x = pk[d].s1x;
        for (int r = F->fit[i].r0; r <= F->fit[i].r1; r++) {
            { int ry = r * 8 - (int)(pk[d].s1y & 7); if (ry + 8 <= y0 || ry >= y1) continue; }   /* V3.6: the lines it is drawn on */
            u32 R = ((wy0 + r * 8) >> 3) & 63;
            u64_t sp = r < HUD_ROWS ? H->sup[r] : 0;
            for (int c = 0; c < 48; c++) {
                int x = F->fit[i].x[c]; if (x == FIT_NONE || ((sp >> c) & 1)) continue;
                u32 Cc = ((64 + s1x + c * 8) >> 3) & 63, idx = (R & 0x1F) + (Cc << 5) + ((R & 0x20) << 6);
                const u16 *cp = S1P(m, idx);
                if (F->fit[i].w) draw_cell8_sq(cp[0], cp[1], Cc & 1, x, F->fit[i].w, r * 8 - (int)(pk[d].s1y & 7), y0, y1);
                else draw_cell8(cp[0], cp[1], Cc & 1, F->fit[i].X + x * 8, r * 8 - (int)(pk[d].s1y & 7), y0, y1);
            }
        }
    }
#ifdef PROFT
    prof_t[0] += *(volatile u32 *)((u32)&prof_clk | 0x20000000) - pq;
#endif
    if (F->psy >= 0 && F->psy < y1 && F->psy + 16 > y0) {
        static const char ps[] = "PRESS START";
        for (int i = 0; i < 11; i++) {
            if (ps[i] == ' ') continue;
            int L = ps[i] - 'A'; u32 tc = 0xD400 + ((L >> 3) << 5) + ((L & 7) << 1);
            for (int q = 0; q < 4; q++) draw_cell8(tc + (q & 1) + (q >> 1) * 0x10, F->psa, q & 1, F->psx + i * 16 + (q & 1) * 8, F->psy + (q >> 1) * 8, y0, y1);
        }
    }
    if (H->n || H->nt) {
        for (int i = 0; i < H->n; i++) { const hcell_t *o = &H->c[i]; draw_cell8(o->code, o->attr, o->half, o->x, o->y, y0, y1); }
        for (int i = 0; i < H->nt; i++) for (int q = 0; H->txt[i].t[q]; q++) hud_char(H->txt[i].x + q * 8, H->txt[i].y, (u8)H->txt[i].t[q], y0, y1);
    }
}
static void draw_tile32(u32 code, int sx, int sy, const u8 *L, const u16 *T, int fx, int fy, int y0, int y1)
{
    u32 ent = ((const u32 *)(CART + C_S3TAB))[code & 0x1FFF];
    if (!ent) return;
    int r0 = ent >> 27, r1 = (ent >> 22) & 31;
    const u8 *src = (const u8 *)(CART | (ent & 0x3FFFFF));
    int clip = sx < 0 || sx > SCR_W - 32;
    for (int r = r0; r <= r1; r++, src += 16) {
        int y = fy ? sy + 31 - r : sy + r;
        if (y < y0 || y >= y1) continue;
        volatile u8 *d = OVR + y * SCR_W;
        if (!clip) {
            d += sx;
            if (!(sx & 1)) {
                volatile u16 *w = (volatile u16 *)d;
                if (!fx) for (int i = 0; i < 16; i++) w[i] = T[src[i]];
                else for (int i = 0; i < 16; i++) w[15 - i] = sw8(T[src[i]]);
            }
            else {   /* V3.6: odd x: words through the pair table (the middle byte of two) */
                volatile u16 *w = (volatile u16 *)(d + 1);
                if (!fx) { d[0] = L[src[0] >> 4]; for (int i = 0; i < 15; i++) w[i] = T[(u8)((src[i] << 4) | (src[i + 1] >> 4))]; d[31] = L[src[15] & 15]; }
                else { d[0] = L[src[15] & 15]; for (int i = 0; i < 15; i++) w[i] = T[(src[15 - i] & 0xF0) | (src[14 - i] & 15)]; d[31] = L[src[0] >> 4]; }
            }
        } else {
            if (!fx) for (int i = 0; i < 16; i++) { u32 b = src[i]; px(d, sx + 2 * i, L[b >> 4]); px(d, sx + 2 * i + 1, L[b & 15]); }
            else for (int i = 0; i < 16; i++) { u32 b = src[i]; px(d, sx + 31 - 2 * i, L[b >> 4]); px(d, sx + 30 - 2 * i, L[b & 15]); }
        }
    }
}
static void draw_scroll2(int d, int y0, int y1, ptab_t *P)
{
    const u16 *m = (const u16 *)gptr(pk[d].s2base);
    u32 wx = pk[d].xo + pk[d].s2x, wy0 = YOFS + pk[d].s2y;
    int fxo = wx & 15;
    for (int ys = y0 - (int)((wy0 + y0) & 15); ys < y1; ys += 16) {
        u32 R = ((wy0 + ys) >> 4) & 63;
        for (int c = 0; c < 21; c++) {
            u32 Cc = ((wx >> 4) + c) & 63, idx = (R & 0xF) + (Cc << 4) + ((R & 0x30) << 6);
            u32 attr = m[idx * 2 + 1];
            { const u8 *L = lut + 0x400 + (attr & 31) * 16; draw_tile16(m[idx * 2], c * 16 - fxo, ys, L, pair_tab(P, L), attr & 0x20, attr & 0x40, y0, y1); }
        }
    }
}
static void draw_scroll3(int d, int y0, int y1, ptab_t *P)
{
    const u16 *m = (const u16 *)gptr(pk[d].s3base);
    u32 wx = pk[d].xo + pk[d].s3x, wy0 = YOFS + pk[d].s3y;
    int fxo = wx & 31;
    for (int ys = y0 - (int)((wy0 + y0) & 31); ys < y1; ys += 32) {
        u32 R = ((wy0 + ys) >> 5) & 63;
        for (int c = 0; c < 11; c++) {
            u32 Cc = ((wx >> 5) + c) & 63, idx = (R & 7) + (Cc << 3) + ((R & 0x38) << 6);
            u32 attr = m[idx * 2 + 1];
            { const u8 *L = lut + 0x600 + (attr & 31) * 16; draw_tile32(m[idx * 2], c * 32 - fxo, ys, L, pair_tab(P, L), attr & 0x20, attr & 0x40, y0, y1); }
        }
    }
}
__attribute__((section(".romcode"), noinline)) static void draw_scroll3_fen(int d, int y0, int y1, ptab_t *P, int hi)   /* V3.29 hi: only the cells over the sprites (CPS-B priority group) */
{
    const u16 *m = (const u16 *)gptr(pk[d].s3base);
    u32 wx = pk[d].xo + pk[d].s3x, wy0 = YOFS + pk[d].s3y;
    int fxo = wx & 31;
    for (int ys = y0 - (int)((wy0 + y0) & 31); ys < y1; ys += 32) {
        u32 R = ((wy0 + ys) >> 5) & 63;
        for (int c = 0; c < 11; c++) {
            u32 Cc = ((wx >> 5) + c) & 63, idx = (R & 7) + (Cc << 3) + ((R & 0x38) << 6);
            u32 attr = m[idx * 2 + 1];
            if ((hi && !(pk[d].pm[(attr >> 7) & 3] & 0x7FFF)) || !fen_code(m[idx * 2])) continue;
            { const u8 *L = lut + 0x600 + (attr & 31) * 16; draw_tile32(m[idx * 2], c * 32 - fxo, ys, L, pair_tab(P, L), attr & 0x20, attr & 0x40, y0, y1); }
        }
    }
}
/* V3.29: the crowd (pk.fen 4) in scenes 7 / 8; its cells whose CPS-B priority group puts them over the sprites are drawn again after
   the sprites (draw_scroll3_fen hi; the MD background has them blank, so a punch alone would show the floor) */
static void crowd_fen(pk_t *h, u32 sc) { if (!h->fen && h->bgon && (sc == 7 || sc == 8) && (h->lctl & 0x04) && h->img < 13) h->fen = 4; }
/* V3.20: scroll3 above the sprites (layer control e.g. 0x1C9C: trees, a boat's side, pillars in front of the players) with the
   MD background: the sprite pixels under scroll3's opaque pixels are punched through (colour 0) so the MD plane (scroll3, shown
   as plane A by the layer swap) covers them.  Needs the scene's scroll3 tiles in the image (mkgfx S3X) */
static int ssf_cur;
/* V3.24: a tile row at a time: the row's 32 pixels become one mask (8 pixels per long read from the cart; bit 31 - k is
   pixel k, so for a mirrored tile bit k is screen column sx + k), then the frame buffer is cleared a word (2 pixels) at a time */
__attribute__((section(".rom5code"), noinline, optimize("Os"))) static void punch_tile32(u32 code, int sx, int sy, int fx, int fy, int y0, int y1, u32 mask)
{
    if ((code & 0x1FFF) < 0x1C00) return;                       /* (s3tab entries below 0x1C00 hold sprite tiles in gameplay images) */
    u32 ent = ((const u32 *)(CART + C_S3TAB))[code & 0x1FFF];
    if (!ent || sx <= -32 || sx >= SCR_W) return;
    int r0 = ent >> 27, r1 = (ent >> 22) & 31;
    u32 clip = 0xFFFFFFFF;                                       /* screen columns 0 .. SCR_W - 1 */
    if (sx < 0) clip = fx ? clip << -sx : clip >> -sx;
    if (sx > SCR_W - 32) clip &= fx ? 0xFFFFFFFFu >> (32 - (SCR_W - sx)) : ~(0xFFFFFFFFu >> (SCR_W - sx));
    const u32 *src = (const u32 *)(CART | (ent & 0x3FFFFF));
    for (int r = r0; r <= r1; r++, src += 4) {
        int y = fy ? sy + 31 - r : sy + r;
        if (y < y0 || y >= y1) continue;
        u32 M = 0;
        for (int j = 0; j < 4; j++) {
            u32 w = src[j], o;
            if (mask == 0x7FFF) { o = ~w; o |= o >> 1; o |= o >> 2; o &= 0x11111111; }   /* nibble k (from the right) not 15 */
            else { o = 0; for (int k = 0; k < 32; k += 4) o |= ((mask >> ((w >> k) & 15)) & 1) << k; }
            o = (o | o >> 3) & 0x03030303; o = (o | o >> 6) & 0x000F000F; o = (o | o >> 12) & 0xFF;   /* bit k: pixel 8j + 7 - k */
            M |= o << (24 - 8 * j);
        }
        M &= clip;
        if (!M) continue;
        volatile u16 *q = (volatile u16 *)(FB + y * SCR_W) + (sx >> 1);
        u32 t, odd = sx & 1;
        do {                                                     /* t: bit 1 the even (left, high byte) pixel of the word, bit 0 the odd */
            if (!fx) { t = M >> (30 + odd); M <<= 2 - odd; }
            else { t = M & (odd ? 1 : 3); t = (t >> 1) | ((t & 1) << 1); if (odd) t >>= 1; M >>= 2 - odd; }
            odd = 0;
            if (t == 3) *q = 0; else if (t == 2) *q &= 0x00FF; else if (t == 1) *q &= 0xFF00;
            q++;
        } while (M);
    }
}
/* V3.20: the screen columns (16 pixels) with sprite pixels in lines y0-y1 */
__attribute__((section(".romcode3"), noinline)) static u32 spr_cols(int d, int y0, int y1)
{
    u32 cm = 0;
    { const u16 *e = pk_spr[d];
      for (int i = 0; i < pk[d].nspr; i++) {
        const u16 *t = e + i * 4; int nx = ((t[3] >> 8) & 15) + 1, ny = ((t[3] >> 12) & 15) + 1;
        int py = (int)(t[1] & 0x1FF) - YOFS; if (py >= y1 || py + ny * 16 <= y0) continue;
        int px = (int)(t[0] & 0x1FF) - pk[d].xo, px1 = px + nx * 16;   /* (dialog sprites: the camera window; a column more or less is harmless) */
        if (px1 <= 0 || px >= SCR_W) continue;
        if (px < 0) px = 0;
        if (px1 > SCR_W) px1 = SCR_W;
        for (int k = px >> 4; k <= (px1 - 1) >> 4; k++) cm |= 1u << k;
      } }
    return cm;
}
__attribute__((section(".rom2code"), noinline, optimize("Os"))) static void punch_scroll3(int d, int y0, int y1, int hi)
{
    const u16 *m = (const u16 *)gptr(pk[d].s3base);
    u32 wx = pk[d].xo + pk[d].s3x, wy0 = YOFS + pk[d].s3y;
    int fxo = wx & 31;
    const u16 *pm = pk[d].pm;
    for (int ys = y0 - (int)((wy0 + y0) & 31); ys < y1; ys += 32) {
        u32 cm = spr_cols(d, ys, ys + 32);   /* V3.24: per tile row (was the whole band) */
        if (!cm) continue;
        u32 R = ((wy0 + ys) >> 5) & 63;
        for (int c = 0; c < 11; c++) {
            int x0 = c * 32 - fxo, k0 = x0 < 0 ? 0 : x0 >> 4, k1 = (x0 + 31) >> 4;
            if (!((cm >> k0) & ((2u << (k1 - k0)) - 1))) continue;
            u32 Cc = ((wx >> 5) + c) & 63, idx = (R & 7) + (Cc << 3) + ((R & 0x38) << 6);
            u32 attr = m[idx * 2 + 1], mk = 0x7FFF;
            if (hi) { mk = pm[(attr >> 7) & 3] & 0x7FFF; if (!mk) continue; }   /* V3.20: the CPS-B priority pens of scroll3 right under the sprites */
            punch_tile32(m[idx * 2], x0, ys, attr & 0x20, attr & 0x40, y0, y1, mk);
        }
    }
}
static void draw_band0(int d, int b, int y0, int y1, int pc)   /* pc: CPU (0 master, 1 slave): its pair tables */
{
    if (y1 <= y0) return;
    PT0();
    clear_band(d, b, y0, y1);
    if (UI.page == UI_CRED) { band_done(b, y0, y1); return; }   /* V3.16: the port's credit page: nothing of the game under it */
    PT(3);
    ptab_t *P = &ptab[pc]; P->key = 0; P->c = pc; PTAB2[pc].key = 0; ptab_miss[pc] = 0;   /* master draws from line 0, the slave from the split */
    u32 lc = pk[d].lctl, lsh = lc >> 6, pl = 0, sdone = 0;
    for (int k = 0; k < 4; k++, pl = lsh & 3, lsh >>= 2) {
        u32 l = lsh & 3;
        if (l == 0) {
            sdone = 1;
#ifndef NOSPR
            draw_sprites(d, y0, y1, P);
            PT(4);
#endif
#ifndef NOPUNCH
            if (k > 0 && pl == 2 && (lc & 0x08)) draw_scroll2_hi(d, y0, y1);
            else if (k > 0 && pl == 3 && (lc & 0x04) && pk[d].bgon && (pk[d].pm[1] | pk[d].pm[2] | pk[d].pm[3]) && pk[d].img < 13 && (ssf_cur & 0xFF) < 13 && !(MARS_SYS_COMM12 & 0x8000)) { punch_scroll3(d, y0, y1, 1); if (pk[d].fen == 4) { fenm = 4; draw_scroll3_fen(d, y0, y1, P, 1); } }
            PT(5);
#endif
        }
#ifndef NOS1
        else if (l == 1 && (lc & 0x10)) { draw_scroll1(d, y0, y1, P); PT(6); }
#endif
        else if (pk[d].fen && l == 3 && (lc & 0x04)) { fenm = pk[d].fen; if (sdone && pk[d].img < 13 && (ssf_cur & 0xFF) < 13 && !(MARS_SYS_COMM12 & 0x8000)) punch_scroll3(d, y0, y1, 0); if (fenm >= 2) draw_scroll3_fen(d, y0, y1, P, 0); PT(15); }   /* V3.24: stage 8's fence / scaffold: on the MD (brk_track) */
        else if (pk[d].bgon && sdone && l == 3 && (lc & 0x04) && pk[d].img < 13 && (ssf_cur & 0xFF) < 13 && !(MARS_SYS_COMM12 & 0x8000)) { punch_scroll3(d, y0, y1, 0); PT(15); }   /* V3.20 (code in the character banks: gameplay only) */
        else if (!pk[d].bgon) {
            if (l == 2 && (lc & 0x08)) { draw_scroll2(d, y0, y1, P); PT(1); }
            else if (l == 3 && (lc & 0x04)) { draw_scroll3(d, y0, y1, P); PT(2); }
        }
    }
    band_done(b, y0, y1);
}

/* V3.6 band skip: a 16-line band whose inputs (sprites, map cells, scroll, palette slots, HUD, text) are the same as
   the last time this frame buffer got it keeps its pixels.  bsig: per buffer, the signature it holds; bskip: the bands
   this frame does not draw (decided by the master before the go, read by both CPUs) */
#define NBAND (SCR_H / 16)
static u32 bsig[2][NBAND] __attribute__((section(".h1"), aligned(4))); static u32 bskip;
static int rows_dirty(int L, u32 wy0, int y0, int y1, int sh)   /* map rows of layer L (tile 1 << sh lines) over lines y0..y1 written? */
{
    u32 m = (1u << sh) - 1;
    for (int ys = y0 - (int)((wy0 + y0) & m); ys < y1; ys += 1 << sh) { u32 R = ((wy0 + ys) >> sh) & 63; if (CT(&mdirt[2 * L + (R >> 5)])[0] & bit32[R & 31]) return 1; }
    return 0;
}
static void draw_run(int d, int b, int y0, int y1, int pc)
{
    draw_band0(d, b, y0, y1, pc);
    /* the game wrote the map rows this used while it was drawn: what is here may not be what the signature says */
    const pk_t *K = &pk[d];
    if (rows_dirty(0, YOFS + K->s1y, y0, y1, 3) || ((!K->bgon || (K->pm[1] | K->pm[2] | K->pm[3])) && rows_dirty(1, YOFS + K->s2y, y0, y1, 4))
        || (!K->bgon && rows_dirty(2, YOFS + K->s3y, y0, y1, 5)) || (MARS_SYS_COMM12 & 0x8000))
        for (int k = y0 >> 4; k <= (y1 - 1) >> 4; k++) CT(&bsig[b][k])[0] = 0;
}
#ifdef BSCHK   /* test build: draw every band; count the skipped ones whose pixels came out different */
volatile u32 bschk_bad, bschk_n, bschk_band, bschk_stamp, bschk_rec[4];
__attribute__((section(".romcode3"), noinline)) static u32 fbsum(int y0, int y1) { u32 h = 0; for (int y = y0; y < y1; y++) { volatile u32 *p = (volatile u32 *)(FB + y * SCR_W); for (int i = 0; i < SCR_W / 4; i++) h = h * 31 + p[i]; } return h; }
__attribute__((section(".romcode3"), noinline)) static void draw_band(int d, int b, int y0, int y1)
{
    u32 sk = CT(&bskip)[0]; int pc = y0 != 0;
    for (int y = y0; y < y1; ) {
        int k = y >> 4, ye = (k + 1) * 16; if (ye > y1) ye = y1;
        int chk = (sk >> k) & 1 && k > 0 && !UI.title && UI.page == UI_NONE && sk != 0xFFFFFFFF;
        u32 h0 = chk ? fbsum(y, ye) : 0;
        if (chk) { u32 *sv = (u32 *)0x0601F000; for (int yy = y; yy < ye; yy++) for (int i = 0; i < SCR_W / 4; i++) sv[(yy - y) * 80 + i] = ((volatile u32 *)(FB + yy * SCR_W))[i]; }
        if (chk && fbsum(y, ye) != h0) CT(&bschk_stamp)[0] += 0x10000;
        draw_run(d, b, y, ye, pc);
        if (chk) { u32 h1 = fbsum(y, ye); clear_band(d, b, y, ye); draw_band0(d, b, y, ye, pc); if (fbsum(y, ye) != h1) { CT(&bschk_stamp)[0] += 0x1000000; } }
        if (chk && CT(&bsig[b][k])[0]) { CT(&bschk_n)[0]++; if (fbsum(y, ye) != h0) { CT(&bschk_bad)[0]++; CT(&bschk_band)[0] = k | vcount << 8;
            u32 *sv = (u32 *)0x0601F000; volatile u32 *rec = (volatile u32 *)(0x20000000 | 0x06001F00);
            for (int yy = y; yy < ye; yy++) for (int i = 0; i < SCR_W / 4; i++) { u32 o = sv[(yy - y) * 80 + i], nw = ((volatile u32 *)(FB + yy * SCR_W))[i];
                if (o != nw) { extern volatile u32 bschk_rec[4]; CT(&bschk_rec[0])[0] = yy << 16 | i * 4; CT(&bschk_rec[1])[0] = o; CT(&bschk_rec[2])[0] = nw; CT(&bschk_rec[3])[0] = d | (y0 != 0) << 4 | b << 8 | y << 16 | ye << 24; yy = ye; break; } }
            (void)rec; } }
        y = ye;
    }
}
#else
static void draw_band(int d, int b, int y0, int y1)
{
    u32 sk = CT(&bskip)[0]; int pc = y0 != 0;
    if (!sk) { draw_run(d, b, y0, y1, pc); return; }
    int ra = -1;
    for (int y = y0; y < y1; ) {
        int k = y >> 4, ye = (k + 1) * 16; if (ye > y1) ye = y1;
        if ((sk >> k) & 1) { if (ra >= 0) { draw_run(d, b, ra, y, pc); ra = -1; } }
        else if (ra < 0) ra = y;
        y = ye;
    }
    if (ra >= 0) draw_run(d, b, ra, y1, pc);
}
#endif

/* ---- text (debug) ---- */
static void putc_at(int x, int y, int ch, int col)
{
    int k = 0; while (font_chr[k] && font_chr[k] != ch) k++;
    if (!font_chr[k]) return;
    dmark(y, y + 7, x, x + 4);
    for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) {
        volatile u8 *f = FB + (y + r) * SCR_W + x + c;
        *f = (font_bits[k][r] & (0x10 >> c)) ? col : 0;
    }
}
static void puts_at(int x, int y, const char *s, int col) { while (*s) { putc_at(x, y, *s++, col); x += 6; } }
static void putn_at(int x, int y, u32 v, int nd, int col) { char b[12]; for (int i = nd - 1; i >= 0; i--) { b[i] = '0' + v % 10; v /= 10; } b[nd] = 0; puts_at(x, y, b, col); }
static void puth_at(int x, int y, u32 v, int nd, int col) { char b[12]; for (int i = nd - 1; i >= 0; i--) { b[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; } b[nd] = 0; puts_at(x, y, b, col); }

/* ---- frames ---- */
static volatile int flip_pending; static u16 flip_from;
static volatile u32 frame_go, go_pk, go_split, slave_done, boot_done;
#ifdef PUNCHNOWRITE
volatile u32 pn_cnt;
#endif
volatile u32 frames_drawn; static u32 fps_show, fps_f0, fps_v0;
#ifdef IVHIST
volatile u32 ivh[8];
#endif
static u16 cam_seq, flip_seq; static volatile u32 flip_vc;
static void cram_upload(void)
{
    /* the new frame is on screen: tell the MD to apply the camera it prepared for it (COMM6 bits 12-15),
       still inside this vblank, so the MD planes and the 32X frame change together */
    MARS_SYS_COMM6 = (MARS_SYS_COMM6 & 0x0FFF) | (flip_seq << 12);
    volatile u16 *c = &MARS_CRAM; const u16 *s = cram;
    for (int i = 0; i < 256; i++) c[i] = s[i];
#ifdef IVHIST   /* measurement builds: vblanks between flips (1 = 60 fps ... 2 = 30 fps), 7 = 7 or more */
    { extern volatile u32 ivh[8]; static u32 last; u32 k = vcount - last; last = vcount; ivh[k > 7 ? 7 : k]++; }
#endif
    flip_vc = vcount;
    flip_pending = 0;
}
void render_vint(void)
{
    if (flip_pending) {
        while ((MARS_VDP_FBCTL & MARS_VDP_FS) == flip_from && (MARS_VDP_FBCTL & MARS_VDP_VBLK)) ;
        if ((MARS_VDP_FBCTL & MARS_VDP_FS) != flip_from) cram_upload();
    }
}
static void cam_publish(int d)
{
    /* to the MD (md/bg.c), at the start of drawing a frame so the MD can load the tiles meanwhile:
       COMM4 scroll2 x, COMM6 bits 0-11 scroll2 y, COMM14 scroll3 x, COMM2 = bg on << 15 | seq << 11 | scroll3 y.
       The MD applies it when cram_upload() reports that seq on screen. */
    const pk_t *h = &pk[d];
    int dx = h->xo - XOFS;                 /* window moved for a dialog: the MD planes follow */
    MARS_SYS_COMM4 = h->s2x + dx; MARS_SYS_COMM14 = (h->sm ? 0xF00 + ((h->s3x - 0xF00) & 0xFF) : h->s3x) + dx;   /* (V3.25 h->sm: ending_extra) */
    __asm__ volatile("stc sr,r0; or #0xF0,r0; ldc r0,sr" ::: "r0");
    { int i2 = 0, i3 = 0; for (int k = 0; k < 4; k++) { int v = (h->lctl >> (6 + 2 * k)) & 3; if (v == 2) i2 = k; else if (v == 3) i3 = k; }
      MARS_SYS_COMM6 = (MARS_SYS_COMM6 & 0xF000) | (i3 > i2 ? 0x800 : 0) | (h->s2y & 0x7FF); }   /* V3.18: bit 11: scroll3 over scroll2 (stages 7, 8: fences, trees, logs) */
    __asm__ volatile("stc sr,r0; and #0x0F,r0; ldc r0,sr" ::: "r0");
    cam_seq = (cam_seq + 1) & 15;
    MARS_SYS_COMM2 = (h->bgon << 15) | (cam_seq << 11) | (h->s3y & 0x7FF);
}
static void flip_request(void)
{
    flip_from = MARS_VDP_FBCTL & MARS_VDP_FS;
    flip_pending = 1;
    MARS_VDP_FBCTL = flip_from ^ 1;
}
static void init_linetable(void)
{
    volatile u16 *f = &MARS_FRAMEBUFFER;
    for (int i = 0; i < 256; i++) f[i] = 0x100 + (i < SCR_H ? i : SCR_H - 1) * (SCR_W / 2);
    volatile u32 *p = (volatile u32 *)(FB);
    for (int i = 0; i < SCR_W * SCR_H / 4; i++) p[i] = 0;
}
__attribute__((section(".romcode3"))) void render_init(void)
{
    for (int b = 0; b < 16; b++) for (int v = 0; v < 16; v++) t5[b][v] = (v * 0x11 * (0x0F + b * 2) / 0x2D) >> 3;
    for (int i = 0; i < 512; i++) ch_k[i] = 0;
    { const u8 *b = (const u8 *)(CART + C_S1BLANK);
      for (int k = 0; k < 0x400; k++) { u32 v = 0; for (int i = 0; i < 8; i++) v |= ((b[(8*k+i) & 0xFFF] >> (k >> 9)) & 1) << i; S1BL[k] = v; } }
    cram[0] = 0; nslots = 0;
    cram[255] = 0x7FFF; nslots = 0;
    for (int i = 0; i < 12; i++) cram[243 + i] = ui_cols[i];
    while (!(MARS_VDP_FBCTL & MARS_VDP_VBLK)) ;
    MARS_VDP_DISPMODE = MARS_VDP_MODE_256 | MARS_VDP_PRIO_32X;
    init_linetable();
    { u16 cur = MARS_VDP_FBCTL & MARS_VDP_FS; MARS_VDP_FBCTL = cur ^ 1; while ((MARS_VDP_FBCTL & MARS_VDP_FS) == cur) ; }
    init_linetable();
#ifdef DIRTY
    for (int b = 0; b < 2; b++) for (int y = 0; y < SCR_H; y++) { DSP[b][y][0] = 0; DSP[b][y][1] = SCR_W / 4 - 1; }
#endif
    while (!(MARS_VDP_FBCTL & MARS_VDP_VBLK)) ;
    { volatile u16 *c = &MARS_CRAM; for (int i = 0; i < 256; i++) c[i] = 0; c[255] = 0x7FFF; }
    CT(&boot_done)[0] = 0x600DB007;
}
void render_bad(u32 pc)
{
    for (int k = 0; k < 2; k++) {
        puts_at(8, 8, "NO CODE AT", 255); puth_at(74, 8, pc & 0xFFFFFF, 6, 255);
        volatile u16 *c = &MARS_CRAM; c[255] = 0x7FFF;
        u16 cur = MARS_VDP_FBCTL & MARS_VDP_FS; MARS_VDP_FBCTL = cur ^ 1;
        for (volatile int i = 0; i < 200000; i++) ;
    }
}


/* ---- title menu / Options page (arcade 8x8 font: scroll1 code 0xD000 + ASCII, pens 1-5 gradient, 0xD shadow) ---- */
static const u16 ui_cols[12] = {
    0x0000, (8 << 10) | (2 << 5) | 2,
    (28 << 10) | (18 << 5) | 16, (30 << 10) | (22 << 5) | 20, (31 << 10) | (25 << 5) | 24, (31 << 10) | (28 << 5) | 28, (31 << 10) | (31 << 5) | 31,
    (0 << 10) | (14 << 5) | 28, (0 << 10) | (20 << 5) | 31, (4 << 10) | (24 << 5) | 31, (10 << 10) | (28 << 5) | 31, (20 << 10) | (31 << 5) | 31 };
__attribute__((section(".romcode3"), noinline)) static void ui_text(int x, int y, const char *t, int hi)
{
    int base = hi ? UI_HI : UI_NORM;
    for (; *t; t++, x += 8) {
        u32 ch = (u8)*t; if (ch == ' ' || ch < 0x20 || ch > 0x7F) continue;
        const u8 *g = s1half(ch);
        dmark(y, y + 8, x, x + 7);
        for (int r = 0; r < 8; r++) {
            volatile u8 *d = FB + (y + r) * SCR_W + x;
            for (int i = 0; i < 4; i++) {
                u32 b = g[r * 4 + i], p0 = b >> 4, p1 = b & 15;
                if (p0 != 15) d[2 * i] = p0 == 13 ? UI_SHADOW : (p0 >= 1 && p0 <= 5) ? base + p0 - 1 : base + 4;
                if (p1 != 15) d[2 * i + 1] = p1 == 13 ? UI_SHADOW : (p1 >= 1 && p1 <= 5) ? base + p1 - 1 : base + 4;
            }
        }
    }
}
__attribute__((section(".romcode3"), noinline)) static int ui_len(const char *t) { int n = 0; while (t[n]) n++; return n; }
__attribute__((section(".romcode3"), noinline)) static void ui_center(int y, const char *t, int hi) { ui_text((SCR_W - ui_len(t) * 8) / 2, y, t, hi); }
__attribute__((section(".romcode3"), noinline)) static void ui_box(int x0, int y0, int x1, int y1, int c)
{
    dmark(y0, y1, x0, x1 - 1);
    for (int y = y0; y < y1; y++) { volatile u8 *d = FB + y * SCR_W; for (int x = x0; x < x1; x++) d[x] = c; }
}
__attribute__((section(".romcode"), noinline)) static void ui_draw(void)
{
    static const char *const onoff[2] = { "OFF", "ON" };
    if (UI.page == UI_OPTIONS) {
        ui_box(0, 0, SCR_W, SCR_H, UI_BOX);
        ui_center(32, "OPTIONS", 1);
        static const char *const lab[OPT_N] = { "STAGE", "LIVES", "INVINCIBLE", "FULL-SCREEN ATTACK", "URA MODE (BLUE FLAME)", "EX BUTTONS Y/Z (URA)", "MUSIC", "SOUND EFFECTS", "BUTTON TEST", "SOUND TEST", "EXIT" };
        for (int i = 0; i < OPT_N; i++) {
            int y = 48 + i * 11, hi = UI.cur == i;
            if (hi) ui_text(32, y, ">", 1);
            ui_text(48, y, lab[i], hi);
            char v[8] = { 0 };
            if (i == OPT_STAGE) { v[0] = '1' + UI.stage; }
            else if (i == OPT_LIVES) { if (UI.lives >= 10) { v[0] = 'I'; v[1] = 'N'; v[2] = 'F'; } else v[0] = '0' + UI.lives; }
            else if (i == OPT_INV || i == OPT_FSA || i == OPT_URA || i == OPT_EX) { const char *o = onoff[(i == OPT_INV ? UI.inv : i == OPT_FSA ? UI.fsa : i == OPT_URA ? UI.ura : UI.ex) & 1]; for (int k = 0; o[k]; k++) v[k] = o[k]; }
            else if (i == OPT_MUSIC || i == OPT_SFX) { int l = i == OPT_MUSIC ? UI.music : UI.sfx; if (l >= 10) { v[0] = '1'; v[1] = '0'; } else v[0] = '0' + l; }
            if (v[0]) ui_text(240, y, v, hi);
        }
        ui_center(176, "UP/DOWN SELECT  LEFT/RIGHT CHANGE", 0);
        ui_center(192, "B ENTER  A/C BACK  START EXIT", 0);
    } else if (UI.page == UI_SND) {
        ui_box(0, 0, SCR_W, SCR_H, UI_BOX);
        ui_center(32, "SOUND TEST", 1);
        static const char *const rl[3] = { "MUSIC", "HEROES", "OTHERS" };
        static const char *const hn[5] = { "GUAN YU", "ZHANG FEI", "ZHAO YUN", "HUANG ZHONG", "WEI YAN" };
        static const char hx[] = "0123456789ABCDEF";
        for (int r = 0; r < 3; r++) {
            int y = 64 + r * 24, hi = UI.st_row == r, i = UI.st_i[r];
            if (hi) ui_text(24, y, ">", 1);
            ui_text(40, y, rl[r], hi);
            u32 code = r == 0 ? 0x60 + i : r == 1 ? st_hero[i] : st_oth[i];
            char v[12] = { 0 }; int n = r == 0 ? i + 1 : i + 1;
            v[0] = '0' + n / 100 % 10; v[1] = '0' + n / 10 % 10; v[2] = '0' + n % 10; v[3] = ' '; v[4] = '(';
            v[5] = hx[(code >> 8) & 15]; v[6] = hx[(code >> 4) & 15]; v[7] = hx[code & 15]; v[8] = ')';
            ui_text(120, y, v, hi);
            if (r == 1) ui_text(208, y, hn[st_hero_c[i]], hi);
            if (r == 0 && UI.st_play) ui_text(208, y, UI.st_play == 1 ? "PLAYING" : "PAUSED", 1);
        }
        ui_center(152, "UP/DOWN SELECT  LEFT/RIGHT NUMBER", 0);
        ui_center(166, "B PLAY/PAUSE  A/C STOP/BACK", 0);
        ui_center(180, "START TITLE", 0);
    } else if (UI.page == UI_BTEST) {
        ui_box(0, 0, SCR_W, SCR_H, UI_BOX);
        ui_center(32, "BUTTON TEST", 1);
        ui_center(48, UI.six ? "6 BUTTON PAD" : "3 BUTTON PAD", 0);
        static const char *const bn[12] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "START", "X", "Y", "Z", "MODE" };
        for (int i = 0; i < 12; i++) {
            if (!UI.six && i >= 8) break;
            ui_text(64 + (i & 1) * 112, 72 + (i >> 1) * 14, bn[i], (UI.pad >> i) & 1);
        }
        ui_center(176, "HOLD ANY BUTTON 1 SEC TO EXIT", 0);
    } else if (UI.page == UI_PAUSE) {
        ui_box(96, 72, 224, 152, UI_BOX);
        ui_center(80, "PAUSE", 1);
        static const char *const pl[PS_N] = { "CONTINUE", "OPTIONS", "TITLE" };
        for (int i = 0; i < PS_N; i++) {
            int y = 100 + i * 16, hi = UI.cur == i;
            ui_text(112, y, hi ? ">" : " ", 1); ui_text(128, y, pl[i], hi);
        }
    } else if (UI.page == UI_CRED) {
        ui_box(0, 0, SCR_W, SCR_H, 0);
        ui_center(56, "32X CD PORT", 1);
        ui_center(76, "MANA", 1);
        ui_center(120, "FONTS", 0);
        ui_center(140, "SOURCE HAN SERIF TC", 0);
        ui_center(154, "FUSION PIXEL FONT", 0);
        ui_center(176, "SIL OPEN FONT LICENSE 1.1", 0);
    } else if (UI.title) {
        ui_box(104, 166, 216, 192, 0);
        ui_text(120, 168, UI.cur == 0 ? ">" : " ", 1); ui_text(136, 168, "START", UI.cur == 0);
        ui_text(120, 181, UI.cur == 1 ? ">" : " ", 1); ui_text(136, 181, "OPTIONS", UI.cur == 1);
        ui_box(SCR_W - 10 * 8 - 4, 179, SCR_W, 191, 0); ui_text(SCR_W - 10 * 8, 181, "PORT:MANA", 0);   /* one character from the right edge */
    }
}

/* SSF: the scene's sprite image must be in slots 6-7 (0xFF7F88 scene, 0xFF6322 mode 4/8/0x0C = in a stage) */
static int ssf_cur = -1;      /* (declared above) nothing mapped yet: the first frame switches */
/* V3.1: slot 5 holds a bank with the URA code (character banks 5-9, demo banks 42-45) and no switch is running */
#ifdef S1MCHK
int s1m_game(void) { int i = ssf_cur & 0xFF; return ssf_cur >= 0 && !(MARS_SYS_COMM12 & 0x8000) && (i < 13 || i >= 15); }
#endif
int ura_slot_ok(void) { int i = ssf_cur & 0xFF; return ssf_cur >= 0 && !(MARS_SYS_COMM12 & 0x8000) && (i < 13 || (i >= 15 && i <= 18)); }
/* V3.11: slot-5 character banks 6+m hold the three heroes COMBO[m] (tools/mkrom.py COMBOS: every three of the five) */
#define NCOMBO 10
static const u8 combo_mask[NCOMBO] = { 0x07, 0x0B, 0x13, 0x0D, 0x15, 0x19, 0x0E, 0x16, 0x1A, 0x1C };
__attribute__((section(".romcode3"), noinline)) static void ssf_check(int d)
{
    int want = pk[d].img;
    if (want < 13 || want >= 15) {  /* gameplay / attract demo / the ending (V3.16): the characters of the players in the game */
        u32 m = 0;
        for (int p = 0; p < 3; p++) {
            const u8 *P = SD_WRAM + 0xBE1C + p * 0xE0;
            if (P[0] && P[0x21] < 5) m |= 1 << P[0x21];
        }
        if (!m) m = 1 << (SD_WRAM[0xBE3D] < 5 ? SD_WRAM[0xBE3D] : 0);
        int cur = ssf_cur >= 0 ? ssf_cur >> 8 : -1, k = -1;
        if (cur >= 0 && cur < NCOMBO && (combo_mask[cur] & m) == m) k = cur;          /* keep the bank while it still fits */
        for (int i = 0; i < NCOMBO && k < 0; i++) if ((combo_mask[i] & m) == m) k = i;
        if (k < 0) k = 0;
        if (want == 19 && *(u16 *)(SD_WRAM + 0x6322) == 0x10) k = 15;   /* V3.16: the ending's pictures (mode 0x10): bank 58 (scroll1 part M); the Cao Cao fight: the players' bank */
        want |= k << 8;
    }
    if (want == ssf_cur) {
        if (!(MARS_SYS_COMM12 & 0x8000)) {           /* mapped: the character bases of this bank */
            int img = want & 0xFF;
            const u32 *t = (const u32 *)(CART + 0x2F17C0);
            for (int c = 0; c < 5; c++) CT(&chb[c])[0] = (img < 13 || img >= 15) && (want >> 8) != 15 ? t[c] : 0;
        }
        return;
    }
    if (MARS_SYS_COMM12 & 0x8000) return;            /* the previous switch is still running */
    for (int c = 0; c < 5; c++) CT(&chb[c])[0] = 0;
    MARS_SYS_COMM12 = 0x8000 | want; ssf_cur = want;
}
/* where the 320-pixel window sits in the 384-pixel arcade screen: centred (arcade x 32-351),
   except a dialog box (+ portrait) on a menu screen, which is centred itself (as the Saturn version frames it) */
__attribute__((section(".romcode"), noinline)) static int window_x(int d)
{
    /* dialog boxes sit at arcade x 80-368, a portrait (palette 30, white frame) at 16-80.
       With a portrait: window at arcade 14-334, the portrait's frame 2 pixels from the left edge (the box loses its right
       34 pixels; the Chinese text will be shorter). Box only: window at 40-360 (whole text). Fixed, not following the
       box as it slides in. */
    const u16 *e = pk_spr[d];
    int box = 0, by0 = 9999, by1 = -1, bx0 = 9999, bx1 = -9999;
    for (int i = 0; i < pk[d].nspr; i++) {
        u32 c = e[i * 4 + 2];
        if (c == 0x39E2 || c == 0x39E3 || c == 0x2627 || c == 0x39F2 || c == 0x2508 || c == 0x2607 || c == 0x23FC || c == 0x2617 || c == 0x23EC) {
            int y = e[i * 4 + 1] & 0x1FF, x = (e[i * 4] & 0x1FF) - 64; box = 1; if (x < bx0) bx0 = x; if (x + 16 > bx1) bx1 = x + 16;
            int hh = (((e[i * 4 + 3] >> 12) & 15) + 1) * 16;
            if (y < by0) by0 = y; if (y + hh > by1) by1 = y + hh;
        }
    }
    win_box[d] = box;
    pk[d].dxo = 0; pk[d].dtr = 0;
    if (!box) return XOFS;
    pk[d].dbx = bx0; pk[d].dy0 = by0; pk[d].dy1 = by1;
    /* portrait: any sprite left of the box beside its rows (palace / stage dialogs use different palettes) */
    int px0 = 9999; u32 dpm = 0;
    for (int i = 0; i < pk[d].nspr; i++) {
        const u16 *t = e + i * 4;
        u32 c = t[2];
        if (c == 0x39E2 || c == 0x39E3 || c == 0x2627 || c == 0x39F2 || c == 0x2508 || c == 0x2607 || c == 0x23FC || c == 0x2617 || c == 0x23EC) continue;
        int x = (t[0] & 0x1FF) - 64, y = t[1] & 0x1FF, w = (((t[3] >> 8) & 15) + 1) * 16, hh = (((t[3] >> 12) & 15) + 1) * 16;
        if (x + w <= bx0 + 8 && x + w >= bx0 - 80 && x >= -32 && y + hh > by0 && y < by1) { if (x < px0) px0 = x; dpm |= 1u << (t[3] & 31); }
    }
    pk[d].dpm = dpm;
    /* the camera stays (XOFS); only the dialog (box sprites, portrait, the scroll1 rows beside them) is drawn
       with its own window: the portrait's frame 2 pixels from the left edge */
    if (px0 < 9999) { int o = px0 - 2; if (o < 0) o = 0; if (o > 64) o = 64; pk[d].dxo = 64 + o;
        int r = bx1 - o - (SCR_W - 2); if (r > 0) pk[d].dtr = r; }   /* box end 2 pixels from the right edge */
    return XOFS;                              /* box only: drawn where it is (it points at a character) */
}
#define HM(h, v) ((h) = ((h) ^ (u32)(v)) * 0x01000193u)
static int ssf_cur;
__attribute__((section(".romcode3"), noinline)) static u32 band_skip(int d, int b)
{
    if (CT(&bskip)[0] == 0xFFFFFFFF) { for (int k = 0; k < NBAND; k++) CT(&bsig[0][k])[0] = CT(&bsig[1][k])[0] = 0; }   /* reset: nothing kept */
    const pk_t *K = &pk[d];
    { extern u32 s1lo, s2lo, s3lo; s1lo = K->s1base; s2lo = K->s2base; s3lo = K->s3base; for (int i = 0; i < 6; i++) mdirt[i] = 0; }   /* map writes from now on: draw_run */
    /* only where the 32X draws the backgrounds (title, story, palace, character select): the stages scroll, a skip is rare there */
    { extern u32 mtrack; mtrack = !K->bgon; }
    if ((MARS_SYS_COMM12 & 0x8000) || K->bgon) { for (int k = 0; k < NBAND; k++) CT(&bsig[b][k])[0] = 0; return 0; }   /* (or a graphics bank switch under way) */
    u32 G = 0x811C9DC5u;
    { const u16 *p = (const u16 *)&K->s1base; for (u32 i = 0; i < (sizeof(pk_t) - 8) / 2; i++) HM(G, p[i]); }
    { const u8 *f = (const u8 *)&fitd[d]; for (u32 i = 0; i < sizeof(fit_t); i++) HM(G, f[i]); }
    HM(G, UI.page); HM(G, UI.title); HM(G, UI.cur); HM(G, ssf_cur); HM(G, win_box[d]);   /* V3.9: + the menu cursor (the title cursor waited for the round-robin redraw) */
    u32 h[NBAND], um[4][NBAND];      /* um: palettes used in the band, per colour page (sprites, scroll1, scroll2, scroll3) */
    for (int k = 0; k < NBAND; k++) { h[k] = G + k; um[0][k] = um[1][k] = um[2][k] = um[3][k] = 0; }
    /* sprites, in drawing order */
    const u16 *e = pk_spr[d];
    for (int i = 0; i < K->nspr; i++) {
        const u16 *t = e + i * 4; int ny = ((t[3] >> 12) & 15) + 1;
        u32 v = (u32)t[0] << 16 | t[1], w = (u32)t[2] << 16 | t[3], pb = bit32[t[3] & 31];
        for (int by = 0; by < ny; by++) {
            int py = (int)((t[1] + by * 16) & 0x1FF) - YOFS;
            if (py >= SCR_H || py + 16 <= 0) continue;
            int k0 = py < 0 ? 0 : py >> 4, k1 = (py + 15) >> 4; if (k1 >= NBAND) k1 = NBAND - 1;
            for (int k = k0; k <= k1; k++) { HM(h[k], v); HM(h[k], w); HM(h[k], i); um[0][k] |= pb; }
        }
    }
    /* scroll1 rows: the visible cells (camera window and the dialog's), occupancy, suppressed cells */
    {
        const u16 *m = (const u16 *)gptr(K->s1base); u32 wy0 = YOFS + K->s1y;
        u32 c0 = ((K->xo + K->s1x) >> 3), c1 = ((K->dxo + K->s1x) >> 3);
        for (int k = 0; k < NBAND; k++) {
            int Y = k * 16;
            for (int ys = Y - (int)((wy0 + Y) & 7); ys < Y + 16; ys += 8) {
                int hy = ys + (int)(K->s1y & 7), hr = hy >= 0 && hy < HUD_ROWS * 8 ? hy >> 3 : -1;
                if (hr < 0 || hr >= S1R) continue;
                u64_t o = SCAN[d].occ[hr]; HM(h[k], (u32)o); HM(h[k], (u32)(o >> 32));
                if (hr < HUD_ROWS) { u64 sp = hud[d].sup[hr] | fsup[d][hr]; HM(h[k], (u32)sp); HM(h[k], (u32)(sp >> 32)); }
                u32 R = ((wy0 + ys) >> 3) & 63;
                for (int pass = 0; pass < (K->dxo ? 2 : 1); pass++)
                    for (u32 c = 0; c < 42; c++) { u32 Cc = ((pass ? c1 : c0) + c) & 63; const u16 *cp = S1P(m, (R & 0x1F) + (Cc << 5) + ((R & 0x20) << 6));
                        HM(h[k], (u32)cp[0] << 16 | cp[1]); um[1][k] |= bit32[cp[1] & 31]; }
            }
        }
        /* fitted text: rows of the fit records, all 48 arcade columns */
        for (int i = 0; i < fitd[d].nf; i++) for (int r = fitd[d].fit[i].r0; r <= fitd[d].fit[i].r1; r++) {
            int ys = r * 8 - (int)(K->s1y & 7); u32 R = ((wy0 + r * 8) >> 3) & 63; u32 a = 0, u = 0;
            for (u32 c = 0; c < 48; c++) { u32 Cc = ((64 + K->s1x + c * 8) >> 3) & 63; const u16 *cp = S1P(m, (R & 0x1F) + (Cc << 5) + ((R & 0x20) << 6)); HM(a, (u32)cp[0] << 16 | cp[1]); u |= bit32[cp[1] & 31]; }
            for (int k = ys < 0 ? 0 : ys >> 4; k <= (ys + 7) >> 4 && k < NBAND; k++) { HM(h[k], a); um[1][k] |= u; }
        }
        if (fitd[d].psy >= 0) for (int k = 0; k < NBAND; k++) um[1][k] |= bit32[fitd[d].psa & 31];
    }
    /* HUD cells and text */
    for (int i = 0; i < hud[d].n; i++) { const hcell_t *o = &hud[d].c[i];
        for (int q = o->y >> 4; q <= ((o->y + 7) >> 4) && q < NBAND; q++) { HM(h[q], (u32)(u16)o->x << 16 | o->y << 8 | o->half); HM(h[q], (u32)o->code << 16 | o->attr); um[1][q] |= bit32[o->attr & 31]; } }
    for (int i = 0; i < hud[d].nt; i++) { const u8 *t = (const u8 *)&hud[d].txt[i];
        for (int q = hud[d].txt[i].y >> 4; q <= ((hud[d].txt[i].y + 7) >> 4) && q < NBAND; q++) for (u32 j = 0; j < sizeof(hud[d].txt[i]); j++) HM(h[q], t[j]); }
    HM(h[0], hud[d].n); HM(h[0], hud[d].nt);
    /* scroll2 (drawn here, or its priority punch) and scroll3: the visible cells */
    const u16 *pm = K->pm;
    if (!K->bgon || (pm[1] | pm[2] | pm[3])) {
        const u16 *m = (const u16 *)gptr(K->s2base); u32 wy0 = YOFS + K->s2y, cx = (K->xo + K->s2x) >> 4;
        for (int k = 0; k < NBAND; k++) {
            int Y = k * 16;
            for (int ys = Y - (int)((wy0 + Y) & 15); ys < Y + 16; ys += 16) {
                u32 R = ((wy0 + ys) >> 4) & 63;
                for (u32 c = 0; c < 22; c++) { u32 Cc = (cx + c) & 63, idx = (R & 0xF) + (Cc << 4) + ((R & 0x30) << 6); HM(h[k], (u32)m[idx * 2] << 16 | m[idx * 2 + 1]); um[2][k] |= bit32[m[idx * 2 + 1] & 31]; }
            }
        }
        for (int j = 0; j < 16; j++) { int y = j * 16 - (int)(wy0 & 15); for (int k = y < 0 ? 0 : y >> 4; k <= (y + 15) >> 4 && k < NBAND; k++) HM(h[k], SCAN[d].cov[j]); }
    }
    if (!K->bgon) {
        const u16 *m = (const u16 *)gptr(K->s3base); u32 wy0 = YOFS + K->s3y, cx = (K->xo + K->s3x) >> 5;
        for (int k = 0; k < NBAND; k++) {
            int Y = k * 16;
            for (int ys = Y - (int)((wy0 + Y) & 31); ys < Y + 16; ys += 32) {
                u32 R = ((wy0 + ys) >> 5) & 63;
                for (u32 c = 0; c < 12; c++) { u32 Cc = (cx + c) & 63, idx = (R & 7) + (Cc << 3) + ((R & 0x38) << 6); HM(h[k], (u32)m[idx * 2] << 16 | m[idx * 2 + 1]); um[3][k] |= bit32[m[idx * 2 + 1] & 31]; }
            }
        }
    }
    /* the CRAM slots of the palettes each band uses */
    for (int k = 0; k < NBAND; k++) for (int pg = 0; pg < 4; pg++) {
        u32 u = um[pg][k]; const u32 *l = (const u32 *)(lut + pg * 0x200);
        for (int p = 0; u; p++, u >>= 1) if (u & 1) { const u32 *q = l + p * 4; HM(h[k], q[0]); HM(h[k], q[1]); HM(h[k], q[2]); HM(h[k], q[3]); }
    }
    u32 sk = 0;
    for (int k = 0; k < NBAND; k++) { u32 v = h[k] | 1; if (CT(&bsig[b][k])[0] == v) sk |= 1u << k; CT(&bsig[b][k])[0] = v; }
    /* safety net: one band of each buffer redrawn anyway, in turn (anything the signature missed lasts < 1 second) */
    { static u8 rr[2]; sk &= ~(1u << rr[b]); if (++rr[b] >= NBAND) rr[b] = 0; }
    return sk;
}
/* V3.13/V3.15: while a stage is played (the MD draws the background) the 320-pixel window slides inside the arcade's 384
   (arcade x 64-128 of its left edge).  V3.15: it follows player 1 (else the first player in): only after he has kept moving
   the same way for 3 seconds (stops under half a second allowed) does it glide (1 pixel a frame) to show more on that side;
   it stays there until he walks the other way as long.  Players stay inside (24 pixels from its edges) whatever.
   Players 0xFFBE1C + 0xE0 p, x at +4; screen x = x - scroll2 x (64-447 seen) */
static int cam_cur = XOFS, cam_tgt = XOFS, cam_dir, cam_run, cam_still, cam_px = -1; static u32 cam_lf;
__attribute__((section(".romcode3"), noinline)) static int cam_follow(int d)
{
    int s2x = pk[d].s2x, lo = 64, hi = 128, pmin = 9999, pmax = -9999, lead = -1;
    for (int p = 0; p < 3; p++) {
        const u8 *P = SD_WRAM + 0xBE1C + p * 0xE0;
        if (!P[0]) continue;
        if (lead < 0) lead = p;
        int sx = (s16)(*(const u16 *)(P + 4) - s2x);
        if (sx < pmin) pmin = sx;
        if (sx > pmax) pmax = sx;
    }
    u32 lf = lframes, n = lf - cam_lf; cam_lf = lf;
    if (n > 8) n = 8;
    if (lead >= 0) {
        int px = *(const u16 *)(SD_WRAM + 0xBE1C + lead * 0xE0 + 4);   /* world x */
        if (cam_px >= 0 && n) {
            int dx = px - cam_px, dir = dx > 0 ? 1 : dx < 0 ? -1 : 0;
            if (dir && dir == cam_dir) { cam_run += n; cam_still = 0; }
            else if (dir) { cam_dir = dir; cam_run = n; cam_still = 0; }
            else if ((cam_still += n) > 30) cam_run = 0;
            if (cam_run >= 180) cam_tgt = cam_dir > 0 ? 128 : 64;
        }
        cam_px = px;
    }
    if (pmin <= pmax) {
        int a = pmax + 24 - SCR_W, b = pmin - 24;
        if (a > lo) lo = a;
        if (b < hi) hi = b;
        if (lo > hi) lo = hi = ((pmin + pmax) >> 1) - SCR_W / 2;
    }
    int t = cam_tgt;
    if (t < lo) t = lo;
    if (t > hi) t = hi;
    if (t < 64) t = 64;
    if (t > 128) t = 128;
    int step = (cam_cur < lo || cam_cur > hi) ? 3 : 1;         /* a player at the edge: catch up faster */
    if (cam_cur < t) cam_cur += t - cam_cur > step ? step : t - cam_cur;
    else if (cam_cur > t) cam_cur -= cam_cur - t > step ? step : cam_cur - t;
    return cam_cur;
}
__attribute__((section(".romcode"), noinline)) static void frame_prep(int d)
{
    PT0();
    pk[d].xo = window_x(d);
    if ((pk[d].bgon || (pk[d].img == 19 && SD_WRAM[0x6323] == 8)) && !win_box[d] && pk[d].xo == XOFS && !pk[d].mp) pk[d].xo = cam_follow(d);   /* (V3.32: not on the round map: its shadow copy has the centred columns) */   /* V3.13 (+ the Cao Cao fight) */
    else { cam_cur = cam_tgt = XOFS; cam_run = 0; cam_px = -1; }
    PT(7);
    s1_scan(d);
    cov_build(d);
    hud_build(d);
    PT(8);
    text_fit(d);
    for (int i = 0; i < fitd[d].nf; i++) {
        int w = fitd[d].fit[i].w;
        if (w && w != xm_w && w <= 48) { for (int j = 0; j < w * 8; j++) xm[j] = j * 40 / w; xm_w = w; break; }
    }
    PT(9);
    ssf_check(d);
}
volatile u32 spin_total, spin_frames;
void render_loop(void)
{
    u32 seen = 0, n = 0; int split = 80;
    pk_want = 0;
#ifdef SPINTEST
#ifdef LOGICOFF
    { extern volatile u32 logic_on; *(volatile u32 *)((u32)&logic_on | 0x20000000) = 0; }
#endif
    for (;;) { u32 v = vcount, k = 0; while (vcount == v) k++; spin_total += k; spin_frames++; }
#endif
    int d = 0, have = 0;
    for (;;) {
        if (reset_req) { while (flip_pending) ; reset_req = 0; game_reset(); have = 0; CT(&bskip)[0] = 0xFFFFFFFF; continue; }
        if (!have) {
            { PT0(); while (flip_pending) ; PT(14); }
            pk_want = 1;                                         /* the next vblank's snapshot */
            while (pk_seq == seen && !reset_req) ;
            if (reset_req) continue;
            __asm__ volatile("stc sr,r0; or #0xF0,r0; ldc r0,sr" ::: "r0");
            d = pk_last; pk_draw = d; seen = pk_seq;
            __asm__ volatile("stc sr,r0; and #0x0F,r0; ldc r0,sr" ::: "r0");
            frame_prep(d);
        }
        have = 0;
        { PT0(); while (flip_pending) ; PT(14); }
        PT0();
        cam_publish(d);
        PT(10);
        build_palette(d);
        PT(11);
        n++;
#ifdef PROFT
        split = SCR_H;
#endif
        cur_b = n & 1;
#ifndef NOBSKIP
        CT(&bskip)[0] = band_skip(d, cur_b);
#endif
#ifdef BSCHK
        { extern volatile u32 bschk_stamp; volatile u32 *st = (volatile u32 *)(FB + 0x18000); if (*st != n - 2) CT(&bschk_stamp)[0]++; *st = n; }
#endif
        CT(&go_pk)[0] = d; CT(&go_split)[0] = split; CT(&frame_go)[0] = n;
        draw_band(d, cur_b, 0, split);
        u32 tw = 0;
#ifndef PROFT
        while (CT(&slave_done)[0] != n) tw++;
#else
        prof_n++;
        { u32 _q = PCLK(); _pt = _q; }
#endif
        /* the one that waited gets more lines next time */
        if (tw > 64) { if (split < SCR_H - 16) split += 4; } else if (split > 16) split -= 2;
        frames_drawn++;
        if (vcount - fps_v0 >= 60) { fps_show = (frames_drawn - fps_f0) * 60 / (vcount - fps_v0); fps_f0 = frames_drawn; fps_v0 = vcount; }
        putn_at(SCR_W - 14, 2, fps_show, 2, 255);
#ifdef FITDBG
        { const u16 *m = (const u16 *)gptr(pk[d].s1base); u32 s1x = pk[d].s1x, s1y = pk[d].s1y;
          for (int r = 0; r < 5; r++) for (int c = 0; c < 8; c++) { int ac = 17 + c;
            u32 idx = (((YOFS + s1y + r * 8) >> 3) & 0x1F) + ((((64 + s1x + ac * 8) >> 3) & 63) << 5) + ((((YOFS + s1y + r * 8) >> 3) & 0x20) << 6);
            puth_at(2 + c * 38, 120 + r * 9, m[idx * 2], 4, 255); } }
        putn_at(2, 100, pk[d].xo & 0xFFFF, 5, 255); puth_at(50, 100, pk[d].s1x, 4, 255); puth_at(100, 100, pk[d].s1y, 4, 255); puth_at(150, 100, pk[d].s1base, 6, 255);
        for (int i = 0; i < fitd[d].nf; i++) { putn_at(2, 2 + i * 8, fitd[d].fit[i].r0, 2, 255); putn_at(20, 2 + i * 8, fitd[d].fit[i].w, 2, 255); putn_at(38, 2 + i * 8, fitd[d].fit[i].X & 0xFFFF, 4, 255); }
#endif
        if (gfx_bad) { puth_at(SCR_W - 44, 10, gfx_bad_a, 6, 255); }
        ui_draw();
        PT(12);
        /* steady pacing: at most one flip every 2 vblanks (30 fps) so motion does not alternate 60/30/20 */
        while (vcount - flip_vc < 1) ;
        PT(13);
        flip_seq = cam_seq;
        flip_request();
        /* while the flip waits for the vblank: the next snapshot (between two logic frames: interrupts off)
           and the frame preparation that does not touch the picture on screen, the MD camera or the CRAM */
        if (!reset_req) {
            __asm__ volatile("stc sr,r0; or #0xF0,r0; ldc r0,sr" ::: "r0");
            pk_want = 1; render_snapshot();
            d = pk_last; pk_draw = d; seen = pk_seq;
            __asm__ volatile("stc sr,r0; and #0x0F,r0; ldc r0,sr" ::: "r0");
            frame_prep(d);
            have = 1;
        }
    }
}
void render_slave(void)
{
    u32 seen = 0;
    while (CT(&boot_done)[0] != 0x600DB007) ;
#ifdef PROFT
    for (;;) PCLK()++;
#endif
    for (;;) {
        u32 g;
        while ((g = CT(&frame_go)[0]) == seen) ;
        seen = g;
        cache_purge();
        int d = CT(&go_pk)[0], sp = CT(&go_split)[0];
        draw_band(d, g & 1, sp, SCR_H);
        CT(&slave_done)[0] = g;
    }
}
