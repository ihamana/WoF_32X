#!/bin/bash
# Warriors of Fate 32xM: everything from the MAME ROM set.  usage: build_all.sh wof.zip [OUTDIR]
# Layout: this repository at /wof (or anywhere: R is the repository root), work files in $R/work, cross toolchains
# (sh-elf-*, m68k-elf-*: binutils 2.42 + gcc 13.5.0) in PATH (the Docker image sets all of this up).
set -e -o pipefail
python3 -c "import numpy, scipy, PIL, openpyxl" || { echo "missing Python packages: pip install numpy scipy pillow openpyxl (see Dockerfile)"; exit 1; }
for t in sh-elf-gcc m68k-elf-gcc gcc; do command -v $t >/dev/null || { echo "missing $t (see docker/toolchain.sh)"; exit 1; }; done
ZIP=$(readlink -f "$1"); R=$(cd "$(dirname "$0")/.." && pwd); OUTD=$(readlink -f "${2:-$R/out}")
[ -f "$ZIP" ] || { echo "usage: $0 wof.zip [outdir]"; exit 1; }
P1=$R/p1; W=$R/work; J=${JOBS:-$(nproc)}
mkdir -p $W $OUTD
export ROMDIR=$W/rom
step() { echo; echo "=== $*"; }

step "1/8 ROM images"
python3 $R/scripts/rom.py "$ZIP" $ROMDIR

step "2/8 host tools (68000 disassembler, sound renderers, Kabuki decryption)"
gcc -O2 -shared -fPIC -w -I$R/third_party/musashi -o $R/x68/libdasm.so $R/x68/dasmlib.c $R/third_party/musashi/m68kdasm.c
mkdir -p $W/snd
gcc -O2 -w -I$R/third_party/z80 -o $W/snd/qsref $R/snd/qsref.c $R/third_party/z80/z80.c -lm
gcc -O2 -w -I$R/third_party/z80 -I$R/third_party/qsound -o $W/snd/qsref2 $R/snd/qsref2.c $R/third_party/z80/z80.c $R/third_party/qsound/qs_ctr.c -lm
( cd $W/snd && python3 $R/snd/kabuki.py $ROMDIR/tk2_qa.5k > /dev/null )

step "3/8 68000 program -> C (static recompiler)"
G=$W/gen; rm -rf $G; mkdir -p $G
M=$R/meta/xlat
echo '{"code": {}, "indirect": [], "wtab": [], "ptabs": []}' > $W/code0.json
( cd $R && EXECPCS=$M/exec_pcs.txt EXTRASEEDS=$M/extra_seeds_split.txt REGIONS=$M/regions.txt HOTSET=$M/hotset.txt \
  HASHW=$M/disp_wof.txt DISPW=$M/disp_wof.txt NESTW=$M/hot_wof.txt NESTMIN=20000 SPLIT=1 NFILE=16 \
  python3 x68/x68w.py $W/code0.json $ROMDIR/prg.bin $G 2>&1 | tail -1 )
( cd $R && EXECPCS=$M/exec_pcs.txt EXTRASEEDS=$M/extra_seeds_full.txt \
  python3 x68/x68w.py $W/code0.json $ROMDIR/prg.bin $W/prog.c 2>&1 | tail -1 )
PROG=$W/prog.c python3 $R/x68/mkextra.py $G $G/p16.c 2>&1 | tail -1           # paths found after the first translation
PROG=$W/prog.c python3 $R/x68/jtadd.py $G $M/jt_targets.txt 2>&1 | tail -1     # jump-table targets
cat $M/extra_seeds_full.txt $M/extra_seeds_v37.txt > $W/seeds37.txt                 # V3.7: more jump-table / pointer targets
( cd $R && EXECPCS=$M/exec_pcs.txt EXTRASEEDS=$W/seeds37.txt python3 x68/x68w.py $W/code0.json $ROMDIR/prg.bin $W/prog37.c 2>&1 | tail -1 )
PROG=$W/prog37.c python3 $R/x68/jtadd37.py $G $M/jt_targets37.txt 2>&1 | tail -1  # -> gen x37.c (character banks)
cat $W/seeds37.txt $M/extra_seeds_v313.txt > $W/seeds313.txt                        # V3.13: the end of stage 8 + the ending
( cd $R && EXECPCS=$M/exec_pcs.txt EXTRASEEDS=$W/seeds313.txt python3 x68/x68w.py $W/code0.json $ROMDIR/prg.bin $W/prog313.c 2>&1 | tail -1 )
PROG=$W/prog313.c python3 $R/x68/jtadd313.py $G $M/extra_seeds_v313.txt 2>&1 | tail -1   # -> gen x313.c (image 19)
cat $W/seeds313.txt $M/extra_seeds_v316.txt > $W/seeds316.txt                        # V3.16: 3 players at the stage start
( cd $R && EXECPCS=$M/exec_pcs.txt EXTRASEEDS=$W/seeds316.txt python3 x68/x68w.py $W/code0.json $ROMDIR/prg.bin $W/prog316.c 2>&1 | tail -1 )
PROG=$W/prog316.c python3 $R/x68/jtadd316.py $G $M/extra_seeds_v316.txt 2>&1 | tail -1   # -> gen x316.c (character banks)

