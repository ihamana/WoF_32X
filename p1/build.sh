#!/bin/bash
# WoF 32xM P1 build.  env: GEN (translated code dir), OUT
set -e
cd "$(dirname "$0")"; T=$PWD; B=$T/build; G=${GEN:-$T/../gen/split_p1}
ROMDIR=${ROMDIR:-$T/../work/rom}          # rom.py output (prg.bin, gfx.bin)
mkdir -p $B/split
SHC="-m2 -mb -fomit-frame-pointer -ffreestanding -nostdlib -w -I$T/gen -I$T/sh2 $SHDEFS"
sh-elf-as --big --isa=sh2 -o $B/crt0.o sh2/crt0.s
sh-elf-as --big --isa=sh2 -o $B/sys.o sh2/sys.s
sh-elf-gcc $SHC $RFLAGS -O2 -c -o $B/main.o sh2/main.c
python3 - data/use/brk12.txt > $B/brk12.h <<'PY'   # V3.24: stage 8 breakable scroll3 cells (data/use/brk12.txt)
import sys
c = [tuple(map(int, l.split())) for l in open(sys.argv[1]) if l.strip()]
assert len(c) <= 32 and all(0 <= x < 256 and 0 <= y < 64 for x, y in c)
print('#define NBRK12 %d' % len(c))
print('static const u8 brk12[%d][2] __attribute__((section(".romcode3d"))) = { %s };' % (max(1, len(c)), ', '.join('{ %d, %d }' % xy for xy in c) or '{ 0, 0 }'))
PY
sh-elf-gcc $SHC -I$B $RFLAGS -O2 -c -o $B/render.o sh2/render.c
sh-elf-gcc $SHC $RFLAGS -Os -c -o $B/ui.o sh2/ui.c
python3 tools/patch_p1.py $G
python3 tools/ura/mkura.py gen $G     # V2.7: Saturn URA mode hooks -> $G/ura.c
[ -n "$NOPERF" ] || python3 tools/perf_p1.py $G
sh-elf-gcc $SHC -O2 -c -o $B/nat.o sh2/nat.c
ls $G/*.c | xargs -P4 -I{} sh -c 'f={}; b=$(basename $f .c); o='$B'/split/$b.o; O="-Os -DCOLD"; case $b in hot|run) O=-O2;; esac; [ -f $o -a $o -nt $f ] || sh-elf-gcc '"$SHC"' $O -c -o $o $f'
# cold code: banks 3-4 (1 MB) + the rest of bank 0 (0x21000-0x7FFFF): biggest objects first into bank 0
R2=$(python3 - $B/split <<'PY'
import sys, subprocess, glob, os
cap = 0x5F000 - 0x400; used = 0; pick = []
objs = [o for o in glob.glob(sys.argv[1] + '/p*.o')]
sz = {}
for o in objs:
    out = subprocess.run(['sh-elf-size', '-A', o], capture_output=True, text=True).stdout
    sz[o] = sum(int(l.split()[1]) for l in out.splitlines() if l.startswith(('.text', '.rodata')))
for o in sorted(objs, key=lambda o: -sz[o]):
    if used + sz[o] + 16 <= cap: pick.append(o); used += sz[o] + 16
print(' '.join('*%s(.text .text.* .rodata .rodata.*)' % os.path.basename(o) for o in pick))
PY
)
sed "s|@ROM2@|$R2|" sh2/sh2.ld.in > $B/sh2.ld
sh-elf-gcc -m2 -mb -nostdlib -T $B/sh2.ld -o $B/sh2.elf $B/crt0.o $B/sys.o $B/main.o $B/render.o $B/ui.o $B/nat.o $B/split/*.o -lgcc -Wl,-Map=$B/sh2.map
sh-elf-objcopy -O binary -j .vectors -j .text -j .rodata -j .data $B/sh2.elf $B/sh2.bin
sh-elf-objcopy -O binary -j .hot $B/sh2.elf $B/hot.bin
sh-elf-objcopy -O binary -j .romcode3 $B/sh2.elf $B/rc3.bin   # V3.11: bank 0 + 0x1E000
sh-elf-objcopy -O binary -j .rom $B/sh2.elf $B/rom.bin
sh-elf-objcopy -O binary -j .rom2 $B/sh2.elf $B/rom2.bin
sh-elf-objcopy -O binary -j .uratext $B/sh2.elf $B/ura.bin   # V2.8: URA hooks, in every character bank
sh-elf-objcopy -O binary -j .rom5 $B/sh2.elf $B/rom5.bin   # V3.7: character banks + 0x71800 (V3.11)
sh-elf-objcopy -O binary -j .x3 $B/sh2.elf $B/x3.bin   # V3.13: image 19 + 0xF0000
sh-elf-objcopy -O binary -j .x316 $B/sh2.elf $B/x316.bin   # V3.16: character banks + 0x70D00
SH2_SIZE=$(stat -c %s $B/sh2.bin)
sym() { sh-elf-nm $B/sh2.elf | awk -v s=$1 '$3==s{print "0x"$1}'; }
cat > $B/sh2syms.inc <<EOT
        .equ SH2_ROM_OFS, 0x8000
        .equ SH2_SIZE, $(( (SH2_SIZE+3)/4*4 ))
        .equ SH2_MSTART, $(sym _master_start)
        .equ SH2_SSTART, $(sym _slave_start)
        .equ SH2_MVBR, $(sym _master_vbr)
        .equ SH2_SVBR, $(sym _slave_vbr)
EOT
echo "SH2 lo $SH2_SIZE bytes (bss end $(sym __bss_end)), hot $(stat -c %s $B/hot.bin), cold $(stat -c %s $B/rom.bin)"
[ -f $B/ssf.img19 ] || python3 tools/mkgfx_ssf.py $ROMDIR/gfx.bin ${USAGE:-data/use} $B/ssf
cd/build.sh >/dev/null
m68k-elf-as -m68000 --register-prefix-optional -I md -I $B -I cd/out -o $B/boot.o md/boot.s
m68k-elf-gcc -m68000 -Os -fomit-frame-pointer -ffreestanding -nostdlib -fno-builtin -w -c -o $B/bg.o md/bg.c
m68k-elf-gcc -m68000 -Os -fomit-frame-pointer -ffreestanding -nostdlib -fno-builtin -w -I data $MDFLAGS -c -o $B/snd.o md/snd.c
m68k-elf-ld -T md/md.ld -o $B/md.elf $B/boot.o $B/bg.o $B/snd.o $(m68k-elf-gcc -m68000 -print-libgcc-file-name)
m68k-elf-objcopy -O binary $B/md.elf $B/md.bin
PRGF=$ROMDIR/prg.bin
if [ -z "$NOZH" ]; then python3 tools/zh/mkzh.py $PRGF $B > $B/zh.log; PRGF=$B/prg_zh.bin; else rm -f $B/zh.s1 $B/zh8.d; fi
python3 tools/ura/mkura.py prg $PRGF $B/prg_ura.bin $B/prg_ura2.bin; PRGF=$B/prg_ura.bin   # V2.7 (prg_ura2.bin: + hook code, for wofref)
python3 tools/mkrom.py $B $PRGF ${BGDIR:-data/bg} ${OUT:-$B/wof32xm.32x}
