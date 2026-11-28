/* WoF 32xM - pad -> arcade inputs, title menu (Start / Options) and the Options page.
 * Arcade variables used (found with wofref):
 *   0xFF6322 w  game mode: 0 attract/title, 0x14 select/intro, 4 stage init, 8 play, 0x0C between scenes
 *   0xFF6391 b  start scene (low nibble, read once at game start 0xB20C -> 0xFF7F88 current scene);
 *               scenes 0 R1, 1 R2, 2 bonus, 3 R3, 4 R4, 5 movie, 6 R5, 7 R5-2, 8 R6, 9 bonus, 10 R7, 11 movie, 12 R8
 *   0xFF62F7 b  credits
 *   0xFF8293 b  1P health shown on the HUD (0xFF = dead / continue screen)
 *   player objects 0xFFBE1C 0xFFBEFC 0xFFBFDC, health word at +0x82 (damage: 0x3CCE 0x823A 0x8730, special move cost 0x1B092 0x1F2A6)
 */
#include "rt.h"
#include "mars.h"
#include "layout.h"
#include "ui.h"

extern u16 io_cpsa[0x20];
ui_t UI;
void snd_ui(u32 code, u32 level);
/* sound test lists (heroes: effects only heard with that character, measured with the reference emulator) */
const u16 st_hero[ST_NHERO] __attribute__((section(".romdat"))) = { 0x0F, 0x33, 0x41, 0x10, 0x42, 0x11, 0x43, 0x12, 0x1A, 0x53, 0x56, 0x44, 0x13, 0x45 };
const u8 st_hero_c[ST_NHERO] __attribute__((section(".romdat"))) = { 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4 };
const u16 st_oth[ST_NOTH] __attribute__((section(".romdat"))) = { 0x000, 0x001, 0x002, 0x003, 0x004, 0x005, 0x006, 0x007, 0x008, 0x009, 0x00A, 0x00B, 0x00C, 0x00D, 0x00E, 0x014, 0x015, 0x016, 0x017, 0x018, 0x019, 0x01B, 0x01C, 0x01D, 0x01E, 0x01F, 0x020, 0x021, 0x022, 0x023, 0x024, 0x025, 0x026, 0x027, 0x028, 0x029, 0x02A, 0x02B, 0x02C, 0x02D, 0x02E, 0x02F, 0x030, 0x031, 0x032, 0x034, 0x035, 0x036, 0x037, 0x038, 0x039, 0x03A, 0x03B, 0x03C, 0x03D, 0x03E, 0x03F, 0x040, 0x046, 0x047, 0x048, 0x049, 0x04A, 0x04B, 0x04C, 0x04D, 0x04E, 0x04F, 0x050, 0x051, 0x052, 0x054, 0x055, 0x057, 0x058, 0x059, 0x05A, 0x05B, 0x05C, 0x05D, 0x05E, 0x05F, 0x088, 0x105, 0x106, 0x107, 0x108, 0x109, 0x10A, 0x10B, 0x10C, 0x10D, 0x10E, 0x11A, 0x11B, 0x11C, 0x11E, 0x11F, 0x124, 0x125, 0x127, 0x128, 0x12A, 0x12B, 0x153, 0x154, 0x155, 0x156, 0x157, 0x159 };

static const u8 stage_scene[8] = { 0, 1, 3, 4, 6, 8, 10, 12 };

/* invincible: the game's own damage instructions ask here (tools/patch_p1.py) */
u32 inv_dmg(u32 ea, u32 s)
{
    ea &= 0xFFFFFF;
    if (UI.inv && (ea == 0xFFBE9E || ea == 0xFFBF7E || ea == 0xFFC05E)) return 0;
    return s;
}
__attribute__((section(".romcode"))) u32 hit_dmg(u32 ea, u32 s)      /* hits: invincible players take none; full-screen attack: 6x on everything else */
{
    ea &= 0xFFFFFF;
    if (ea == 0xFFBE9E || ea == 0xFFBF7E || ea == 0xFFC05E) return UI.inv ? 0 : s;
    return UI.fsa ? (s * 6 > 0x7FFF ? 0x7FFF : s * 6) : s;
}

/* invincible also stops the round timer (0x12A9E subq.w #4,$FF81B2) */
u32 inv_time(void) { return UI.inv ? 0 : 4; }
int soft_reset;                                  /* set by a reset back to the title (attract key, pause menu): no WARNING wait */
u32 warn_time(void) { soft_reset = 0; return 1; }   /* V2.5: the WARNING screen removed */

