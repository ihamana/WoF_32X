##  街機版《天地を喰らうII 赤壁の戦い》Sega CD 32X 移植版
##  Warriors of Fate (Arcade) — Sega CD 32X Port

### 本次移植動用了力量之塔(MD+32X+MD-CD)，所有處理器全數上陣：

• 32X 主 SH-2：靜態轉譯街機 68000 程式，完整還原原版判定、出兵與掉寶邏輯。

• 32X 副 SH-2：負責繪製角色、文字、HUD 與前景遮擋，高負載時由主 SH-2 協同分擔。

• MD 68000＋VDP：處理雙層卷軸背景，並即時更新可破壞的場景（如第 8 關被落石打斷的木架、柵欄）。

• MEGA-CD：播放 CD 音軌，音效與人聲由 RF5C164 PCM 播放，選項存進備份記憶體。

• 30MB 卡帶（SSF 映射）：程式、角色圖與各關背景全部放在卡帶，依場景切換圖庫。

### 與街機版的差異

• 【畫質】 角色、文字與 HUD 由 32X 繪製，發色與街機一致；背景由 MD 處理，每關壓縮為 4 組 15 色（色階略減）。解析度寬度由 384 調整為 320，HUD 重新排版。

• 【聲音】 BGM 與音效都錄自街機的 QSound 音源（Z80 程式＋DL-1425 模擬）：BGM 為 CD 音軌（自動找循環點），音效轉為 PCM，聽感與原版無異。

• 【流暢度】 畫面以 30 FPS 為主（遊戲邏輯每幀都跑，速度與街機相同）；前景遮擋多、同屏人數多的場面（如第 7 關火燒船、第 8 關懸崖）約 18～25 FPS。

### 新增要素

支援全中文化、1～3 人同時遊玩（SEGA Team Player，任意 3 位武將組合），並加入 Options 選單（起始關卡、命數、無敵、全畫面攻擊、裏模式、EX、音樂／音效音量、按鍵測試、聲音測試）與遊戲中暫停選單。

另外移植了 Sega Saturn 版的「裏モード（藍火密技）」：Options 的 URA MODE 開啟後，五位武將都有 SS 版的新招（雙重必殺技、強化摔技等），標題火焰變藍，攻擊示範也換成 SS 版的裏模式示範。裏模式下還可開啟 EX（6 鍵手把）：Z 鍵直接使出該武將的裏模式招式，Y 鍵使出 ↓↑＋A；騎馬時 Y＝藍火波、Z＝狂暴黃波。

### 製作

