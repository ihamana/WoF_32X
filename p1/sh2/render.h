#ifndef RENDER_H
#define RENDER_H
void render_init(void);
void render_snapshot(void);     /* master, vblank interrupt, after the game frame */
void render_vint(void);         /* master, start of the vblank interrupt */
void render_loop(void);         /* master main loop */
void render_slave(void);
void render_bad(u32 pc);
#endif
