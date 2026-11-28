qs_ctr.c: the Capcom DL-1425 QSound emulation by superctr (Ian Karlsson), with thanks to Valley Bell,
from libvgm (github.com/ValleyBell/libvgm, emu/cores/qsound_ctr.c; the same core is MAME's qsound_hle, BSD-3-Clause).
Changes: the libvgm device glue removed (qs_stub.h), small wrappers at the end for snd/qsref2.c.
Used by snd/qsref2.c, the arcade music renderer (scripts/build_all.sh step 7).
