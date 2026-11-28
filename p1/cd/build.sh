#!/bin/bash
# Mega-CD sub-CPU program (Mode 1): CD music (MSU-MD style, loops) + the arcade effects on the RF5C164
set -e
cd "$(dirname "$0")"
T=m68k-elf-
CF="$SUBFLAGS -m68000 -Os -fomit-frame-pointer -ffreestanding -nostdlib -Wall -Wno-unused-function -std=gnu99"
mkdir -p out
${T}gcc $CF -c sub_asm.s -o out/sub_asm.o
${T}gcc $CF -c pcm_asm.s -o out/pcm_asm.o
for f in sub pcm cdread bram; do ${T}gcc $CF -c $f.c -o out/$f.o; done
${T}gcc $CF -T sub.ld -o out/sub.elf out/sub_asm.o out/sub.o out/pcm.o out/cdread.o out/bram.o out/pcm_asm.o $(${T}gcc -m68000 -print-libgcc-file-name)
${T}objcopy -O binary out/sub.elf out/sub.bin
ls -la out/sub.bin