/* full-screen attack: the game's hitbox overlap tests ask here (tools/patch_p1.py); a player's attack
   reaches every target on screen (target x - scroll2 x in the visible 64-447, with a little margin) */
static inline u32 wr16(u32 a);
static int is_player(u32 a) { return a == 0xFFBE1C || a == 0xFFBEFC || a == 0xFFBFDC; }
int fsa_force(u32 a0, u32 a1, u32 site)
{
    (void)site;
    if (!UI.fsa) return 0;
    a0 &= 0xFFFFFF; a1 &= 0xFFFFFF;
    if (!is_player(a0) || is_player(a1)) return 0;
    if (a1 < 0xFF0000) return 0;
    u32 sx = (wr16(a1 + 4) - io_cpsa[8]) & 0xFFFF;
    return sx >= 48 && sx < 464;
}
/* invincible: an enemy's attack never reaches a player (no hit, no knock-down) */
int fsa_miss(u32 a0, u32 a1)
{
    if (!UI.inv) return 0;
    a0 &= 0xFFFFFF; a1 &= 0xFFFFFF;
    return is_player(a1) && !is_player(a0);
}

static inline u32 wr8(u32 a) { return SD_WRAM[a & 0xFFFF]; }
static inline u32 wr16(u32 a) { return *(u16 *)(SD_WRAM + (a & 0xFFFE)); }
static int title_visible(void)
{
    if (wr16(0xFF6322) != 0 && (SD_WRAM[0x63AA] || !SD_WRAM[0x633B])) return 0;   /* the attract's later titles come in mode 8 */
    u32 b = ((u32)io_cpsa[1] << 8) & 0xFFFFFF;
    if (b < 0x900000 || b >= 0x930000) return 0;
    u32 idx = 3 + (18 << 5) + (32 << 6), o = b - 0x900000 + idx * 4;
    const u8 *p = m68_page[0x90 + (o >> 16)] + (o & 0xFFFF);
    return (p[0] << 8 | p[1]) == 0xDEDA;
}

#if defined(DETPAD) || defined(BENCHPAD) || defined(BENCHGEN)   /* measurement builds: the pad as read after the previous logic frame (no race with the MD vblank) */
extern volatile u16 det_pad;
#define PADRD det_pad
#else
#define PADRD MARS_SYS_COMM0
#endif
u8 ura_dbg[4];
static u16 pad_prev; static u32 start_t = 0xFFFF, coin_t = 0xFFFF, hold_t;
/* credits are given directly (0xFF62F7, the count the game takes on START), so the Lives setting decides
   how many continues there are; no coin input is sent */
static void coin_start(void) { if (SD_WRAM[0x62F7] == 0) SD_WRAM[0x62F7] = 1; start_t = 0; }

__attribute__((section(".romcode"), noinline)) static void ui_snd(u16 e)
{
    /* sound test: UP/DOWN row, LEFT/RIGHT number, B play / pause, A/C stop (stopped: back), START: the title */
    static const int nrow[3] = { ST_NMUS, ST_NHERO, ST_NOTH };
    if (e & PAD_U) UI.st_row = (UI.st_row + 2) % 3;
    if (e & PAD_D) UI.st_row = (UI.st_row + 1) % 3;
    int r = UI.st_row, d = (e & PAD_R) ? 1 : (e & PAD_L) ? -1 : 0;
    if (d) UI.st_i[r] = (UI.st_i[r] + nrow[r] + d) % nrow[r];
    u32 code = r == 0 ? 0x60 + UI.st_i[0] : r == 1 ? st_hero[UI.st_i[1]] : st_oth[UI.st_i[2]];
    if (e & PAD_B) {
        if (r == 0) {
            static u32 cur_mus = 0xFFFF;
            if (UI.st_play && cur_mus == code) { snd_ui(UI.st_play == 1 ? 0x1F8 : 0x1F9, 0); UI.st_play ^= 3; }   /* pause / resume */
            else { snd_ui(code, 16); cur_mus = code; UI.st_play = 1; }
        } else snd_ui(code, 16);
    }
    if (e & (PAD_A | PAD_C)) {
        if (UI.st_play) { snd_ui(0x1F0, 0); UI.st_play = 0; }   /* music and effects stop */
        else { snd_ui(0x1F1, 0); UI.page = UI_OPTIONS; UI.cur = OPT_SND; }
    }
    if (e & PAD_START) {
        snd_ui(0x1F0, 0); UI.st_play = 0;
        if (UI.from_pause) { UI.page = UI_NONE; UI.cur = 0; UI.want_reset = 1; }
        else { UI.page = UI_NONE; UI.cur = 0; }
    }
    UI.paused = 1;
}