step "4/8 stage backgrounds (MD tiles rebuilt from the arcade graphics)"
rm -rf $P1/data/bg $P1/data/use $P1/data/zh $P1/data/font; mkdir -p $P1/data/zh $P1/data/font
python3 $R/scripts/pixrec.py unpack $ROMDIR/gfx.bin $R/meta/bg $P1/data/bg
ls $P1/data/bg | wc -l | sed 's/$/ background files/'
cp -r $R/meta/use $P1/data/use

step "5/8 Chinese text (translation sheets + fonts; glyphs drawn by p1/tools/zh/mkzh.py in step 8)"
cp $R/meta/zh/*.xlsx $P1/data/zh/; cp $R/fonts/fusion-pixel-8px-monospaced-zh_tw.bdf $P1/data/font/
FONT=${SHS_FONT:-/opt/fonts/SourceHanSerifTC-VF.otf}
[ -f "$FONT" ] || { echo "missing $FONT (Source Han Serif TC, variable OTF, release 2.003R)"; exit 1; }
ln -sf "$FONT" $P1/data/font/SourceHanSerifTC-VF.otf

step "6/8 sound effects (rendered from the arcade sound program) and the CD data track"
mkdir -p $W/sfx
codes=$(python3 -c "
rom=open('$ROMDIR/tk2_qa.5k','rb').read(); b=rom[0x8000:]; n=b[0]<<8|b[1]
print(' '.join('%03x'%i for i in range(n) if (b[6+i*4] or b[7+i*4] or b[8+i*4]) and not 0x60<=i<=0x87))")
sfx() { c=$1; [ -f $W/sfx/c$c.wav ] || ( cd $W/snd && ./qsref $W/sfx/c$c.wav 10 "$(printf '%02x %02x' $((0x$c >> 8)) $((0x$c & 255))) ff 00 00 ff 00 10 00 00 00 00 00 ff ff@0.5" 2>/dev/null ); }
export -f sfx; export W
printf "%s\n" $codes | xargs -P$J -I{} bash -c 'sfx {}'
( cd $W/snd && SFXIN=$W/sfx python3 $R/snd/mksfx.py | tail -1 && SNDDIR=$W/snd python3 $R/snd/mkiso.py $W/snd/wof.iso | tail -1 )

step "7/8 CD music (40 tracks rendered from the arcade sound board, loops found in the audio)"
mkdir -p $W/mus $W/trk
QSREF2=$W/snd/qsref2 Z80DIR=$W/snd RENDER=$W/mus python3 $R/snd/arcwav.py render
QSREF2=$W/snd/qsref2 Z80DIR=$W/snd RENDER=$W/mus WAVOUT=$W/trk MUSTAB=$P1/data/mus_tab.h python3 $R/snd/arcwav.py build | grep -c 'T[0-9]' | sed 's/$/ CD tracks/'

step "8/8 cartridge"
rm -rf $P1/build; mkdir -p $P1/build
GEN=$G OUT=$W/wof32xm.32x $P1/build.sh 2>&1 | grep -v "warning: .*RWX" | tail -3

N=WoF_32xM
cp $W/wof32xm.32x $OUTD/$N.32x; cp $W/snd/wof.iso $OUTD/$N.iso
{ printf 'FILE "%s.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n' $N
  for t in $(seq 2 41); do f=$(printf 'WOFA Track %02d.wav' $t); cp "$W/trk/$f" "$OUTD/$f"
    printf 'FILE "%s" WAVE\n  TRACK %02d AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:00:00\n' "$f" $t; done; } > $OUTD/$N.cue
( cd $OUTD && sha1sum $N.32x $N.iso )
echo; echo "done: $OUTD/$N.32x (32X cartridge) + $N.cue / .iso / WOFA Track *.wav (Mega-CD disc)"
