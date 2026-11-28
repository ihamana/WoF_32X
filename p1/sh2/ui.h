#ifndef UI_H
#define UI_H
/* MD pad bits in COMM0 (md/boot.s) */
#define PAD_U 0x001
#define PAD_D 0x002
#define PAD_L 0x004
#define PAD_R 0x008
#define PAD_A 0x010
#define PAD_B 0x020
#define PAD_C 0x040
#define PAD_START 0x080
#define PAD_X 0x100
#define PAD_Y 0x200
#define PAD_Z 0x400
#define PAD_MODE 0x800
enum { UI_NONE, UI_OPTIONS, UI_BTEST, UI_PAUSE, UI_SND, UI_CRED };
enum { PS_RESUME, PS_OPTIONS, PS_TITLE, PS_N };
enum { OPT_STAGE, OPT_LIVES, OPT_INV, OPT_FSA, OPT_URA, OPT_EX, OPT_MUSIC, OPT_SFX, OPT_BTEST, OPT_SND, OPT_EXIT, OPT_N };
typedef struct {
    volatile int page, cur, title, paused, six;
    volatile int stage, lives, inv, fsa, ura, lives_used, music, sfx;   /* ura: the Saturn version's URA mode (blue flame) */
    volatile int from_pause, want_reset;
    int rst_t;                 /* V2.9: frames since the last reset (a button in the attract right after a reset reset again)*/
    volatile int st_row, st_i[3], st_play;
    volatile int loadst, loadt, saved;          /* saved options: 0 not asked, 3 asked, 1 waiting, 2 done; saved: last value written (-1 none) */   /* sound test: row (music / heroes / others), index per row, 1 playing 2 paused */
    volatile u16 pad;
    volatile int cred_t;       /* V3.16: the port's credit page after the ending's SPECIAL THANKS (frames shown) */
    volatile u8 ex;            /* V3.7: EX buttons (URA on, 6-button pad): Y / Z play URA commands */
} ui_t;
extern ui_t UI;
int ui_frame(void);
#define ST_NMUS 40
#define ST_NHERO 14
#define ST_NOTH 110
extern const u16 st_hero[ST_NHERO], st_oth[ST_NOTH]; extern const u8 st_hero_c[ST_NHERO];
void ui_init(void);
u32 inv_dmg(u32 ea, u32 s);
u32 inv_time(void);
int fsa_force(u32 a0, u32 a1, u32 site);
int fsa_miss(u32 a0, u32 a1);
#endif