/* options <-> 17 bits (Mega-CD backup RAM through the MD, md/snd.c) */
static u32 opt_pack(void) { return (UI.stage & 7) | (UI.lives & 15) << 3 | (UI.inv & 1) << 7 | (UI.fsa & 1) << 8 | (UI.music & 15) << 9 | (UI.sfx & 15) << 13 | (UI.ura & 1) << 17 | (UI.ex & 1) << 18; }
__attribute__((section(".romcode"), noinline)) void ui_loaded(u32 w)
{
    if ((w & 0xF000) == 0x9000) { UI.loadst = 2; return; }                 /* nothing saved (or no Mega-CD) */
    if ((w & 0xE000) == 0x8000) {
        UI.stage = w & 7; u32 l = (w >> 3) & 15; UI.lives = l >= 1 && l <= 10 ? l : 3;
        UI.inv = (w >> 7) & 1; UI.fsa = (w >> 8) & 1;   /* (test builds: STARTSTAGE / STARTINV only in ui_init: a test run has nothing saved) */
        return;
    }
    if ((w & 0xE000) == 0xA000) {
        u32 m = w & 15, f = (w >> 4) & 15; UI.ura = (w >> 8) & 1; UI.ex = UI.ura && ((w >> 9) & 1);
        UI.music = m <= 10 ? m : 10; UI.sfx = f <= 10 ? f : 10;
        UI.loadst = 2; UI.saved = opt_pack();
        snd_ui(0x1FC, UI.music); snd_ui(0x1FD, UI.sfx);
    }
}
__attribute__((section(".romcode"), noinline)) static void opt_save(void)
{
    u32 v = opt_pack();
    if (v == (u32)UI.saved || UI.loadst != 2) return;
    UI.saved = v;
    snd_ui(0x1F3, v & 31); snd_ui(0x1F4, (v >> 5) & 31); snd_ui(0x1F6, (v >> 10) & 31); snd_ui(0x1F7, (v >> 15) & 31);
}
/* URA mode (Saturn version, V2.6): Down, Up, Down, Up + A -> the deathblow (Down, Up + A) twice in a row.
   The game's own command check (0x1F7C) sets the player's 0xB0 to 0xFF for 12 frames after Down then Up (0xB1 = frames left);
   A while it is negative starts the deathblow. Here: the input history decides; once the first deathblow has ended
   (state 0x28.l back to 0x02000000, standing) 0xB0/0xB1 are set again and A pressed for the second. Zhang Fei excluded. */
#define URA_PORTED 0x1F   /* V2.7: characters whose Saturn URA moves run in the game logic (tools/ura) */
__attribute__((section(".romcode"), noinline)) static void ura_frame(u32 e, u8 *in1)
{
    static u8 hist[4]; static u16 hist_t[4]; static u16 t; static u8 ph; static u16 pt;
    u8 *P = SD_WRAM + 0xBE1C; t++;
    if (e & (PAD_D | PAD_U)) { for (int i = 0; i < 3; i++) { hist[i] = hist[i + 1]; hist_t[i] = hist_t[i + 1]; } hist[3] = (e & PAD_D) ? 'D' : 'U'; hist_t[3] = t; }
    if (!ph && (e & (PAD_A | PAD_C)) && P[0x21] != 1 && !((URA_PORTED >> P[0x21]) & 1) && hist[0] == 'D' && hist[1] == 'U' && hist[2] == 'D' && hist[3] == 'U'
        && (u16)(t - hist_t[0]) < 48) { ph = 1; pt = 0; hist[3] = 0; ura_dbg[0]++; }
    if (!ph) return;
    u32 st = (u32)P[0x28] << 24 | P[0x29] << 16 | P[0x2A] << 8 | P[0x2B];
    if (++pt > 240) { ph = 0; return; }
    if (ph == 1) { if (st != 0x02000000) { ph = 2; pt = 0; ura_dbg[1] = P[0x2A]; } else if (pt > 20) ph = 0; }      /* the first deathblow started */
    else if (ph == 2) { if (st == 0x02000000) { P[0xB0] = 0xFF; P[0xB1] = 0x0C; ph = 3; pt = 0; } }   /* ended: arm the command */
    else if (ph == 3) { *in1 |= 0x10; ph = 4; }                                                  /* A released one frame */
    else if (ph >= 4 && ph <= 6) { *in1 &= ~0x10; if (++ph > 6) { ph = 7; pt = 0; ura_dbg[2]++; } }
    else if (ph == 7) { if (st != 0x02000000) { ura_dbg[3] = P[0x2A]; ph = 0; } else if (pt > 20) ph = 0; }   /* the second one started */                                   /* then pressed */
}
/* returns 1 if the game frame should run */
/* V3.9 EX (Options; only with URA mode on; 6-button pad), triggered directly in the game's state (no command played in):
   on foot   Y = the deathblow (down-up armed: +0xB0 = 0xFF, +0xB1 = 12, and A pressed this frame),
             Z = the URA double deathblow (the URA detector's flag E8 set as if down,up,down,up came, + the same),
             holding an enemy (02 04): the same (V3.13), Zhang Fei's Z = the enhanced butterfly throw (+0xC1 = 0x55: up,down,left,right seen, + A);
   on horse  (+0x63 > 0) Y = the blue wave (V3.15: +0x2B = 2 set, back + A: 0x1EF2C -> 02 00 08 00),
             Z = the yellow wave (V3.15: state 02 00 10 00 + handler 0x1F40C written, as 0x1EDFE does).
   Only while the player stands free (02 00 00 00) or holds an enemy (02 04); a press while busy waits up to half a second. pl = player 0-2 */
