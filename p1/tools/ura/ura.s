| Saturn "URA mode" (BLUE FLAME) for the arcade program: hooks called from patched sites (tools/ura/mkura.py).
| Code at 0x100000 (outside the arcade ROM: translated into x_ura() for the 32X, run as is by wofref).
| Data the code reads lives in the free prg area at 0xE7900 (section .udata).
| RAM: URA flag 0xFF2F00 (set by the SH-2 in play), 0xFF2F01 the option itself (title flame), per player 4 bytes at 0xFF2F10 + 4 * player:
|      +0 E8 (0xFF for 8 frames after down,up,down,up+A), +1 E9 (timer), +2.w EA (detector step * 2)
        .equ URA,  0xFF2F00
        .equ UVAR, 0xFF2F10

        .section .utext,"ax"
        .globl ura_flame
| title flame palette cycle (arcade 0xACF6 lea ($28,PC),A3 / adda.w (A3,D6.w),A3)
| V3.12: 0xAC1A (6: lea $FFFF8000,A5 / moveq #4,D5): title start; URA: one flame step first, so the flame starts blue
| (CPS Changer 0xADD8: moveq #1,D5 / moveq #0,D6 / bsr flame)
        .globl ura_ttl
ura_ttl:
        lea     0xffff8000, %a5
        tst.b   URA+1
        jbeq   1f
        moveq   #1, %d5
        moveq   #0, %d6
        jsr     0xacf2
1:      moveq   #4, %d5
        rts
| V3.12: 0x75B2 (10: movea.l #$914400,A2 / bra $75F0): the object palettes; URA: palette 1 (the fire) blue,
| red and blue swapped (CPS Changer 0x7710).  Leaves 0x75A6 like its bra / rts.
        .globl ura_pal
ura_pal:
        movea.l #0x914400, %a2
        jsr     0x75f0
        tst.b   URA
        jbne   2f
        tst.b   URA+1
        jbeq   1f
2:        move.w  #0xfdff, 0x914420
        move.w  #0xf9ef, 0x914422
        move.w  #0xf2cf, 0x914424
        move.w  #0xf0af, 0x914426
        move.w  #0xf07f, 0x914428
        move.w  #0xf04f, 0x91442a
        move.w  #0xf02d, 0x91442c
1:      addq.l  #4, %sp
        rts
ura_flame:
        lea     0xAD20, %a3
        tst.b   URA+1
        jbeq   1f
        lea     flame_b, %a3
1:      adda.w  (%a3,%d6.w), %a3
        rts


| ---------------------------------------------------------------- common
| pvar: A0 = player object -> A2 = its URA variables (other registers kept)
| V3.9: the game addresses players as 0xFFFFBE1C (word, sign-extended) as well as 0xFFBE1C: compare the low word
| (before, 0xFFFFBE1C matched neither, so every player used the third player's variables)
pvar:   move.w  %d0, -(%sp)
        move.w  %a0, %d0
        lea     UVAR, %a2
        cmpi.w  #0xBE1C, %d0
        jbeq   9f
        addq.l  #4, %a2
        cmpi.w  #0xBEFC, %d0
        jbeq   9f
        addq.l  #4, %a2
9:      move.w  (%sp)+, %d0
        rts

| ura_det: the Saturn's down,up,down,up+A detector (0x6080F40), run by Guan/Zhao/Huang/Wei each frame in URA mode.
| E8 = 0xFF for 8 frames once down, (release), up, down, up + A (pressed) came within 35 frames.  A0 = player
ura_det:
        movem.l %d0-%d1/%a2, -(%sp)
        bsr     pvar
        move.b  0xa0(%a0), %d1          | input bits: 0 R 1 L 2 D 3 U 4 A 5 B
        move.w  2(%a2), %d0             | step * 2
        jbeq   ds0
        subq.w  #2, %d0
        jbeq   ds1
        subq.w  #2, %d0
        jbeq   ds2
        subq.w  #2, %d0
        jbeq   ds3
        subq.w  #2, %d0
        jbeq   ds4
        subq.w  #2, %d0
        jbeq   ds5
        subq.w  #2, %d0
        jbeq   ds6
        jbra   dsx
ds0:    clr.b   (%a2)
        btst    #2, %d1
        jbeq   dsx
        move.w  #2, 2(%a2)
        jbra   dsx
ds1:    btst    #2, %d1
        jbne   dsx
        move.w  #4, 2(%a2)
        move.b  #35, 1(%a2)
        btst    #3, %d1
        jbeq   dstm
        move.w  #6, 2(%a2)
        jbra   dsx
ds2:    btst    #3, %d1
        jbeq   dstm
        move.w  #6, 2(%a2)
        jbra   dsx
ds3:    move.b  %d1, %d0
        andi.b  #15, %d0
        cmpi.b  #4, %d0
        jbne   dstm
        move.w  #8, 2(%a2)
        jbra   dsx
ds4:    move.b  %d1, %d0
        andi.b  #15, %d0
        cmpi.b  #8, %d0
        jbne   dstm
        move.w  #10, 2(%a2)
ds5:    btst    #4, 0xa2(%a0)           | A pressed this frame
        jbeq   dstm
        move.w  #12, 2(%a2)
        st      (%a2)
        move.b  #8, 1(%a2)
        jbra   dsx
ds6:    tst.b   (%a2)
        jbeq   dsrs
        subq.b  #1, 1(%a2)
        jbne   dsx
        clr.b   (%a2)
        jbra   dsx
dstm:   subq.b  #1, 1(%a2)
        jbne   dsx
dsrs:   clr.w   2(%a2)
dsx:    movem.l (%sp)+, %d0-%d1/%a2
        rts

| tst8: Z clear (bne) when URA is on and this player's E8 is set; N set when E8 is negative.  A0 = player
tst8:   move.l  %a2, -(%sp)
        tst.b   URA
        jbeq   1f
        bsr     pvar
        tst.b   (%a2)
1:      movea.l (%sp)+, %a2             | (movea keeps the flags)
        rts

| ---------------------------------------------------------------- Zhao Yun (character 2)
| 0x1CA46 (8 bytes -> 0x1CA4E): top of the character; URA: detector + the Saturn's down,up detector (0x601CBA0)
        .globl  c2_top
c2_top: tst.b   URA
        jbne   1f
        tst.b   0xb0(%a0)
        jbpl   0f
        move.l  #0x1cad4, (%sp)
0:      rts
1:      bsr     ura_det
        tst.b   0xb0(%a0)
        jbmi   c2tn
        jbne   c2tp
        clr.b   0xa7(%a0)               | URA: no deathblow request kept while idle
        move.b  0xa0(%a0), %d0
        btst    #2, %d0
        jbne   2f
        cmpi.b  #4, 0xb1(%a0)
        jbeq   3f
        clr.b   0xb1(%a0)
        jbra   c2td
2:      cmpi.b  #4, 0xb1(%a0)
        jbeq   c2td
        addq.b  #1, 0xb1(%a0)
        jbra   c2td
3:      move.b  #2, 0xb0(%a0)
        jsr     0xf98
        andi.w  #0x1f, %d0
        movea.l #0x1f5c, %a1
        move.b  (%a1,%d0.w), 0xb1(%a0)
        jbra   c2td
c2tp:   move.b  0xa0(%a0), %d1
        andi.w  #0xf, %d1
        moveq   #0, %d0
        cmpi.b  #8, %d1
        jbeq   4f
        moveq   #-5, %d0
        cmpi.b  #0xa, %d1
        jbeq   4f
        moveq   #5, %d0
        cmpi.b  #9, %d1
        jbeq   4f
        subq.b  #1, 0xb1(%a0)
        jbne   c2td
        clr.b   0xb0(%a0)
        jbra   c2td
4:      move.w  %d0, 0xc2(%a0)
        move.b  #0xc, 0xb1(%a0)
        st      0xb0(%a0)
        jbra   c2td
c2tn:   subq.b  #1, 0xb1(%a0)
        jbne   5f
        clr.b   0xb0(%a0)
        clr.b   0xa7(%a0)               | URA
        jbra   c2td
5:      btst    #4, 0xa2(%a0)           | URA: A in the up window asks for the deathblow
        jbeq   c2td
        st      0xa7(%a0)
c2td:   move.l  #0x1cade, (%sp)
        rts

| 0x1CBA8 (6 -> 0x1CBAE): standing, attack pressed?  URA: down,up,down,up+A -> the double deathblow
        .globl  c2_std
c2_std: bsr     tst8
        jbne   c2_go
        btst    #4, %d5
        jbne   1f
        move.l  #0x1cc22, (%sp)
1:      rts
c2_go:  addq.l  #4, %sp                 | leave the hook: the move starts in place of the handler's code
| the double deathblow (Saturn 0x601D010)
c2_ura: bclr    #7, (%a0)
        clr.b   0xb0(%a0)
        move.b  #3, 0x78(%a0)
        jsr     0x1702
        move.w  #8, 0x94(%a0)
        move.w  #0xc10, 0x7a(%a0)
        move.l  #0x1cd24, 0x64(%a0)
        move.l  #0x02001200, 0x28(%a0)
        lea     anim_c2, %a4
        jmp     0x247c
c2_nrm: addq.l  #4, %sp
        jmp     0x1cbb4                 | the normal deathblow

| 0x1CBB4 (6 -> 0x1CBBA): normal deathblow start; URA (0x601D094): detector reset, bit 7 and the down,up state cleared
        .globl  c2_dbs
c2_dbs: tst.b   URA
        jbeq   1f
        move.l  %a2, -(%sp)
        bsr     pvar
        clr.w   2(%a2)
        movea.l (%sp)+, %a2
        bclr    #7, (%a0)
        clr.b   0xb0(%a0)
1:      move.b  #3, 0x78(%a0)
        rts

| 0x1CCD6 (6 -> 0x1CCDC): normal deathblow, step 0; URA (0x601D230): A4 cleared
        .globl  c2_db0
c2_db0: tst.b   URA
        jbeq   1f
        clr.b   0xa4(%a0)
1:      move.w  0xc2(%a0), %d1
        jbne   2f
        move.l  #0x1cce0, (%sp)
2:      rts

| 0x1CF8C (8 -> 0x1CF94): sub-state 0x0A (down + jump) step 1; URA (0x601DA28): deathblows can cancel it
        .globl  c2_0a1
c2_0a1: tst.b   URA
        jbeq   1f
        bsr     tst8
        bmi     c2_go
        tst.b   0xa4(%a0)
        jbeq   1f
        tst.b   0xb0(%a0)
        bmi     c2_nrm
1:      move.w  0x40(%a0), %d0
        add.w   %d0, 4(%a0)
        rts

| 0x1CFC2 (6 -> 0x1CFC8): sub-state 0x0A, falling; URA (0x601DAA8): the double deathblow first
        .globl  c2_0a2
c2_0a2: bsr     tst8
        bmi     c2_go
        tst.b   0xa4(%a0)
        jbne   1f
        move.l  #0x1cfd0, (%sp)
1:      rts

| 0x1D1C0 (6 -> 0x1D1C6): holding an enemy; URA (0x601DF54): the double deathblow first
        .globl  c2_grb
c2_grb: bsr     tst8
        bmi     c2_go
        btst    #4, %d5
        jbne   1f
        move.l  #0x1d1fe, (%sp)
1:      rts

| 0x1CB58 (8 -> 0x1CB60): state 0x0200 dispatch; sub-state 0x12 = the double deathblow (Saturn table 0x060B2888)
        .globl  c2_d200
c2_d200: move.b 0x2a(%a0), %d0
        cmpi.b  #0x12, %d0
        jbne   1f
        bsr     c2_h12
        move.l  #0x1cb64, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1cb6c, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts

| 0x1D146 (8 -> 0x1D14E): state 0x0204 dispatch; the URA air throw (sub-state 0x12) uses the air throw handler (4)
        .globl  c2_d204
c2_d204: move.b 0x2a(%a0), %d0
        cmpi.b  #4, %d0
        jbls   1f
        move.b  #4, %d0
1:      move.l  %a1, -(%sp)
        lea     0x1d15a, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts

| 0x1D34C (12 -> 0x1D358): air throw start; URA (0x601E2E2): a low enemy is pulled up to the player
        .globl  c2_pul
c2_pul: tst.b   URA
        jbeq   1f
        cmpi.w  #16, 0xc(%a1)
        jbgt   1f
        move.w  0xc(%a0), 0xc(%a1)
        move.w  4(%a0), 4(%a1)
        rts
1:      move.w  0xc(%a1), 0xc(%a0)
        move.w  4(%a1), 4(%a0)
        rts

| 0x1D3A2 (6: subq.b #1,($1f,A0) / rts): air throw, waiting; URA (0x601E398): A4 cleared
        .globl  c2_tw
c2_tw:  subq.b  #1, 0x1f(%a0)
        tst.b   URA
        jbeq   1f
        clr.b   0xa4(%a0)
1:      addq.l  #4, %sp
        rts

| 0x1D424 (8 -> 0x1D42C): air throw, landed; URA (0x601E4B0): deathblows can follow
        .globl  c2_tl
c2_tl:  tst.b   URA
        jbeq   1f
        bsr     tst8                    | V3.12: no stage-9 exception for Zhao Yun (CPS Changer 0x21FC2)
        bmi     c2_go
        tst.b   0xa4(%a0)
        jbeq   1f
        tst.b   0xb0(%a0)
        bmi     c2_nrm
1:      jsr     0x2470
        tst.w   0x32(%a0)
        rts

| the double deathblow's handler (Saturn 0x601D3E8): small jump, landing, big jump, landing, recovery
c2_h12: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jbeq   h0
        subq.w  #2, %d0
        jbeq   h1
        subq.w  #2, %d0
        beq     h2
        subq.w  #2, %d0
        beq     h3
        subq.w  #2, %d0
        beq     h4
hr:     rts
h0:     jsr     0x2470
        tst.b   0x32(%a0)
        jbne   hr
        moveq   #0, %d0
        move.b  %d0, 0xc0(%a0)
        move.b  %d0, 0x1f(%a0)
        move.w  #0x520, 0x48(%a0)
        move.w  #0xff34, 0x4a(%a0)
        moveq   #1, %d1
        tst.b   0x16(%a0)
        jbeq   1f
        moveq   #-1, %d1
1:      move.w  %d1, 0x40(%a0)
        move.b  #2, 0x2b(%a0)
        move.b  #4, 0x97(%a0)
        move.w  #0x55, %d0
        jmp     0x5ab6
h1:     jsr     0x2470
        tst.b   0x32(%a0)
        jbeq   1f
        move.b  #4, 0x2b(%a0)
        move.w  #0x420, 0x7a(%a0)
        rts
1:      move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        jsr     0x10bc
        tst.w   0xc(%a0)
        jbgt   hr
        clr.l   0xc(%a0)
        rts
h2:     jsr     0x24be
        tst.b   0x32(%a0)
        jbne   hr
        moveq   #0, %d0
        move.b  %d0, 0xc0(%a0)
        move.b  %d0, 0x1f(%a0)
        move.w  #0xc00, 0x48(%a0)
        move.w  #0xff80, 0x4a(%a0)
        move.b  #6, 0x2b(%a0)
        move.b  #4, 0x97(%a0)
        move.w  #0xb00, %d1
        tst.b   0x16(%a0)
        jbeq   1f
        neg.w   %d1
1:      move.w  %d1, 0x40(%a0)
        clr.w   0x42(%a0)
        move.w  #0x55, %d0
        jmp     0x5ab6
h3:     jsr     0x2470
        tst.w   0x48(%a0)
        jbmi   1f                      | V3.12: friction while rising (CPS Changer 0x2187C; was inverted)
        jsr     0x10d2
        move.w  0x40(%a0), %d1
        move.w  %d1, %d0
        asr.w   #4, %d0
        sub.w   %d0, %d1
        move.w  %d1, 0x40(%a0)
1:      tst.b   0xc0(%a0)
        jbne   2f
        tst.w   0x48(%a0)
        jbgt   2f
        addi.b  #0x20, 0x1f(%a0)
        bne     hr
        st      0xc0(%a0)
2:      jsr     0x10bc
        tst.w   0xc(%a0)
        bgt     hr
        move.b  #8, 0x2b(%a0)
        clr.l   0xc(%a0)
        clr.w   0x94(%a0)
        jsr     0x5ebe
        movea.l #0x72e14, %a4
        jmp     0x247c
h4:     jmp     0x1ce4c



| ---------------------------------------------------------------- Guan Yu (character 0)
| 0x1ADB0 (6: jsr $1766.l): top; URA: the detector first (0x6064A34)
        .globl  c0_top
c0_top: tst.b   URA
        jeq     1f
        bsr     ura_det
1:      jsr     0x1766
        rts
| 0x1AE70 (6 -> 0x1AE76): standing, attack?  URA (0x6064C92): down,up,down,up+A -> the double deathblow
        .globl  c0_std
c0_std: bsr     tst8
        jne     c0_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1aed0, (%sp)
1:      rts
c0_go:  addq.l  #4, %sp
| the double deathblow (Saturn 0x6064C04): two dashes, then the deathblow
c0_ura: jsr     0x1702
        move.w  #6, 0x94(%a0)
        move.w  #0xc40, 0x7a(%a0)
        move.l  #0x02001000, 0x28(%a0)
        lea     anim_c0, %a4
        jmp     0x247c
c0_nrm: addq.l  #4, %sp
        jmp     0x1ae7c                 | the deathblow (Saturn 0x6064BB0)
| 0x1AEEE (6 -> 0x1AEF4): down + jump; URA (0x6064D54): the whole state written (step 0)
        .globl  c0_dj
c0_dj:  move.b  #10, 0x2a(%a0)
        tst.b   URA
        jeq     1f
        move.b  #2, 0x28(%a0)
        clr.b   0x29(%a0)
        clr.b   0x2b(%a0)
1:      rts
| 0x1AE18 (8 -> 0x1AE20): state 0x0200 dispatch; sub-state 0x10 = the double deathblow (Saturn table 0x060D1118)
        .globl  c0_d200
c0_d200: move.b 0x2a(%a0), %d0
        cmpi.b  #0x10, %d0
        jne     1f
        bsr     c0_h10
        move.l  #0x1ae24, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1ae30, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| 0x1B556 (8 -> 0x1B55E): state 0x0204 dispatch; the URA air throw (0x12) uses the air throw handler (4)
        .globl  c0_d204
c0_d204: move.b 0x2a(%a0), %d0
        cmpi.b  #6, %d0
        jls     1f
        move.b  #4, %d0
1:      move.l  %a1, -(%sp)
        lea     0x1b56e, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| c0dbs: URA deathblow checks (A4 + down,up -> the deathblow), as the Saturn's sub-state 0x0A (0x606555E...)
c0dbs:  bsr     tst8
        jne     1f
        tst.b   0xa4(%a0)
        jeq     2f
        tst.b   0xb0(%a0)
        jpl     2f
        addq.l  #4, %sp
        jra     c0_nrm
1:      addq.l  #4, %sp
        jra     c0_go
2:      rts
| 0x1B336 (6 -> 0x1B33C): sub-state 0x0A step 0
        .globl  c0_0a0
c0_0a0: tst.b   URA
        jeq     1f
        bsr     c0dbs
1:      jsr     0x2470
        rts
| 0x1B34E (6 -> 0x1B354): sub-state 0x0A step 0 started; URA (0x60655B2): A4 cleared
        .globl  c0_0a0b
c0_0a0b: move.b #2, 0x2b(%a0)
        tst.b   URA
        jeq     1f
        clr.b   0xa4(%a0)
1:      rts
| 0x1B372 (8 -> 0x1B37A): sub-state 0x0A step 1 (0x60655F4)
        .globl  c0_0a1
c0_0a1: tst.b   URA
        jeq     1f
        bsr     c0dbs
1:      move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        rts
| 0x1B3B0 (6 -> 0x1B3B6): sub-state 0x0A, last step (0x60656A4): URA goes to the full deathblow start
        .globl  c0_0an
c0_0an: tst.b   URA
        jeq     1f
        bsr     c0dbs
        move.l  #0x1b3d6, (%sp)
        rts
1:      tst.b   0xa4(%a0)
        jne     2f
        move.l  #0x1b3d6, (%sp)
2:      rts
| 0x1B290 (6 -> 0x1B296): sub-state 0x0C attack animation; URA (0x60653F8): the Saturn's animation 51
        .globl  c0_0c
c0_0c:  movea.l #0x709be, %a4
        tst.b   URA
        jeq     1f
        lea     anim_c0b, %a4
1:      rts
| 0x1B5DA (6 -> 0x1B5E0): holding an enemy; URA (0x6065B36): the double deathblow first
        .globl  c0_grb
c0_grb: bsr     tst8
        jne     c0_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1b61c, (%sp)
1:      rts
| 0x1B76C (12 -> 0x1B778): air throw start; URA (0x6065E42): Guan does not move to the enemy
        .globl  c0_ta1
c0_ta1: tst.b   URA
        jne     1f
        move.w  0xc(%a1), 0xc(%a0)
        move.w  4(%a1), 4(%a0)
        move.w  8(%a1), 8(%a0)
        rts
1:      move.w  8(%a0), 8(%a1)              | V3.12: the opponent takes Guan Yu's height (CPS Changer 0x1FC92)
        rts
| 0x1B7A4 (18 -> 0x1B7B6): air throw start; URA (0x6065EAA): other jump values
        .globl  c0_ta2
c0_ta2: tst.b   URA
        jne     1f
        move.w  #0xff5a, 0x4a(%a0)
        move.b  #2, 0x2b(%a0)
        move.b  #8, 0x1f(%a0)
        rts
1:      move.b  0x16(%a0), 0x96(%a0)
        clr.w   0x48(%a0)
        move.w  #0xff58, 0x4a(%a0)
        move.b  #2, 0x2b(%a0)
        move.b  #10, 0x1f(%a0)
        rts
| 0x1B94C (6 -> 0x1B952): throw (6) at the top; URA (0x60661B8): A4 cleared
        .globl  c0_s6a
c0_s6a: addi.b  #0x20, 0x1f(%a0)
        jne     1f
        tst.b   URA
        jeq     1f
        clr.b   0xa4(%a0)
        tst.b   0x1f(%a0)
1:      rts
| 0x1B9DA (6 -> 0x1B9E0): throw (6) landed; URA (0x60662C8): deathblows can follow
        .globl  c0_s6b
c0_s6b: tst.b   URA
        jeq     1f
        bsr     tst8                        | V3.12: no stage-9 exception (CPS Changer)
        jne     c0_go
        tst.b   0xa4(%a0)
        jeq     1f
        tst.b   0xb0(%a0)
        jpl     1f
        clr.b   0xa4(%a0)
        jra     c0_nrm
1:      addi.b  #0x20, 0x1f(%a0)
        rts

| the double deathblow's handler (Saturn 0x6066764)
c0_h10: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jeq     k0
        subq.w  #2, %d0
        jeq     k1
        subq.w  #2, %d0
        jeq     k2
        subq.w  #2, %d0
        jeq     k3
        subq.w  #2, %d0
        jeq     k4
        subq.w  #2, %d0
        jeq     k5
kr:     rts
k0:     jsr     0x2470
        tst.w   0x32(%a0)
        jeq     kr
        jsr     0x1702
        move.b  #2, 0x2b(%a0)
        move.b  #16, 0x97(%a0)
        move.b  #4, 0x1f(%a0)
kd:     move.w  #4, 0x40(%a0)
        jsr     0x5e68
        tst.b   0x16(%a0)
        jeq     kr
        neg.w   0x40(%a0)
        rts
k1:     move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        subq.b  #1, 0x1f(%a0)
        jne     kr
        move.b  #4, 0x2b(%a0)
ke:     jsr     0x616c
        move.b  #8, 0x1f(%a0)
        move.w  #0x300, 0x40(%a0)
        move.w  #0xffd0, 0x42(%a0)
        tst.b   0x16(%a0)
        jeq     kr
        neg.w   0x40(%a0)
        neg.w   0x42(%a0)
        rts
k2:     jsr     0x10d2
        tst.w   0xc(%a0)
        jgt     1f
        clr.w   0x48(%a0)
        jra     2f
1:      jsr     0x10bc
2:      subq.b  #1, 0x1f(%a0)
        jne     kr
        move.b  #6, 0x2b(%a0)
        rts
k3:     jsr     0x2470
        tst.w   0x32(%a0)
        jeq     kr
        jsr     0x1702
        move.b  #8, 0x2b(%a0)
        move.b  #16, 0x97(%a0)
        move.b  #8, 0x1f(%a0)
        jra     kd
k4:     move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        subq.b  #1, 0x1f(%a0)
        jne     kr
        move.b  #10, 0x2b(%a0)
        jra     ke
k5:     jsr     0x10d2
        tst.w   0xc(%a0)
        jgt     1f
        clr.w   0x48(%a0)
        jra     2f
1:      jsr     0x10bc
2:      subq.b  #1, 0x1f(%a0)
        jne     kr
        clr.w   0x94(%a0)
        clr.b   0x2b(%a0)
        clr.b   0x2a(%a0)
        jmp     0x1ae7c


| ---------------------------------------------------------------- Huang Zhong (character 3)
| 0x1D4A2 (8 -> 0x1D4AA): top; URA: the detector first (0x6067CE8)
        .globl  c3_top
c3_top: tst.b   URA
        jeq     1f
        bsr     ura_det
1:      jsr     0x1766
        jsr     0x2008
        rts
| 0x1D554 (8 -> 0x1D55C): standing, attack?  URA (0x6067ED8)
        .globl  c3_std
c3_std: bsr     tst8
        jne     c3_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1d5fc, (%sp)
1:      rts
c3_go:  addq.l  #4, %sp
| the double deathblow (Saturn 0x60687A4): the state only, the handler sets up
c3_ura: bclr    #7, (%a0)
        move.l  #0x02001200, 0x28(%a0)
        rts
c3_nrm: addq.l  #4, %sp
        jmp     0x1d584                 | the deathblow (Saturn 0x606807C)
| 0x1D6F0 (6 -> 0x1D6F6): deathblow (0x0E) started; URA (0x606825C): no deathblow request
        .globl  c3_db0
c3_db0: move.b  #4, 0x97(%a0)
        tst.b   URA
        jeq     1f
        clr.b   0xa7(%a0)
1:      rts
| 0x1D730 (6 -> 0x1D736): deathblow (0x0E) landed; URA (0x60682C6): deathblows can follow
        .globl  c3_db1
c3_db1: bsr     tst8
        jmi     c3_go
        tst.b   URA
        jeq     1f
        tst.b   0xa7(%a0)
        jmi     c3_nrm
1:      move.b  #4, 0x2b(%a0)
        rts
| 0x1D88E (6 -> 0x1D894): sub-state 0x0C attack animation; URA (0x6068616): the Saturn's animation 46
        .globl  c3_0c
c3_0c:  movea.l #0x78f58, %a4
        tst.b   URA
        jeq     1f
        lea     anim_c3b, %a4
1:      rts
| 0x1D974 (8 -> 0x1D97C: clr.w ($34,A0) / jsr $5e68): sub-state 0x0A; URA (0x6068860): A + down,up -> the deathblow
        .globl  c3_0a
c3_0a:  clr.w   0x34(%a0)
        jsr     0x5e68
        tst.b   URA
        jeq     1f
        btst    #4, 0xa2(%a0)
        jeq     1f
        tst.b   0xb0(%a0)
        jmi     c3_nrm
1:      rts
| 0x1D504 (8 -> 0x1D50C): state 0x0200 dispatch; sub-state 0x12 = the double deathblow (Saturn table 0x060D1274)
        .globl  c3_d200
c3_d200: move.b 0x2a(%a0), %d0
        cmpi.b  #0x12, %d0
        jne     1f
        bsr     c3_h12
        move.l  #0x1d510, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1d518, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| 0x1DA96 (8 -> 0x1DA9E): state 0x0204 dispatch; sub-states 6.. = the URA air throw (Saturn 0x606942C)
        .globl  c3_d204
c3_d204: move.b 0x2a(%a0), %d0
        cmpi.b  #4, %d0
        jls     1f
        bsr     c3_t12
        move.l  #0x1daa2, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1daaa, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| 0x1DB12 / 0x1DBEA (6): holding an enemy; URA (0x6068DC0, 0x6068F76): the double deathblow first
        .globl  c3_g1
c3_g1:  bsr     tst8
        jmi     c3_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1db38, (%sp)
1:      rts
        .globl  c3_g2
c3_g2:  bsr     tst8
        jmi     c3_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1dc1a, (%sp)
1:      rts
| 0x1DC74 (8 -> 0x1DC7C): throw (2) started; URA (0x60690FA): no deathblow request
        .globl  c3_s2a
c3_s2a: move.l  #0x5e68, 0x64(%a0)
        tst.b   URA
        jeq     1f
        clr.b   0xa7(%a0)
1:      rts
| 0x1DD04 (8 -> 0x1DD0C): throw (2) last step; URA (0x606923E): deathblows can follow
        .globl  c3_tl
c3_tl:  tst.b   URA
        jeq     1f
        bsr     tst8                        | V3.12: no stage-9 exception (CPS Changer 0x229F2)
        jmi     c3_go
        tst.b   0xa7(%a0)
        jmi     c3_nrm
1:      jsr     0x2470
        tst.b   0x33(%a0)
        rts

| the double deathblow's handler (Saturn 0x60689EC): advance with the animation, a dash, then the deathblow
c3_h12: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jeq     m0
        subq.w  #2, %d0
        jeq     m1
        subq.w  #2, %d0
        jeq     m2
        jra     mend
m0:     clr.w   0x48(%a0)
        move.w  #0xffc8, 0x4a(%a0)
        move.b  #2, 0x2b(%a0)
        jsr     0x1702
        move.w  #6, 0x94(%a0)
        move.w  #0xc40, 0x7a(%a0)
        move.l  #anim_c3, 0x2c(%a0)
        clr.w   0x34(%a0)
        jsr     0x5e68
m1:     bsr     mfall
        subq.w  #1, 0x34(%a0)
        jgt     mend
        jsr     0x2478
        move.b  0x32(%a0), %d1
        ext.w   %d1
        tst.b   0x16(%a0)
        jeq     1f
        neg.w   %d1
1:      add.w   %d1, 4(%a0)
        tst.b   0x33(%a0)
        jeq     mend
        clr.b   0xa4(%a0)
        move.b  #4, 0x2b(%a0)
        move.b  #16, 0x1f(%a0)
        jsr     0x616c
        move.w  #0x300, %d1
        moveq   #-48, %d2
        tst.b   0x16(%a0)
        jeq     2f
        neg.w   %d1
        moveq   #48, %d2
2:      move.w  %d1, 0x40(%a0)
        move.w  %d2, 0x42(%a0)
        jra     mend
m2:     bsr     mfall
        jsr     0x10d2
        subq.b  #1, 0x1f(%a0)
        jne     mend
        jsr     0x1d584
mend:   jmp     0x2698
mfall:  tst.w   0xc(%a0)
        jle     1f
        jsr     0x10bc
        tst.l   0xc(%a0)
        jgt     1f
        clr.w   0x48(%a0)
        clr.l   0xc(%a0)
        move.w  #0xffc8, 0x4a(%a0)
1:      rts

| the URA air throw (Saturn 0x606942C), A1 = the thrown enemy
c3_t12: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jeq     1f
        cmpi.b  #2, %d0
        jeq     3f
        rts
1:      addi.w  #0x10, -0x5a(%a5)
        moveq   #22, %d4
        move.w  #0x80, %d5
        move.w  #0xc0, %d6
        jsr     0x1bca
        jsr     0x1684                 | V3.12: damage held in +0x88 (CPS Changer jsr 0x1706)
        movea.w 0x68(%a0), %a1
        move.w  #0x100, 0x74(%a1)
        move.w  0x7c(%a0), 0x7e(%a1)
        move.b  0x16(%a0), 0x96(%a1)
        move.b  #2, 0x2b(%a0)
        move.w  #0xffc8, 0x4a(%a0)
        clr.w   0x48(%a0)
        move.l  #0x5e68, 0x64(%a0)
        move.b  #4, 0x97(%a0)
        jsr     0x5e68
        movea.l #0x78d54, %a4
        jmp     0x247c
3:      tst.w   0xc(%a0)
        jle     4f
        move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
4:      move.w  0x48(%a0), %d1
        add.w   0x4a(%a0), %d1
        move.w  %d1, 0x48(%a0)
        ext.l   %d1
        lsl.l   #8, %d1                 | V3.12: the height moves by the new speed only (CPS Changer 0x22B3A)
        move.l  %a2, -(%sp)
        lea     0xc(%a0), %a2
        btst    #1, 0x30(%a0)
        jeq     5f
        lea     0xc(%a1), %a2
5:      add.l   %d1, (%a2)
        jpl     6f
        clr.l   (%a2)
6:      movea.l (%sp)+, %a2
        jsr     0x24be
        tst.b   0x33(%a0)
        jpl     7f
        move.l  #0x02000000, 0x28(%a0)
7:      rts

| ---------------------------------------------------------------- Wei Yan (character 4)
| 0x1DE12 (8 -> 0x1DE1A): top; URA: the detector first (0x605DC44)
        .globl  c4_top
c4_top: tst.b   URA
        jeq     1f
        bsr     ura_det
1:      jsr     0x1766
        jsr     0x1f7c
        rts
| 0x1DEC2 (8 -> 0x1DECA): standing, attack?  URA (0x605DDFC): down,up,down,up+A -> the double deathblow
        .globl  c4_std
c4_std: bsr     tst8
        jne     c4_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1dfda, (%sp)
1:      rts
c4_go:  addq.l  #4, %sp
| the double deathblow (Saturn 0x605DFCC)
c4_ura: move.b  #3, 0x78(%a0)
        move.l  #0x1e13a, 0x64(%a0)
        move.w  #8, 0x94(%a0)
        jsr     0x1702
        move.w  #0xc50, 0x7a(%a0)
        move.l  #0x02001200, 0x28(%a0)
        movea.l #0x7d58c, %a4
        jmp     0x247c
c4_nrm: addq.l  #4, %sp
        jmp     0x1ded2
| 0x1E002 (10: move.b #$a,($1f,A0) / jmp $247c): down + jump; URA (0x605DED0, 0x605DEFE): timer 3, no deathblow request, flags & 0x20
        .globl  c4_dj
c4_dj:  addq.l  #4, %sp
        tst.b   URA
        jne     1f
        move.b  #10, 0x1f(%a0)
        jmp     0x247c
1:      move.b  #3, 0x1f(%a0)
        clr.b   0xa7(%a0)
        jsr     0x247c
        andi.b  #0x20, 0x30(%a0)
        rts
| 0x1E352 (6 -> 0x1E358): sub-state 0x0A entry; URA (0x605EB5C): flags & 0x20 every frame
        .globl  c4_0ae
c4_0ae: tst.b   URA
        jeq     1f
        andi.b  #0x20, 0x30(%a0)
1:      tst.w   0xc(%a0)
        jgt     2f
        move.l  #0x1e362, (%sp)
2:      rts
| 0x1E36C (8 -> 0x1E374): sub-state 0x0A step 0; URA (0x605EBB0): the deathblows are called (not jumped to), then the step goes on
        .globl  c4_0a0
c4_0a0: tst.b   URA                     | V3.12: leave the state like the CPS Changer (0x232FC; the old code came back here)
        jeq     2f
        bsr     tst8
        jmi     c4_go
        tst.b   0xa7(%a0)
        jmi     c4_nrm
2:      jsr     0x2470
        tst.w   0x32(%a0)
        rts
| 0x1E390 (10 -> 0x1E39A): sub-state 0x0A step 0 end; URA (0x605EC22): no deathblow request
        .globl  c4_0ab
c4_0ab: move.w  #0xffc8, 0x4a(%a0)
        clr.w   0x48(%a0)
        tst.b   URA
        jeq     1f
        clr.b   0xa7(%a0)
1:      rts
| 0x1E39C (6 -> 0x1E3A2): sub-state 0x0A step 1; URA (0x605EC38): no timer, the double deathblow first
        .globl  c4_0a1
c4_0a1: tst.b   URA
        jeq     1f
        bsr     tst8
        jmi     c4_go
        move.l  #0x1e3aa, (%sp)
        rts
1:      tst.b   0x1f(%a0)
        jne     2f
        move.l  #0x1e3aa, (%sp)
2:      rts
| 0x1E3E8 (8 -> 0x1E3F0): sub-state 0x0A falling; URA (0x605ECF0): the double deathblow first
        .globl  c4_0an
c4_0an: bsr     tst8
        jmi     c4_go
        tst.b   0xa7(%a0)
        jmi     c4_nrm
        rts
| 0x1DE72 (8 -> 0x1DE7A): state 0x0200 dispatch; sub-state 0x12 = the double deathblow (Saturn table 0x060CD998)
        .globl  c4_d200
c4_d200: move.b 0x2a(%a0), %d0
        cmpi.b  #0x12, %d0
        jne     1f
        bsr     c4_h12
        move.l  #0x1de7e, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1de86, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| 0x1E562 (8 -> 0x1E56A): state 0x0204 dispatch; sub-state 0x12 = the URA air throw (Saturn 0x605F990)
        .globl  c4_d204
c4_d204: move.b 0x2a(%a0), %d0
        cmpi.b  #0x12, %d0
        jne     1f
        bsr     c4_t12
        move.l  #0x1e56e, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1e576, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| 0x1E2D4 (6 -> 0x1E2DA): sub-state 0x0C attack animation; URA (0x605E9FE): the Saturn's animation 52
        .globl  c4_0c
c4_0c:  movea.l #0x7d73e, %a4
        tst.b   URA
        jeq     1f
        lea     anim_c4b, %a4
1:      rts
| 0x1E5DE (6 -> 0x1E5E4): holding an enemy; URA (0x605F146): the double deathblow first
        .globl  c4_grb
c4_grb: bsr     tst8
        jmi     c4_go
        btst    #4, %d5
        jne     1f
        move.l  #0x1e61c, (%sp)
1:      rts
| 0x1E840 (6 -> 0x1E846): air throw, landing with the button; URA (0x605F626): no deathblow request
        .globl  c4_t1
c4_t1:  tst.b   URA
        jeq     1f
        clr.b   0xa7(%a0)
1:      move.b  #10, 0x1f(%a0)
        rts
| 0x1E8DA (8 -> 0x1E8E2): air throw, last step; URA (0x605F786): deathblows can follow
        .globl  c4_tl
c4_tl:  tst.b   URA
        jeq     1f
        bsr     tst8                        | V3.12: no stage-9 exception (CPS Changer 0x23898)
        jmi     c4_go
        tst.b   0xa7(%a0)
        jmi     c4_nrm
1:      jsr     0x2470
        tst.b   0x33(%a0)
        rts

| the double deathblow's handler (Saturn 0x605E610, steps 0x060CD9E0)
c4_h12: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jeq     g0
        subq.w  #2, %d0
        jeq     g1
        subq.w  #2, %d0
        jeq     g2
        subq.w  #2, %d0
        jeq     g3
        subq.w  #2, %d0
        jeq     g4
        subq.w  #2, %d0
        jeq     g5
        subq.w  #2, %d0
        jeq     g6
gr:     rts
g0:     move.b  #2, 0x2b(%a0)
        move.b  #4, 0x97(%a0)
        move.w  #0x400, %d1
        moveq   #-32, %d2
        tst.b   0x16(%a0)
        jeq     1f
        neg.w   %d1
        neg.w   %d2
1:      move.w  %d1, 0x40(%a0)
        move.w  %d2, 0x42(%a0)
        move.w  #0x280, 0x48(%a0)
        move.w  #0xffd0, 0x4a(%a0)
        jmp     0x5e68
g1:     jsr     0x10d2
        cmpi.w  #0xfa00, 0x48(%a0)
        jle     1f
        jsr     0x10bc
        tst.l   0xc(%a0)
        jpl     1f
        clr.l   0xc(%a0)
1:      jsr     0x2470
        tst.b   0x34(%a0)
        jeq     gr
        move.b  #4, 0x2b(%a0)
        rts
g2:     jsr     0x1702
        move.w  #0x7e0, 0x7a(%a0)
        move.b  #6, 0x2b(%a0)
        movea.l #0x7d5e6, %a4
        jmp     0x247c
g3:     jsr     0x24be
        tst.w   0x32(%a0)
        jne     gr
        move.b  #10, 0x1f(%a0)
        move.b  #8, 0x2b(%a0)
        move.b  #4, 0x97(%a0)
        move.w  #0x300, %d1
        moveq   #-32, %d2
        moveq   #16, %d3
        tst.b   0x16(%a0)
        jeq     1f
        neg.w   %d1
        neg.w   %d2
                                        | V3.12: +0x42 stays +16 either way (CPS Changer 0x23110)
1:      move.w  %d1, 0x40(%a0)
        move.w  %d3, 0x42(%a0)
        move.w  %d2, 0x46(%a0)
        move.w  #0x200, 0x48(%a0)
        move.w  #0x20, 0x4a(%a0)
        jmp     0x5e68
g4:     tst.b   0x1f(%a0)
        jeq     1f
        subq.b  #1, 0x1f(%a0)
        jne     1f
        jsr     0x13d2
        jcs     1f
        move.w  #0x101, (%a1)
        move.w  4(%a0), 4(%a1)
        move.w  8(%a0), 8(%a1)
        move.w  0xc(%a0), 0xc(%a1)
        move.w  0x10(%a0), 0x10(%a1)
        move.b  0x16(%a0), 0x16(%a1)
        move.w  #5, 0x20(%a1)
        move.b  #4, 0x1f(%a1)
1:      jsr     0x24be
        tst.w   0x32(%a0)
        jmi     gr
        jne     2f
        jsr     0x10d2
        jmp     0x10bc
2:      move.w  0x46(%a0), 0x42(%a0)
        clr.w   0x48(%a0)
        move.w  #0xffc0, 0x4a(%a0)
        move.b  #10, 0x2b(%a0)
        rts
g5:     jsr     0x10d2
        jsr     0x2470
        tst.w   0x32(%a0)
        jne     gr
        jsr     0x10bc
        tst.w   0xc(%a0)
        jgt     gr
        moveq   #0, %d0
        move.l  %d0, 0xc(%a0)
        move.w  %d0, 0x94(%a0)
        move.b  #12, 0x2b(%a0)
        movea.l #0x7d730, %a4
        jmp     0x247c
g6:     jmp     0x1e322

| the URA air throw (Saturn 0x605F990), A1 = the thrown enemy
c4_t12: moveq   #0, %d0
        move.b  0x2b(%a0), %d0
        jeq     1f
        cmpi.b  #2, %d0
        jeq     3f
        rts
1:      move.b  #3, 0x1f(%a0)
        clr.w   0x86(%a0)
        movea.w 0x68(%a0), %a1
        moveq   #14, %d4
        move.w  #32, %d5
        move.w  #64, %d6
        jsr     0x1bca
        jsr     0x1684                 | V3.12: damage held in +0x88 (CPS Changer jsr 0x1706)
        move.w  #0x200, 0x74(%a1)
        bclr    #7, (%a1)
        move.l  #0x5e68, 0x64(%a0)
        addi.w  #0x10, -0x5a(%a5)
        move.w  0x7c(%a0), 0x7e(%a1)
        move.b  0x16(%a0), 0x96(%a1)
        move.b  #2, 0x2b(%a0)
        movea.l #0x7d48c, %a4
        jmp     0x247c
3:      tst.b   0x1f(%a0)
        jeq     4f
        subq.b  #1, 0x1f(%a0)
        rts
4:      jsr     0x10bc
        tst.l   0xc(%a0)
        jpl     5f
        clr.l   0xc(%a0)
        clr.w   0x40(%a0)
5:      move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        jsr     0x24be
        move.b  0x33(%a0), %d0
        jeq     6f
        jmi     7f                      | V3.12: animation end (bit 7) -> standing (CPS Changer 0x239F8; was inverted)
        clr.w   0x32(%a0)
6:      rts
7:      move.l  #0x02000000, 0x28(%a0)
        rts

| ---------------------------------------------------------------- shared
| ---------------------------------------------------------------- Zhang Fei (character 1)
| 0x1BD10 (6): the 8-direction spin throw test (cmpi.b #-1,$C1); URA (0x60196F0): up,down,left,right enough (C1 & 0x55);
| a full turn: the normal butterfly (0x0A, anim 22), else the enhanced one (sub 0x10, anim 25); both $78 = 3
        .globl  c1_cmd
c1_cmd: tst.b   URA
        jbne   1f
        cmpi.b  #-1, 0xc1(%a0)
        rts
1:      move.l  %d0, -(%sp)
        move.b  0xc1(%a0), %d0
        andi.b  #0x55, %d0
        cmpi.b  #0x55, %d0
        movem.l (%sp)+, %d0             | (flags kept)
        jbne   8f
        movem.w %d0/%d5-%d6, -(%sp)
        jsr     0x9552
        movem.w (%sp)+, %d0/%d5-%d6
        cmpi.w  #0x204, 0x28(%a0)
        jbne   8f
        bset    #7, (%a1)
        move.b  #3, 0x78(%a0)
        addq.l  #4, %sp
        cmpi.b  #-1, 0xc1(%a0)
        jbne   2f
        move.w  #0x0a00, 0x2a(%a0)
        movea.l #0x75bf2, %a4
        jmp     0x247c
2:      move.w  #0x1000, 0x2a(%a0)
        movea.l #0x75b94, %a4               | V3.12: the normal butterfly animation (CPS Changer 0x2028C)
        jmp     0x247c
8:      move.l  #0x1bd42, (%sp)
        rts
| 0x1BF36 (6): the running jump attack's animation; URA (0x6019C00): idx 54
        .globl  c1_ja
c1_ja:  movea.l #0x75dea, %a4
        tst.b   URA
        jbeq   1f
        lea     anim_c1j, %a4
1:      rts
| 0x1BFE2 (6): down+jump started; URA (0x6019D8A): A7 cleared
        .globl  c1_dji
c1_dji: move.b  #10, 0x1f(%a0)
        tst.b   URA
        jbeq   1f
        move.b  #3, 0x1f(%a0)               | V3.12: 3 frames (CPS Changer 0x20550; was 10)
        clr.b   0xa7(%a0)
1:      rts
| 0x1BDD8: the charge attack's damage, URA 0x1E0 (CPS Changer 0x20346)
        .globl  c1_dmg
c1_dmg: move.w  #0x230, 0x7a(%a0)
        tst.b   URA
        jbeq    1f
        move.w  #0x1e0, 0x7a(%a0)
1:      rts
| 0x1BFFA (8, jsr 0x24BE / tst.w $32): down+jump going; URA (0x6019DC6): after 10 frames power 0x230
        .globl  c1_djt
c1_djt: tst.b   URA
        jbeq   1f
        tst.b   0x1f(%a0)
        jbeq   1f
        subq.b  #1, 0x1f(%a0)
        jbne   1f
        move.w  #0x230, 0x7a(%a0)
1:      jsr     0x24be
        tst.w   0x32(%a0)
        rts
| 0x1C006 (6): the timer that clears A7 (no deathblow) at the start; URA: never cleared (cancel any time)
        .globl  c1_djc
c1_djc: tst.b   URA
        jbne   2f
        tst.b   0x1f(%a0)
        jbeq   2f
        rts
2:      move.l  #0x1c014, (%sp)
        rts
| 0x1C516 (6): butterfly, the top of the jump; URA (0x601A8C4): A7 cleared (flags as addi.b for the bne after)
        .globl  c1_apx
c1_apx: addi.b  #32, 0x1f(%a0)
        jbne   1f
        tst.b   URA
        jbeq   1f
        clr.b   0xa7(%a0)
1:      rts
| 0x1C59A (6): butterfly landed; URA (0x601A9D8): down,up+A cancels into the deathblow (not on the dead last boss of scene 9)
        .globl  c1_lnd
c1_lnd: tst.b   URA
        jbeq   9f
        tst.b   0xa7(%a0)                   | V3.12: no stage-9 exception (CPS Changer 0x20B18)
        jbpl   9f
        addq.l  #4, %sp
        jmp     0x1bd48
9:      addi.b  #32, 0x1f(%a0)
        rts
| 0x1C1CC (8): the 0x0204 dispatch; URA sub-states 0x10 (enhanced butterfly 0x601B358) and 0x12 (air throw 0x601B7EC)
        .globl  c1_d204
c1_d204: move.b 0x2a(%a0), %d0
        cmpi.b  #0x10, %d0
        jcs     1f
        jne     2f
        bsr     c1_h10
        jra     3f
2:      bsr     c1_t12
3:      move.l  #0x1c1d8, (%sp)
        rts
1:      move.l  %a1, -(%sp)
        lea     0x1c1e0, %a1
        move.w  (%a1,%d0.w), %d1
        movea.l (%sp)+, %a1
        rts
| sub 0x10: a first throw (jump, land, hit 0x200) then the normal butterfly (as 0x1C684 from step 10)
c1_h10: move.b  0x2b(%a0), %d0
        cmpi.b  #0, %d0
        jeq     z1h0
        cmpi.b  #2, %d0
        jeq     z1h2
        cmpi.b  #4, %d0
        jeq     z1h4
        cmpi.b  #6, %d0
        jeq     z1h6
        cmpi.b  #8, %d0
        jeq     z1h8
        cmpi.b  #10, %d0
        jeq     z1h10
        cmpi.b  #12, %d0
        jeq     z1h12
        cmpi.b  #14, %d0
        jeq     z1h14
        cmpi.b  #16, %d0
        jeq     z1h16
        cmpi.b  #18, %d0
        jeq     z1h18
        rts
z1h0:     addi.w  #16, -0x5a(%a5)
        move.w  0x7c(%a0), 0x7e(%a1)
        move.w  #0x800, 0x48(%a0)
        move.w  #-112, 0x4a(%a0)
        move.b  0x16(%a0), %d0
        not.b   %d0
        move.b  %d0, 0x96(%a1)
        move.b  #2, 0x2b(%a0)
        bset    #7, (%a1)
        clr.b   0x1f(%a0)
        move.b  #4, 0x97(%a0)
        movea.l #0x75b94, %a4               | V3.12: the normal butterfly animation (CPS Changer 0x2028C)
        jmp     0x247c
z1h2:     jsr     0x2470
        tst.b   0x33(%a0)
        jbne   9f                      | V3.12: CPS Changer 0x20FF8 (was inverted)
        moveq   #1, %d1
        tst.b   0x16(%a0)
        jbne   1f
        moveq   #-1, %d1
1:      move.w  %d1, 0x40(%a0)
        move.b  #4, 0x2b(%a0)
        jmp     0x5eea
9:      rts
z1h4:     tst.b   0x33(%a0)
        jbpl   1f
        bset    #5, 0x30(%a0)
        clr.w   0x32(%a0)
        jsr     0x5e7a                  | V3.12: CPS Changer jsr 0x5FDA (was 0x5E68)
1:      jsr     0x2470
        move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        jsr     0x10bc
        tst.w   0xc(%a0)
        jbgt   9b
        bset    #7, (%a0)
        move.w  #0x200, %d1
        move.b  0x7d(%a0), %d1
        move.w  #24, %d0
        jsr     0x12ae
        move.w  0x82(%a1), 0x84(%a1)
        moveq   #20, %d4
        move.w  #0x80, %d5
        move.w  #0xc0, %d6
        jsr     0x1bca
        jsr     0x16b4
        move.b  #10, 0x1f(%a0)
        clr.l   0xc(%a0)
        move.w  #22, -0x62(%a5)
        move.b  #6, 0x2b(%a0)
        jmp     0x6082
z1h6:     subq.b  #1, 0x1f(%a0)
        jbne   1f
        move.b  #8, 0x2b(%a0)
1:      rts
z1h8:     bclr    #7, (%a0)
        move.b  #10, 0x2b(%a0)
        movea.l #0x75bf2, %a4
        jsr     0x247c
        not.b   0x16(%a0)
        rts
z1h10:    clr.b   0xbc(%a0)
        move.l  #0x1c6da, 0x64(%a0)
        move.b  #3, 0xb8(%a0)
        move.w  8(%a0), 8(%a1)
        move.w  0x7c(%a0), 0x7e(%a1)
        move.b  0x16(%a0), 0x96(%a1)
        move.b  #12, 0x2b(%a0)
        move.w  #0xa00, 0x48(%a0)
        move.w  #-112, 0x4a(%a0)
        move.b  #4, 0x97(%a0)
        jmp     0x5ede
z1h12:    jsr     0x2470
        tst.b   0x33(%a0)
        jbeq   1f
        clr.b   0xc0(%a0)
        clr.b   0x1f(%a0)
        move.b  #14, 0x2b(%a0)
        move.w  #-2, 0x40(%a0)
        tst.b   0x16(%a0)
        jbeq   1f
        move.w  #2, 0x40(%a0)
1:      rts
z1h14:    move.b  0x16(%a0), 0x96(%a1)
        jsr     0x24be
        move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        tst.b   0xc0(%a0)
        jbne   2f
        tst.w   0x48(%a0)
        jbgt   2f
        addi.b  #32, 0x1f(%a0)
        jbne   9f
        st      0xc0(%a0)
2:      jsr     0x10bc
        tst.w   0xc(%a0)
        jbgt   9f
        bset    #7, (%a0)
        move.w  #0x800, %d1
        move.b  0x7d(%a0), %d1
        move.w  #24, %d0
        jsr     0x12ae
        move.w  0x82(%a1), 0x84(%a1)
        moveq   #27, %d4
        move.w  #0xa0, %d5
        move.w  #0xe0, %d6
        jsr     0x1bca
        jsr     0x16b4
        clr.l   0xc(%a0)
        clr.b   0x1f(%a0)
        move.w  #22, -0x62(%a5)
        move.b  #16, 0x2b(%a0)
        movea.l #0x75b7c, %a4
        jsr     0x247c
        jmp     0x6082
9:      rts
z1h16:    addi.b  #32, 0x1f(%a0)
        jbne   9b
        move.w  #0x38e, 0x48(%a0)
        move.w  #-56, 0x4a(%a0)
        move.b  #18, 0x2b(%a0)
        jmp     0x2470
z1h18:    moveq   #1, %d1
        tst.b   0x16(%a0)
        jbne   1f
        moveq   #-1, %d1
1:      move.w  %d1, 0x40(%a0)
        bclr    #7, (%a0)
        addi.w  #32, -0x5a(%a5)
        move.l  #0x02000c06, 0x28(%a0)
        rts
| sub 0x12: Zhang's own air throw (0x601B7EC); after a spin input (C1 & 0x55) the strong version (anim 23, hit 0x27)
c1_t12: move.b  0x2b(%a0), %d0
        cmpi.b  #0, %d0
        jeq     z1t0
        cmpi.b  #2, %d0
        jeq     z1t2
        cmpi.b  #4, %d0
        jeq     z1t4
        cmpi.b  #6, %d0
        jeq     z1t6
        cmpi.b  #8, %d0
        jeq     z1t8
        cmpi.b  #10, %d0
        jeq     z1t10
9:      rts
z1t0:     addi.w  #16, -0x5a(%a5)
        clr.b   0xa4(%a0)
        move.w  0x7c(%a0), 0x7e(%a1)
        move.b  0x16(%a0), 0x96(%a1)
        clr.w   0x48(%a0)
        move.w  #-168, 0x4a(%a0)
        move.b  #10, 0x1f(%a0)
        addi.w  #10, 0xc(%a0)
        clr.b   0xc0(%a0)
        move.b  #4, 0x97(%a0)
        move.b  #2, 0x2b(%a0)
        bset    #7, (%a1)
        movea.l #0x75b7c, %a4
        move.b  0xc1(%a0), %d0
        andi.b  #0x55, %d0
        cmpi.b  #0x55, %d0
        jbne   1f
        movea.l #0x75c38, %a4
        st      0xc0(%a0)
1:      jmp     0x247c
z1t2:     tst.b   0xc0(%a0)
        jbeq   1f
        jsr     0x2470
1:      subq.b  #1, 0x1f(%a0)
        jbne   9b
        move.b  #4, 0x2b(%a0)
        moveq   #-1, %d1
        tst.b   0x16(%a0)
        jbne   2f
        moveq   #1, %d1
2:      move.w  %d1, 0x40(%a0)
        jmp     0x5eea
z1t4:     clr.b   0xa7(%a0)
        move.b  #6, 0x2b(%a0)
z1t6:     move.w  0x40(%a0), %d1
        add.w   %d1, 4(%a0)
        jsr     0x10bc
        tst.w   0xc(%a0)
        jbgt   9b
        clr.l   0xc(%a0)
        clr.b   0x1f(%a0)
        bset    #7, (%a0)
        cmpi.b  #6, 0x2b(%a0)
        jbeq   5f
        move.l  #0x02000c04, 0x28(%a0)
        movea.l #0x75dce, %a4
        jmp     0x247c
5:      move.l  %a1, -(%sp)
        move.w  #0x200, %d1
        move.b  0x7d(%a0), %d1
        move.w  #24, %d0
        jsr     0x12ae
        movea.l (%sp), %a1
        move.w  0x82(%a1), 0x84(%a1)
        moveq   #24, %d4
        move.w  #0x80, %d5
        move.w  #0xc0, %d6
        tst.b   0xc0(%a0)
        jbeq   6f
        moveq   #27, %d4
        move.w  #0xa0, %d5
        move.w  #0xe0, %d6
6:      jsr     0x1bca
        movea.l (%sp), %a1
        jsr     0x16b4
        move.w  0x7c(%a0), %d0
        jsr     0xf76
        movea.l (%sp)+, %a1
        clr.w   (%a4)+
        move.w  0x82(%a1), (%a4)+
        move.w  0x84(%a1), (%a4)+
        move.w  0x5e(%a1), (%a4)+
        move.w  0x80(%a1), (%a4)+
        move.w  #0x38e, 0x48(%a0)
        move.w  #-56, 0x4a(%a0)
        move.b  #8, 0x1f(%a0)
        tst.b   0xc0(%a0)
        jbeq   7f
        move.b  #20, 0x1f(%a0)
7:      move.w  #22, -0x62(%a5)
        move.b  #8, 0x2b(%a0)
        jmp     0x6082
z1t8:     subq.b  #1, 0x1f(%a0)
        jbne   1f
        move.b  #10, 0x2b(%a0)
        jsr     0x2470
        move.w  #0x200, 0x32(%a0)
        rts
1:      tst.b   0xc0(%a0)
        jbeq   2f
        jsr     0x2470
        jmp     0x2470
2:      tst.b   0xa7(%a0)
        jbpl   3f
        jmp     0x1bd48
3:      rts
z1t10:    moveq   #1, %d1
        tst.b   0x16(%a0)
        jbne   1f
        moveq   #-1, %d1
1:      move.w  %d1, 0x40(%a0)
        bclr    #7, (%a0)
        move.l  #0x02000c06, 0x28(%a0)
        rts

| ---------------------------------------------------------------- attack table (V3.1)
| The Saturn appended 5 entries to the hit table 0x6DB44 ($7A = 0xC10..0xC50, the double deathblows); in the arcade the
| table ends at 0xC10 (0x6E754 is another table), so these $7A read garbage there (a hit could set a wild animation).
| 0x7FFA / 0x8AD4 (10: movea.l #0x6DB44,A3 / adda.w $7A,A3) and 0x896A (10: the same with 0x6DB4A)
        .globl  atk_a, atk_b, atk_c
atk_c:
atk_a:  cmpi.w  #0xc10, 0x7a(%a0)
        jcc     1f
        movea.l #0x6db44, %a3
        adda.w  0x7a(%a0), %a3
        rts
1:      lea     ura_atk-0xc10, %a3
        adda.w  0x7a(%a0), %a3
        rts
atk_b:  cmpi.w  #0xc10, 0x7a(%a0)
        jcc     1f
        movea.l #0x6db4a, %a3
        adda.w  0x7a(%a0), %a3
        rts
1:      lea     ura_atk+6-0xc10, %a3
        adda.w  0x7a(%a0), %a3
        rts

| 0x114FE (8: movea.l (A1,D0.w),A1 / move.w (A1)+,-$1CCE(A5)): attract demo d (D0 = 4d) from the table 0x1154A;
| with the URA option the Saturn's URA recordings (AREAnS.DAT, converted: 0x1F0000 + 0x900 d) instead
        .globl  dmo
dmo:    movea.l (%a1,%d0.w), %a1
        tst.b   URA+1
        jbeq   1f
        cmpa.l  #0x900000, %a1          | (not the debug recordings in graphics RAM)
        jbcc   1f
        move.l  %d0, -(%sp)
        andi.l  #0xfc, %d0
        mulu.w  #0x240, %d0
        addi.l  #0x1f0000, %d0
        movea.l %d0, %a1
        move.l  (%sp)+, %d0
1:      move.w  (%a1)+, -0x1cce(%a5)
        rts

| ported: Z set when URA is on and A0 is a player (all characters' URA moves ported since V3.0)
ported: tst.b   URA
        jbeq   9f
        cmpa.l  #0xFFBE1C, %a0
        jbeq   1f
        cmpa.l  #0xFFBEFC, %a0
        jbeq   1f
        cmpa.l  #0xFFBFDC, %a0
        jbne   9f
1:      cmpa.l  %a0, %a0                | all five characters ported (V3.0: Zhang Fei)
8:      rts
9:      cmpa.l  #0, %a0                 | (Z clear, no register changed)
        rts
| 0x9C48 (6 -> 0x9C4E): grab test, air throw condition; URA (0x6018E4C): the thrower in the air (height > 15)
        .globl  at_c
at_c:   bsr     ported
        jbne   1f
        cmpi.w  #0x10, 0xc(%a0)
        rts
1:      cmpi.w  #0x20, 0xc(%a1)
        rts
| 0x9C5C (8 -> 0x9C64): the air throw state; URA: sub-state 0x12
        .globl  at_s
at_s:   move.l  #0x02040400, 0x28(%a0)
        bsr     ported
        jbne   1f
        move.b  #0x12, 0x2a(%a0)
1:      rts
| 0x17BE (8 -> 0x17C6): stun build-up; URA (0x60803F4): its base value halved
        .globl  stun
stun:   move.b  (%a4)+, %d0
        move.b  (%a4)+, %d2
        tst.b   URA
        jbeq   1f
        lsr.b   #1, %d2
1:      tst.b   0x60(%a1)
        rts

        .section .udata,"a"
        .even
| blue flame: the Saturn's table 0x060B3800 (red and blue swapped)
flame_b:
        .word   0x0008, 0x0024, 0x0040, 0x0024
        .word   0x08f,0x06f,0x05e,0x04e,0x03e,0x03d,0x02d,0x01c,0x00c,0x00b,0x00a,0x009,0x008,0x007
        .word   0x09f,0x08f,0x07f,0x06f,0x05e,0x04e,0x03e,0x02d,0x01d,0x00d,0x00c,0x00b,0x00a,0x009
        .word   0x0af,0x09f,0x08f,0x07f,0x06e,0x05e,0x04e,0x03e,0x02e,0x01e,0x00d,0x00c,0x00b,0x00a
| the Saturn hit table entries 0xC10-0xC50 (0x0609D110 + $7A)
ura_atk:
        .word   0x00e0, 0x0100, 0x0008, 0x23c0, 0x002b, 0x0300, 0x0010, 0x0500   | $7A = 0xC10
        .word   0x00e0, 0x0100, 0x0008, 0x23c0, 0x002b, 0x0300, 0x0010, 0x0500   | $7A = 0xC20
        .word   0x00e0, 0x0100, 0x0008, 0x23c0, 0x002b, 0x0300, 0x0010, 0x0500   | $7A = 0xC30
        .word   0x00a0, 0x00c0, 0x0004, 0x0302, 0x000b, 0x0200, 0x0010, 0x0500   | $7A = 0xC40
        .word   0x00e0, 0x0100, 0x0008, 0x0380, 0x000b, 0x0300, 0x0010, 0x0500   | $7A = 0xC50
        .include "anims.inc"
