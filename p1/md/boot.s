| Dynasty Wars 32xM - Mega Drive side (P1): boot, pad -> COMM0 every vblank.
| The game itself runs on the 32X master SH-2; backgrounds (MD planes) come later.
        .include "sh2syms.inc"
        .section .header,"ax"
        .long   0x01000000
        .rept 63
        .long   0x000003F0
        .endr
        .org    0x100
        .ascii  "SEGA SSF        "
        .ascii  "(C)SEGA 2026.NOV"
        .ascii  "TENCHI WO KURAU II 32XM V3.24                   "
        .ascii  "WARRIORS OF FATE 32XM V3.24                     "
        .ascii  "GM WOF32XM-01 "
        .word   0x0000
        .ascii  "J6              "
        .long   0x00000000,0x003FFFFF
        .long   0x00FF0000,0x00FFFFFF
        .ascii  "            "
        .ascii  "            "
        .ascii  "                                        "
        .ascii  "JUE             "
        .org    0x200
        .macro  jump address
        .word   0x4EF9
        .long   \address
        .endm
        jump    0x880800                | 1 reset
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_vblank               | 30 level 6 (VBlank)
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        jump    md_rte
        .org    0x3C0
        .ascii  "WOF32XM         "
        .long   0x00000000
        .long   SH2_ROM_OFS
        .long   0x00001000
        .long   SH2_SIZE
        .long   SH2_MSTART
        .long   SH2_SSTART
        .long   SH2_MVBR
        .long   SH2_SVBR
        .include "icd_block.inc"

        .section .text,"ax"
        .global _start
_start:
        move.w  #0x2700,sr
        lea     0x00FFFE00,sp
        lea     0xC00004,a0
        move.w  #0x8004,(a0)
        move.w  #0x8134,(a0)
        move.w  #0x8C81,(a0)
        move.w  #0x8F02,(a0)
        lea     0xC00000,a1
        move.l  #0xC0000000,(a0)        | CRAM: all black
        moveq   #31,d0
2:      clr.l   (a1)
        dbra    d0,2b
        move.b  #0x40,0xA10009          | pad 1 TH output
        move.b  #0x40,0xA10003
4:      cmp.l   #0x4D5F4F4B,0xA15120    | 'M_OK'
        bne.s   4b
5:      cmp.l   #0x535F4F4B,0xA15124    | 'S_OK'
        bne.s   5b
        lea     bank_sw(pc),a1          | the bank switch runs from RAM (RV=1 takes the cartridge away)
        lea     0xFF0000,a2
        move.w  #(bank_sw_end-bank_sw)/2-1,d0
7:      move.w  (a1)+,(a2)+
        dbra    d0,7b
        jsr     0xFF0000+(bank_id-bank_sw)  | V3.11: banks 5, 6, 7 in slots 5-7 (after a reset too): the master copies
                                        | its hot code from the boot bank (slot 5) once COMM0 is cleared
        move.w  #0x0000,0xA15120        | inputs: nothing pressed
        clr.w   0xA15124
        move.w  #0x8174,(a0)            | display on, VINT on
        clr.w   0xA1512C
        move.w  #0x2000,sr
        clr.w   0xA15122
        clr.w   0xA15126
        jsr     md_main                 | md/bg.c (never returns)
6:      bra.s   6b

| C: bank_switch(arg): arg = image k | slot-5 bank m << 8   (V3.11, tools/mkrom.py)
|   slot 5: k 13/14 (menus): 16/17; otherwise character bank 6+m (m 0-9)
|   slots 6, 7: banks 18+2k, 19+2k
        .global bank_switch
bank_switch:
        movem.l d1-d3,-(sp)
        move.l  16(sp),d0
        move.w  d0,d1
        lsr.w   #8,d1
        andi.w  #15,d1
        addq.w  #6,d1                   | 6+m
        andi.w  #0x7F,d0
        move.w  d0,d2
        add.w   d2,d2
        add.w   #18,d2                  | 18+2k
        cmp.w   #15+6,d1                | V3.16: m = 15: bank 58 (the ending's pictures: scroll1 parts B + M, rom5, URA; tools/mkrom.py END5)
        bne.s   2f
        moveq   #58,d1
        bra.s   1f
2:      cmp.w   #13,d0                  | (image 19 in the Cao Cao fight: the players' character bank)
        blt.s   1f
        cmp.w   #15,d0
        bge.s   1f
        move.w  d0,d1
        addq.w  #3,d1                   | 16+(k-13)
1:      move.w  d2,d3
        addq.w  #1,d3
        jsr     0xFF0000
        movem.l (sp)+,d1-d3
        rts