#ifdef EXTEST
u32 exlog[64]; u32 exn; static u8 exdl;   /* pairs: (r, player, char, horse, facing), the state word 8 frames later */
static void ex_log(int pl, u32 r, const u8 *P) { exlog[(exn & 31) * 2] = r << 28 | (P[0x63] ? 1u << 27 : 0) | (P[0x29] == 4) << 26 | (P[0x16] & 1) << 24 | (P[0x21] & 15) << 16 | P[4] << 8 | P[5]; exdl = 30; }
static void ex_log2(void) { if (exdl && !--exdl) { const u8 *P = SD_WRAM + 0xBE1C; exlog[(exn & 31) * 2 + 1] = (u32)P[4] << 24 | P[5] << 16 | P[0x29] << 8 | P[0x2A]; exn++; } }
#endif
__attribute__((section(".romcode3"), noinline)) static void ex_frame(u32 e, u8 *in1, int pl)
{
    static u8 req[3], w[3], hseq[3];
    u8 *P = SD_WRAM + 0xBE1C + pl * 0xE0;
#ifdef EXTEST
    if (pl == 0) ex_log2();
#endif
    if (hseq[pl]) {                                /* V3.17: the horse's blue wave, 2nd frame: back + A (0x1EF2C) */
        hseq[pl] = 0; *in1 = 0xFF & ~((P[0x16] ? 1 : 2) | 0x10); return;
    }
    if (e & (PAD_X | PAD_Y | PAD_Z)) { req[pl] = (e & PAD_Z) ? 2 : (e & PAD_Y) ? 1 : 3; w[pl] = 0; }
    if (!req[pl]) return;
    int horse = P[0x63] != 0;
    int free = P[0x28] == 2 && P[0x29] == 0 && (P[0x2A] == 0 || (horse && P[0x2A] == 0x0C));   /* V3.17: riding (0x0C) counts as free */
    int hold = P[0x28] == 2 && P[0x29] == 4;       /* holding an enemy */
    if (!(free || hold) || (hold && P[0x2A] && req[pl] == 2 && P[0x21] == 1)) { if (++w[pl] > 30) req[pl] = 0; return; }   /* V3.15: Zhang Fei's Z waits for the hold's idle (not mid-punch) */   /* V3.13: holding an enemy works for everyone (the game's hold checks +0xB0 and the URA flag) */
    u32 r = req[pl]; req[pl] = 0;
    if (horse) {                                   /* on a horse (V3.15: set in the rider's state directly, as its own code does) */
        if (r == 2) {                              /* the yellow wave: 0x1EDFE (B, no direction): sub-state 0x10, handler 0x1F40C */
            P[0x2A] = 0x10; P[0x2B] = 0; P[0x64] = 0; P[0x65] = 0x01; P[0x66] = 0xF4; P[0x67] = 0x0C;
        } else if (r == 1) {                       /* the blue wave: back held (0x1EE36: +0x2B = 2, +0xB7 = 60), A the next frame (0x1EF2C) */
            P[0x2A] = 0; P[0x2B] = 2; P[0xB7] = 60; *in1 = 0xFF & ~(P[0x16] ? 1 : 2); hseq[pl] = 1;
        }
#ifdef EXTEST
        ex_log(pl, r, P);
#endif
        return;
    }
    if (r == 3) {                                  /* V3.17: X */
        if (P[0x21] == 2) {                        /* Zhao Yun: down, up + A (the deathblow straight up: +0xC2 = 0) */
            P[0xB0] = 0xFF; P[0xB1] = 0x0C; P[0xC2] = 0; P[0xC3] = 0; *in1 = 0xFF & ~0x10;
        } else if (P[0x21] == 3) {                 /* Huang Zhong: the rapid arrows (0x1D55C: A with the last 5 A presses quick, +0xB4) */
            P[0xB4] = 0xFF; *in1 = 0xFF & ~0x10;
        }
#ifdef EXTEST
        ex_log(pl, r, P);
#endif
        return;
    }
    if (r == 2 && P[0x21] == 1) {                  /* Zhang Fei Z: URA's two-throw butterfly (0x1BD10 URA: up,down,left,right (C1 & 0x55) -> sub-state 0x10) */
        u32 e = P[0x68] << 8 | P[0x69];
        if (hold && P[0x2A] == 0 && e) {           /* holding: what ura.s c1_cmd does after its grab: enemy +0 bit 7, +0x78 = 3, sub-state 0x1000, animation 0x75B94 (0x247C) */
            SD_WRAM[e] |= 0x80; P[0x78] = 3; P[0x2A] = 0x10; P[0x2B] = 0;
            P[0x30] = 0x04; P[0x31] = P[0x32] = 0; P[0x33] = 0x01;                  /* [0x75B98] */
            P[0x34] = 0; P[0x35] = 0x08;                                           /* [0x75B9C] */
            P[0x2C] = 0; P[0x2D] = 0x07; P[0x2E] = 0x5B; P[0x2F] = 0x9E;           /* 0x75B9E */
            P[0x12] = 0; P[0x13] = 0x07; P[0x14] = 0x83; P[0x15] = 0x40;           /* [0x75B94] = 0x78340 */
            for (int i = 0x6C; i < 0x72; i++) P[i] = 0;
        } else {                                   /* free: the 4 ways seen (timers: the bits clear 2 frames later) + A: grabs a near enemy into it */
            P[0xC1] = 0x55; for (int i = 0xC2; i < 0xCA; i++) P[i] = (i & 1) ? 0 : 2; *in1 = 0xFF & ~0x10;
        }
#ifdef EXTEST
        ex_log(pl, r, P);
#endif
        return; }
    P[0xB0] = 0xFF; P[0xB1] = 0x0C;                                        /* down-up armed */
    if (r == 2) { u8 *E = SD_WRAM + 0x2F10 + pl * 4; E[0] = 0xFF; E[1] = 8; E[2] = 0; E[3] = 0x0C; }   /* URA: down,up,down,up+A seen */
    else if (P[0x21] == 2) { P[0xC2] = P[0x16] ? 0xFF : 0; P[0xC3] = P[0x16] ? 0xFB : 5; }   /* V3.17: Zhao Yun's Y = down, forward, up + A (+0xC2 = +-5 the way he faces;
                                                                                        it was left from the last manual input) */
    *in1 = 0xFF & ~0x10;                                                    /* A, no direction */
#ifdef EXTEST
    ex_log(pl, r, P);
#endif
}
/* V3.9: players 2 and 3 (md/bg.c: Team Player ports A, B or a pad in port 2, via COMM10, one player per vblank).
   Arcade inputs: player 2 = 0x800000 (high byte), player 3 = 0xF1C001 (bit 7 = its START, read into 0xFF637E bit 2);
   START: one credit (from the lives set in Options, as player 1's continue), START2 (0x800018 bit 5) / START3 pressed a moment later */