* 移植/中文化：[MANA](https://www.facebook.com/ManaYi520)
* 測試：[闕永匡](https://www.facebook.com/groups/424360821092840/user/1731648139/)


##   Warriors of Fate (Tenchi wo Kurau II) Arcade Port to SEGA MD + 32X + MEGA-CD

### This port harnesses the Tower of Power (MD+32X+MD-CD), utilizing every single processor across all three systems:

• 32X Master SH-2: Runs statically translated arcade 68000 code, preserving 100% of the original hitboxes, enemy spawns, and item drops.

• 32X Slave SH-2: Renders sprites, text, the HUD and foreground occlusion, assisted by the Master SH-2 during heavy loads.

• MD 68000 + VDP: Handles the dual-layer scrolling backgrounds and updates destructible scenery on the fly (e.g. the stage 8 fences knocked down by boulders).

• MEGA-CD: Streams CD audio tracks, plays sound effects and voices on the RF5C164 PCM chip, and keeps the options in backup RAM.

• 30MB Cartridge (SSF mapper): program, sprite graphics and every stage background are on the cartridge, banked per scene.

###  Differences from the Arcade Original

• [Graphics] Sprites, text and HUD are rendered by the 32X with arcade colour accuracy. Backgrounds run on the MD, compressed to four 15-color palettes per stage. Horizontal resolution is adjusted from 384 to 320, with a redesigned HUD.

• [Audio] BGM and sound effects are recorded from the arcade QSound board (Z80 program + DL-1425 emulation): the music as CD tracks with loop points found automatically, the effects as PCM — matching the arcade experience.

• [Performance] Mostly 30 FPS (the game logic runs every frame at arcade speed); 18–25 FPS in scenes with a lot of foreground occlusion and many characters (e.g. the burning ships of stage 7, the cliff of stage 8).

###  New Features

Full Chinese localization, 1–3 players at once (SEGA Team Player, any three heroes), an Options menu (start stage, lives, invincibility, screen-clearing attacks, Ura mode, EX, music / effect volume, button test, sound test) and an in-game pause menu.

The Sega Saturn version's "Ura mode" (blue flame) is ported too: with URA MODE on in Options, all five heroes get the Saturn's new moves (double deathblows, powered-up throws and more), the title flame turns blue and the attract demos are the Saturn's Ura mode demos. In Ura mode, EX can be turned on as well (6-button pad): Z performs the hero's Ura move directly, Y performs ↓↑+A; on horseback Y = blue flame wave, Z = berserk yellow wave.

###  Credits

* Port / Chinese translation: [MANA](https://www.facebook.com/ManaYi520)
* Testing: [闕永匡](https://www.facebook.com/groups/424360821092840/user/1731648139/)


## 一鍵建置

**本 repo 不含街機版的圖形、音樂、程式碼或原文。** 這些都在建置時從你自己的 MAME ROM 檔重新產生。

裏モード（藍火密技）來自 Saturn 版，用到的是轉換好的小型資料表（動畫時間、畫格排列、示範輸入，在 `meta/ura` 與 `p1/tools/ura/anims.inc`），不含任何圖片或聲音，所以直接放在 repo 裡，建置時不需要 Saturn 版光碟。

需要：Docker（Windows / macOS 用 Docker Desktop）、MAME 的 `wof.zip`（parent set，內含 `wofj/` 子資料夾，0.2xx 版以後的標準格式）。

```sh
# Linux / macOS
./build.sh /path/to/wof.zip

# Windows（PowerShell）
.\build.ps1 C:\path\to\wof.zip
```

第一次會下載預先編好的 SH-2／68000 交叉編譯器映像（`ghcr.io/ihamana/wof32x-toolchain`，由 GitHub Actions 以 `docker/toolchain.Dockerfile` 建置）並建立建置環境。下載不到時會自動在本機編譯交叉編譯器（約 20–40 分鐘，只有第一次）。之後每次建置約 15–30 分鐘，大部分時間花在錄製 40 首音樂（CPU 核心越多越快）。輸出在 `out/`：

| 檔案 | 用途 |
|---|---|
| `WoF_32xM.32x` | 32X 卡帶（30MB，SSF 映射） |
| `WoF_32xM.cue` / `.iso` / `WOFA Track 02–41.wav` | Mega-CD 光碟（資料軌＋40 條 CD 音軌） |

模擬器：Genesis Plus EX / PicoDrive 等支援 32X＋Mega-CD 同時使用者（載入 `.cue`）。只開 `.32x` 也能玩，但沒有聲音，選項也不會存檔。

Android 的 RetroArch：請把整個 `out` 資料夾放在 RetroArch 自己的資料夾（例如 `Android/media/com.retroarch/RetroArch/roms/`）並從一般路徑載入，不要從「儲存空間存取（SAF）」的捷徑資料夾載入，否則 PicoDrive 讀不到 `.iso` 與音軌。

建置結束會印出 SHA-1；與發佈版相同代表建置完全一致（見下方「可重現性」）。本版本對應發佈版 V3.24：`WoF_32xM.32x` SHA-1 `2637af2ef3d0110b24c13e317e734c69689dc2a7`、`WoF_32xM.iso` SHA-1 `bca3c2709a53aaa5c72d3d2628b565fb59a4cbf4`。

## Windows 逐步說明

1. 安裝 [Docker Desktop for Windows](https://www.docker.com/products/docker-desktop/)（預設的 WSL 2 模式），開啟後等它顯示 Engine running。
2. 安裝 [Git for Windows](https://git-scm.com/download/win)。
3. 準備自己的 MAME `wof.zip`（parent 集，內含 `wofj/`），例如放在 `C:\ROM\wof.zip`。
4. 在 PowerShell 下載原始碼並建置：

   ```powershell
   cd C:\
   git clone https://github.com/ihamana/WoF_32X.git
   cd WoF_32X
   .\build.ps1 C:\ROM\wof.zip
   ```

   若出現「無法執行指令碼」，先執行 `Set-ExecutionPolicy -Scope Process Bypass` 再重跑 `.\build.ps1`。
5. 成品在 `out\`：用 Genesis Plus EX 等支援 32X＋Mega-CD 的模擬器載入 `WoF_32xM.cue`。

注意：硬碟需約 10 GB 空間（Docker 映像與錄製的音樂）。腳本的換行由 `.gitattributes` 固定為 LF；若把 `.sh` 檔改成 CRLF，容器內會無法執行。也可以用 GitHub 的「Download ZIP」取代 `git clone`。

## One-click build (English)

**This repository contains no arcade graphics, music, program code or original text.** All of it is regenerated at build time from your own MAME ROM file.

The Ura mode (blue flame) comes from the Sega Saturn version. It uses small converted tables (animation timing, frame layouts, demo inputs, in `meta/ura` and `p1/tools/ura/anims.inc`) with no pictures or sound, so they are kept in the repository and the build does not need the Saturn disc.

You need: Docker (Docker Desktop on Windows / macOS) and MAME's `wof.zip` (the parent set, containing the `wofj/` subfolder: the standard layout since MAME 0.2xx).

```sh
# Linux / macOS
./build.sh /path/to/wof.zip

# Windows (PowerShell)
.\build.ps1 C:\path\to\wof.zip
```

The first run downloads the prebuilt SH-2 / 68000 cross-compiler image (`ghcr.io/ihamana/wof32x-toolchain`, built by GitHub Actions from `docker/toolchain.Dockerfile`) and sets up the build environment. If the image cannot be downloaded, the cross compilers are built locally instead (about 20–40 minutes, first time only). After that each build takes about 15–30 minutes, mostly recording the 40 pieces of music (faster with more CPU cores). Output goes to `out/`:

| File | Purpose |
|---|---|
| `WoF_32xM.32x` | 32X cartridge (30MB, SSF mapper) |
| `WoF_32xM.cue` / `.iso` / `WOFA Track 02–41.wav` | Mega-CD disc (data track + 40 CD audio tracks) |

Emulators: any that run 32X and Mega-CD together, such as Genesis Plus EX or PicoDrive (load the `.cue`). The `.32x` alone is playable too, without sound and without saving the options.

RetroArch on Android: put the whole `out` folder inside RetroArch's own folder (for example `Android/media/com.retroarch/RetroArch/roms/`) and load it from a normal path, not from a "Storage Access Framework" shortcut folder, or PicoDrive cannot read the `.iso` and the audio tracks.

The build prints SHA-1 hashes at the end; matching the release means the build is bit-identical (see "可重現性" / Reproducibility below). This source corresponds to release V3.24: `WoF_32xM.32x` SHA-1 `2637af2ef3d0110b24c13e317e734c69689dc2a7`, `WoF_32xM.iso` SHA-1 `bca3c2709a53aaa5c72d3d2628b565fb59a4cbf4`.

### Windows step by step

1. Install [Docker Desktop for Windows](https://www.docker.com/products/docker-desktop/) (default WSL 2 mode), start it and wait until it shows "Engine running".
2. Install [Git for Windows](https://git-scm.com/download/win).
3. Get your own MAME `wof.zip` (parent set, containing `wofj/`), for example at `C:\ROM\wof.zip`.
4. In PowerShell, download the source and build:

   ```powershell
   cd C:\
   git clone https://github.com/ihamana/WoF_32X.git
   cd WoF_32X
   .\build.ps1 C:\ROM\wof.zip
   ```

   If PowerShell says scripts cannot be run, run `Set-ExecutionPolicy -Scope Process Bypass` first, then `.\build.ps1` again.
5. The result is in `out\`: load `WoF_32xM.cue` in an emulator that supports 32X + Mega-CD, such as Genesis Plus EX.

Notes: about 10 GB of free disk space is needed (Docker images and the recorded music). Line endings of the scripts are fixed to LF by `.gitattributes`; if the `.sh` files are converted to CRLF they will not run inside the container. "Download ZIP" on GitHub works in place of `git clone`.

## 建置流程（`scripts/build_all.sh`）

1. `scripts/rom.py`：從 zip 組出程式 ROM、圖形 ROM、Z80 與 QSound 取樣（檢查 SHA-1）。
2. 編譯主機工具：Musashi 反組譯器（`x68/libdasm.so`）、聲音錄製器（`snd/qsref.c`：音效用；`snd/qsref2.c`：音樂用，QSound 用 `third_party/qsound`），並解開 Z80 程式的 Kabuki 加密（`snd/kabuki.py`）。
3. 68000 → C：`x68/x68w.py` 依 `meta/xlat`（只有指令位址、區段範圍與執行次數）把程式 ROM 轉譯成 `work/gen/*.c`；`mkextra.py`、`jtadd*.py` 補上後來找到的程式路徑與跳躍表目標（第 8 關結尾與結局、3 人同時開始等）。
4. 關卡背景：`scripts/pixrec.py` 依 `meta/bg/*.wfpx` 的「配方」從街機圖形重建 MD 圖塊（每個 8×8 圖塊＝某個街機 scroll2／scroll3 圖塊的一塊經顏色對照表轉換；repo 只存參照、對照表、地圖與調色盤）。`meta/use` 是各場景用到哪些圖塊的清單（只有編號）。
5. 中文：`meta/zh/*.xlsx`（翻譯表，只有位址、長度與中文）＋字型（Fusion Pixel 8px、建置時下載的思源宋體）。字形在第 8 步由 `p1/tools/zh/mkzh.py` 畫出。
6. 音效：用街機的聲音程式逐一錄下 124 個音效，`snd/mksfx.py` 轉成 ADPCM，`snd/mkiso.py` 做成 CD 資料軌。
7. 音樂：`snd/arcwav.py` 錄下 40 首曲子（指令 0x60～0x87），從錄音找循環點（循環長度對齊 CD 磁區、接點 60 毫秒交叉淡化），輸出 44.1kHz 音軌與 `p1/data/mus_tab.h`。
8. 卡帶（`p1/build.sh`）：套用轉譯碼補丁（選項、加速、裏模式掛勾），編譯 SH-2、68000、Mega-CD 副 CPU 程式，`mkgfx_ssf.py` 依場景配置圖庫，`mkrom.py` 組合。

不用 Docker 也可以：準備好 `sh-elf-*`、`m68k-elf-*`（binutils 2.42＋gcc 13.5.0，見 `docker/toolchain.sh`）、主機 gcc、思源宋體 TC 可變字型 OTF 2.003R 與 Python 套件（見 `Dockerfile`），執行 `SHS_FONT=/path/to/SourceHanSerifTC-VF.otf scripts/build_all.sh wof.zip`。

## 目錄

| 路徑 | 內容 |
|---|---|
| `p1/sh2` | 32X SH-2 程式（主／副 CPU、繪圖 render.c、選單 ui.c） |
| `p1/md`、`p1/cd` | MD 68000 程式（背景、聲音指令）、Mega-CD 副 CPU 程式（CD 音樂、PCM 音效、備份記憶體） |
| `p1/tools` | 資料轉換與組合工具（圖庫、卡帶、轉譯碼補丁、中文 `zh/`、裏模式 `ura/`） |
| `x68/` | 68000 → C 靜態轉譯器與補強工具 |
| `snd/` | 街機聲音錄製器、音效與音樂轉換 |
| `meta/` | 建置用的中繼資料（位址、圖塊參照、翻譯、裏模式資料表）：**沒有像素、音訊、程式碼或原文** |
| `fonts/` | Fusion Pixel 8px（SIL OFL 1.1）；思源宋體建置時下載 |
| `third_party/` | Musashi 反組譯器、superzazu/z80、DL-1425 QSound 模擬 |

## 可重現性

在同一個 Docker 映像（x86-64）內建置會得到與發佈版逐位元相同的檔案。少數步驟用到浮點運算（音樂的重新取樣與循環點），在不同 CPU（例如 ARM 主機上模擬 x86）或不同版本的 numpy／scipy 下可能產生極小差異；遊戲仍可正常執行，只是 SHA-1 不同。

## 授權與第三方

- 本專案（移植程式、工具、腳本、中繼資料）採用 **CC BY-NC-SA 4.0**（姓名標示－非商業性－相同方式分享），作者 Mana，見 `LICENSE`。
- 遊戲本體《天地を喰らうII 赤壁の戦い》© CAPCOM。本專案與 Capcom 無關，請使用你合法擁有的 ROM。
- `meta/ura`、`p1/tools/ura/anims.inc`：由 Saturn 版（© CAPCOM）轉換的裏模式資料表（動畫時間、畫格排列、示範輸入），不含圖片、聲音或程式碼。
- `third_party/musashi`：Musashi（Karl Stenerud，MIT）。`third_party/z80`：superzazu/z80（MIT）。`third_party/qsound`：superctr、Valley Bell 的 DL-1425 QSound 模擬（取自 libvgm，與 MAME 的 qsound_hle 同一套，BSD-3-Clause）。
- `p1/md/icd_block.inc`：32X 開機必需的 MARS 初始化／安全碼（32X 自製軟體的標準內容）。
- 建置時下載：思源宋體 TC 可變字型 2.003R（SIL OFL 1.1）。
- 字型（`fonts/`）：Fusion Pixel（TakWolf，SIL Open Font License 1.1）。

---

**English summary.** A port of Capcom's CPS1 arcade game *Warriors of Fate* (Japanese set `wofj`, *Tenchi wo Kurau II: Sekiheki no Tatakai*) to Sega Mega Drive + 32X + Mega-CD, with the Sega Saturn version's Ura mode.
This repository contains **no arcade graphics, music, program code or original text**: they are regenerated at build time from your own MAME
`wof.zip`. Build with Docker: `./build.sh /path/to/wof.zip` (Windows: install Docker Desktop and Git, `git clone` this repository, then `.\build.ps1 C:\path\to\wof.zip` in PowerShell); output in `out/`.
License: CC BY-NC-SA 4.0 for this project's own work (see `LICENSE`); third-party parts keep their own licenses.
