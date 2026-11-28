# meta: build data without arcade pixels, audio, program code or original text

| Path | Content | Used by |
|---|---|---|
| `xlat/regions.txt`, `hotset.txt` | address ranges of the translated regions, addresses of the SDRAM ("hot") instructions | `x68/x68w.py` (REGIONS, HOTSET) |
| `xlat/exec_pcs.txt` | instruction addresses executed in reference runs | `x68w.py` (EXECPCS) |
| `xlat/extra_seeds_split.txt`, `extra_seeds_full.txt` | code addresses found later (jump tables, callbacks) | `x68w.py` (EXTRASEEDS) |
| `xlat/hot_wof.txt`, `disp_wof.txt` | execution counts per address / per dispatch entry | `x68w.py` (NESTW, HASHW, DISPW) |
| `xlat/jt_targets.txt` | jump-table targets added after the first translation | `x68/jtadd.py` |
| `bg/*.wfpx` | MD stage backgrounds: maps, palettes and a recipe (arcade tile, block, flips, colour look-up) per 8x8 tile | `scripts/pixrec.py` |
| `use/*.npy` | which arcade tiles each scene / character uses (graphics banking) | `p1/tools/mkgfx_ssf.py` |
| `zh/*.xlsx` | Chinese translation sheets (addresses, lengths, Chinese only) | `p1/tools/zh/mkzh.py` |
| `ura/frames.bin`, `demos.bin`, `ura_tiles.txt` | Ura mode data converted from the Saturn version: rebuilt frame layouts (arcade tile codes), demo inputs, the tiles its frames use | `p1/tools/ura/mkura.py` |

With the Saturn disc's files, `SSFS=/path/to/the/disc/files` makes `mkura.py` convert them again (it rewrites `ura/` and `p1/tools/ura/anims.inc`).