#ifndef NOXPLAY
static u16 xpad[2], xprev[2], xst[2] = { 0xFFFF, 0xFFFF };
__attribute__((section(".romcode3"), noinline)) static void xplayers(u32 mode, u8 *in0, u8 *in2, u8 *in3)
{
    u16 c = MARS_SYS_COMM10;
    if (!(c & 0x8000)) xpad[(c >> 14) & 1] = (c & 0x2000) ? c & 0x0FFF : 0;
    for (int k = 0; k < 2; k++) {
        u16 p = xpad[k], e = p & ~xprev[k]; xprev[k] = p;
        u8 in = 0xFF;
        if (p & PAD_R) in &= ~0x01;
        if (p & PAD_L) in &= ~0x02;
        if (p & PAD_D) in &= ~0x04;
        if (p & PAD_U) in &= ~0x08;
        if (p & (PAD_A | PAD_C)) in &= ~0x10;
        if (p & (PAD_B | PAD_C)) in &= ~0x20;
        if (mode != 0 && UI.ura && UI.ex) ex_frame(e, &in, k + 1);
        if ((e & PAD_START) && xst[k] >= 1800 && !SD_WRAM[0xBE1C + (k + 1) * 0xE0] && (UI.lives >= 10 || UI.lives_used + 1 < UI.lives)) {
            UI.lives_used++; xst[k] = 0;
        }
        if (xst[k] < 6) { if (k == 0) *in0 &= ~0x02; else in &= ~0x40; }   /* a coin: slot 2 (IN0 bit 1) / slot 3 (IN2 bit 6; IN0 bit 6 is the test switch) */
        if (xst[k] >= 30 && xst[k] < 36) { if (k == 0) *in0 &= ~0x20; else in &= ~0x80; }   /* join (V3.11: no second START: the player picks the hero) */
        else if (xst[k] < 1800 && (p & PAD_START) && !SD_WRAM[0xBE1C + (k + 1) * 0xE0]) { if (k == 0) *in0 &= ~0x20; else in &= ~0x80; }   /* START picks too */
        if (xst[k] < 0xFFFF) xst[k]++;
        if (k == 0) *in2 = in; else *in3 = in;
    }
}
#endif
static u16 keep_t;   /* V3.10: frames the title cursor is kept after the options */
__attribute__((section(".romcode"))) int ui_frame(void)
{
#ifdef CONTTEST   /* test build: from frame 3000 no invincibility, 1 life, 1P health 1 (reach the continue screen) */
    { static int ct; if (++ct >= 3000) { UI.inv = 0; UI.fsa = 0; UI.lives = 1; { u16 *hp = (u16 *)(SD_WRAM + 0xBE9E); if ((s16)*hp > 1) *hp = 1; if (ct == 4000) *hp = 0; } } }
#endif
#ifdef CREDTEST   /* test build: one credit at frame 600, no START */
    { static int ct; if (++ct == 600) SD_WRAM[0x62F7] = 1; }
#endif
    if (UI.rst_t < 0xFFFF) UI.rst_t++;
#ifdef URAZTEST   /* test build: Zhang Fei (1P) holding an enemy -> URA sub-states 0x10 / 0x12 forced; ura_dbg counts the ends */
    { u8 *P = SD_WRAM + 0xBE1C; static int n; static u8 pv;
      if (P[0x21] == 1 && P[0x28] == 2 && P[0x29] == 4 && P[0x2A] == 0 && P[0x2B] == 0 && SD_WRAM[0x2F00]) { if (++n % 3 == 0) P[0x2A] = (n & 1) ? 0x10 : 0x12; }
      u8 k = P[0x28] == 2 && P[0x29] == 4 ? (P[0x2A] == 0x10 && P[0x2B] == 0x12 ? 1 : P[0x2A] == 0x12 && P[0x2B] == 0x0A ? 2 : 0) : 0;
      if (k && k != pv) ura_dbg[k - 1]++;
      if (P[0x28] == 2 && P[0x29] == 4 && (P[0x2A] == 0x10 || P[0x2A] == 0x12)) ura_dbg[2] = P[0x2A] | P[0x2B];
      pv = k; }
#endif
#ifdef STARTINV   /* test build: the clock (as wofref POKE FF8293=68,FF81B2=3B) */
    UI.inv = 1;
#endif
    if (!UI.loadst) { snd_ui(0x1F2, 0); UI.loadst = 3; }                    /* ask for the saved options */
    if (UI.loadst == 1 && ++UI.loadt > 600) UI.loadst = 2;                   /* no answer in 10 s: defaults */
    u16 p = PADRD & 0x0FFF;
    u16 e = p & ~pad_prev; pad_prev = p;
    u8 in1 = 0xFF, in0 = 0xFF;
    {   /* URA flag for the hooks (tools/ura): in play and (V3.1) in the attract demos, while slot 5 holds the URA code */
        extern int ura_slot_ok(void);
        u32 md = wr16(0xFF6322);
        int demo = !SD_WRAM[0x63AA] && !SD_WRAM[0x641A] && !SD_WRAM[0x633B] && (md == 4 || md == 8 || md == 0x0C || md == 0x14);
        SD_WRAM[0x2F00] = (SD_WRAM[0x63AA] || demo) && ura_slot_ok() ? UI.ura : 0;
    }
    SD_WRAM[0x2F01] = UI.ura;                        /* the option (title flame) */
    u32 mode = wr16(0xFF6322);
    UI.title = title_visible();
    UI.pad = p;
    if (UI.page == UI_CRED) {                        /* V3.16: the port's credit page (render.c starts it): the game waits */
        if (++UI.cred_t >= 360 || ((e & PAD_START) && UI.cred_t > 60)) UI.page = UI_NONE;
        UI.paused = 1; return 0;
    }

    if (UI.page == UI_OPTIONS) {
        if (e & PAD_U) UI.cur = (UI.cur + OPT_N - 1) % OPT_N;
        if (e & PAD_D) UI.cur = (UI.cur + 1) % OPT_N;
        int d = (e & PAD_R) ? 1 : (e & PAD_L) ? -1 : 0;
        if (d) switch (UI.cur) {
            case OPT_STAGE: UI.stage = (UI.stage + 8 + d) % 8; break;
            case OPT_LIVES: UI.lives = (UI.lives + 10 - 1 + d) % 10 + 1; break;   /* 1..9, 10 = infinite */
            case OPT_INV: UI.inv ^= 1; break;
            case OPT_FSA: UI.fsa ^= 1; break;
            case OPT_URA: UI.ura ^= 1; if (!UI.ura) UI.ex = 0; break;   /* V3.9: EX needs URA mode */
            case OPT_EX: if (UI.ura) UI.ex ^= 1; break;
            case OPT_MUSIC: if (d) { UI.music = (UI.music + 11 + d) % 11; snd_ui(0x1FC, UI.music); } break;   /* volume 0-10 */
            case OPT_SFX: if (d) { UI.sfx = (UI.sfx + 11 + d) % 11; snd_ui(0x1FD, UI.sfx); } break;
        }
        int back = (e & (PAD_A | PAD_C | PAD_START)) != 0;
        if (e & PAD_B) {
            if (UI.cur == OPT_BTEST) { UI.page = UI_BTEST; hold_t = 0; }
            else if (UI.cur == OPT_SND) { UI.page = UI_SND; UI.st_play = 0; }
            else if (UI.cur == OPT_EXIT) back = 1;
        }
        if (back) {
            opt_save();
            if (UI.from_pause) { UI.page = UI_PAUSE; UI.cur = PS_OPTIONS; }
            else { UI.page = UI_NONE; UI.cur = 1; keep_t = 120; }   /* V3.10: the title cursor stays on OPTIONS */
        }
        UI.paused = 1; return 0;
    }
    if (UI.page == UI_BTEST) {
        UI.six = (PADRD >> 15) & 1;
        if (p) { if (++hold_t >= 60) { UI.page = UI_OPTIONS; pad_prev = 0xFFFF; } } else hold_t = 0;
        UI.paused = 1; return 0;
    }
    if (UI.page == UI_SND) { ui_snd(e); return 0; }
    if (UI.page == UI_PAUSE) {
        /* in-game pause (START): resume / options / back to the title */
        if (e & PAD_U) UI.cur = (UI.cur + PS_N - 1) % PS_N;
        if (e & PAD_D) UI.cur = (UI.cur + 1) % PS_N;
        if (e & (PAD_A | PAD_B | PAD_C | PAD_START)) {
            if ((e & PAD_START) || UI.cur == PS_RESUME) { UI.page = UI_NONE; UI.cur = 0; }
            else if (UI.cur == PS_OPTIONS) { UI.page = UI_OPTIONS; UI.cur = 0; UI.from_pause = 1; }
            else { UI.page = UI_NONE; UI.cur = 0; UI.want_reset = 1; }
        }
        UI.paused = 1; return 0;
    }
    UI.paused = 0; UI.from_pause = 0;
    if (UI.want_reset) return 0;

    if (UI.title) {
        /* title menu: Start / Options */
        if (e & (PAD_U | PAD_D)) UI.cur ^= 1;
        if (e && *(u16 *)(SD_WRAM + 0x6044) <= 8) *(u16 *)(SD_WRAM + 0x6044) = 8;   /* V3.19: any key: the title's seconds left (0xFF6044, 8 -> 0, then the story) start again */
        if (e & (PAD_START | PAD_A | PAD_B | PAD_C)) {
            if (UI.cur == 0) { coin_start(); UI.lives_used = 0; }
            else { UI.page = UI_OPTIONS; UI.cur = 0; }
        }
    } else if (!SD_WRAM[0x63AA]) {
        /* attract (story, demo, ranking, profiles; the demo plays in mode 8): any button goes back to the title menu */
        if (keep_t) keep_t--; else UI.cur = 0;
        if (e && start_t >= 240 && UI.rst_t >= 240) { UI.want_reset = 1; return 0; }
    } else if (mode == 0) {
        /* character select (mode is still 0 once the credit is taken): left/right move, A/B/C/START decide */
        UI.cur = 0;
        if (p & PAD_R) in1 &= ~0x01;
        if (p & PAD_L) in1 &= ~0x02;
        if (p & PAD_D) in1 &= ~0x04;
        if (p & PAD_U) in1 &= ~0x08;
        if (p & (PAD_A | PAD_B | PAD_C)) in1 &= ~0x10;
        if (p & PAD_START) in0 &= ~0x10;
    } else {
        /* playing: game controls */
        if (p & PAD_R) in1 &= ~0x01;
        if (p & PAD_L) in1 &= ~0x02;
        if (p & PAD_D) in1 &= ~0x04;
        if (p & PAD_U) in1 &= ~0x08;
        if (p & (PAD_A | PAD_C)) in1 &= ~0x10;
        if (p & (PAD_B | PAD_C)) in1 &= ~0x20;
        if (UI.ura) ura_frame(e, &in1);
#ifdef EXTEST   /* test build: EX on, Y and Z by turns every 4 s in play */
        UI.ex = 1;
#ifdef EXZHOLD   /* test: Z whenever player 1 holds an enemy (hold idle), at most every 2 s */
        { static u32 n; const u8 *P = SD_WRAM + 0xBE1C; ++n; if (mode == 8 && P[0x28] == 2 && P[0x29] == 4 && n > 60) { n = 0; e |= PAD_Z; } }
#elif defined(EXHORSE)   /* only on a horse, every 2 s */
        { static u32 n; if (mode == 8 && SD_WRAM[0xBE1C + 0x63] && ++n % 120 == 0) e |= (n / 120) & 1 ? PAD_Z : PAD_Y; }
#else
        { static u32 n; if (mode == 8 && ++n % 240 == 0) { u32 k = (n / 240) % 3; e |= k == 0 ? PAD_Y : k == 1 ? PAD_Z : PAD_X; } }
#endif
#endif
        if (UI.ura && UI.ex) ex_frame(e, &in1, 0);
        /* continue: START uses one of the lives set in Options */
        if ((e & PAD_START) && wr8(0xFF8293) == 0xFF && (mode == 8 || mode == 0x0C)) {
            if (UI.lives >= 10 || UI.lives_used + 1 < UI.lives) { UI.lives_used++; coin_start(); }
        } else if ((e & PAD_START) && mode == 8 && start_t >= 90) {
            UI.page = UI_PAUSE; UI.cur = PS_RESUME; UI.paused = 1; return 0;
        }
    }
#ifdef STARTSCENE   /* test builds: start at this scene */
    if (mode != 8) SD_WRAM[0x6391] = (SD_WRAM[0x6391] & 0xF0) | STARTSCENE; else
#endif
    if (mode != 8) SD_WRAM[0x6391] = (SD_WRAM[0x6391] & 0xF0) | stage_scene[UI.stage & 7];
    if (coin_t < 6) in0 &= ~0x01;
    if ((start_t >= 30 && start_t < 36) || (start_t >= 80 && start_t < 86)) in0 &= ~0x10;   /* the game needs a moment after the coin */
    if (coin_t < 0xFFFF) coin_t++;
    if (start_t < 0xFFFF) start_t++;
    u8 in2 = 0xFF, in3 = 0xFF;
#ifndef NOXPLAY   /* V3.9: players 2, 3 (Team Player on port 2, or a pad: player 2); V3.11: their characters are in the cart window */
    if (SD_WRAM[0x63AA] && UI.page == UI_NONE) xplayers(mode, &in0, &in2, &in3);
#endif
    for (int i = 0; i < 8; i += 2) { SD_P80[i] = in2; SD_P80[i + 1] = in1; }
    SD_P80[0x18] = in0;
    SD_PF1[0xC000] = 0xFF; SD_PF1[0xC001] = in3;
    return 1;
}
void ui_init(void) { UI.lives = 3; UI.stage = 0; UI.inv = 0; UI.page = UI_NONE; UI.cur = 0; UI.music = 10; UI.sfx = 10; UI.saved = -1;
#ifdef URATEST
    UI.ura = 1;
#endif
#ifdef STARTSTAGE   /* test builds: start at this stage (0-7) */
    UI.stage = STARTSTAGE;
#endif
#ifdef STARTINV
    UI.inv = 1;
#endif
#ifdef STARTFSA
    UI.fsa = 1;
#endif
}