| SSF bank switch (copied to 0xFF0000): stop both SH-2 (CMD interrupt, they wait in SDRAM), RV=1, write the
| slot registers, RV=0, let them go.  d1, d2, d3 = banks for slots 5, 6, 7
bank_sw:
        move    #0x2700,sr
        move.w  #3,0xA15102             | CMD interrupt to master and slave
1:      cmp.w   #0xA55A,0xA15128
        bne.s   1b
2:      cmp.w   #0xA55A,0xA1512A
        bne.s   2b
        bset    #0,0xA15107             | RV = 1
        move.b  d1,0xA130FB
        move.b  d2,0xA130FD
        move.b  d3,0xA130FF
        bclr    #0,0xA15107             | RV = 0
        move.b  #2,0xA15105             | rewrite the 1 MB window (PicoDrive maps the new SSF banks into
        move.b  #3,0xA15105             | 0x900000 only when this register is written)
        move.w  #0,0xA15102
        move.w  #0xFFFE,0xA15128
        move.w  #0xFFFE,0xA1512A
3:      cmp.w   #0xFFFE,0xA15128
        beq.s   3b
4:      cmp.w   #0xFFFE,0xA1512A
        beq.s   4b
        move    #0x2000,sr
        rts
| V3.11: power on / reset: slots 5-7 = banks 5-7 (the SH-2 wait in SDRAM for COMM0)
bank_id:
        bset    #0,0xA15107
        move.b  #5,0xA130FB
        move.b  #6,0xA130FD
        move.b  #7,0xA130FF
        bclr    #0,0xA15107
        move.b  #2,0xA15105
        move.b  #3,0xA15105
        rts
bank_sw_end:

| VBlank: pad 1 -> COMM0, raw bits (1 = pressed): 0 U 1 D 2 L 3 R 4 A 5 B 6 C 7 START 8 X 9 Y 10 Z 11 MODE, 15 = 6-button pad
md_vblank:
        movem.l d0-d4/a0,-(sp)
        tst.w   0xC00004
        lea     0xA10003,a0
        move.b  #0x40,(a0)
        nop
        nop
        move.b  (a0),d0                 | ?1CBRLDU
        move.b  #0x00,(a0)
        nop
        nop
        move.b  (a0),d1                 | ?0SA00DU
        moveq   #0,d4
        move.b  #0x40,(a0)
        nop
        nop
        move.b  #0x00,(a0)
        nop
        nop
        move.b  #0x40,(a0)
        nop
        nop
        move.b  #0x00,(a0)
        nop
        nop
        move.b  (a0),d3                 | ?0SA0000 on a 6-button pad
        move.b  #0x40,(a0)
        nop
        nop
        andi.b  #0x0F,d3
        bne.s   9f
        move.b  (a0),d4                 | ?1CBMXYZ
        not.b   d4
        andi.w  #0x0F,d4
        bset    #4,d4                   | (6-button)
9:      move.b  #0x00,(a0)
        nop
        nop
        move.b  #0x40,(a0)
        not.b   d0
        not.b   d1
        moveq   #0,d3
        move.b  d0,d3
        andi.w  #0x0F,d3
        btst    #4,d1
        beq.s   11f
        bset    #4,d3                   | A
11:     btst    #4,d0
        beq.s   12f
        bset    #5,d3                   | B
12:     btst    #5,d0
        beq.s   13f
        bset    #6,d3                   | C
13:     btst    #5,d1
        beq.s   14f
        bset    #7,d3                   | START
14:     btst    #0,d4
        beq.s   16f
        bset    #10,d3                  | Z
16:     btst    #1,d4
        beq.s   17f
        bset    #9,d3                   | Y
17:     btst    #2,d4
        beq.s   18f
        bset    #8,d3                   | X
18:     btst    #3,d4
        beq.s   19f
        bset    #11,d3                  | MODE
19:     btst    #4,d4
        beq.s   20f
        bset    #15,d3
20:     tst.b   tp1                     | V3.11: Team Player on port 1: pads_ext writes COMM0
        bne.s   21f
        move.w  d3,0xA15120
21:
        movem.l d0-d1/a0-a1,-(sp)       | V3.9: players 2, 3 (port 2) -> COMM10 (md/bg.c)
        jsr     pads_ext
        movem.l (sp)+,d0-d1/a0-a1
        movem.l (sp)+,d0-d4/a0
md_rte: rte

| Mega-CD sub-CPU program (cd/), copied to PRG-RAM by snd_start (md/snd.c)
        .text
        .balign 2
        .global sub_bin, sub_bin_end
sub_bin:
        .incbin "sub.bin"
        .balign 2
sub_bin_end:
