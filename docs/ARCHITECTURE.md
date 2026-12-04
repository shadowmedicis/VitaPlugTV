# VitaPlugTV architecture

VitaPlugTV emulates **hardware platforms, not games**: a game is a dump plus a *driver* (data describing
how its board is wired). One portable core runs every SunPlus SPG24x board; the PS Vita layer only
displays, plays sound and reads the controls.

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ Frontend (src/frontend)          no Vita API                                  │
│  home · library · game sheet · settings · file explorer · pause menu · logs  │
│  drivers (data/*.ini) · CRC identification · info packs · save states        │
├──────────────────────────────────────────────────────────────────────────────┤
│ Core API (src/emu/api/vptv.h)    plain C, no allocation per frame             │
│  vptv_init / run_frame / audio_read / video_frame / state / nvram / async    │
├───────────────┬───────────────┬───────────────┬───────────────┬──────────────┤
│ CPU           │ SoC SPG24x    │ Video         │ Audio (SPU)   │ Board        │
│ u'nSP 1.0     │ bus, IRQ/FIQ, │ PPU registers,│ 16 channels,  │ inputs, I2C  │
│ interpreter   │ timers, DMA,  │ tile pages,   │ ADPCM, beat,  │ EEPROM, ADC, │
│ (MAME port)   │ scheduler     │ sprites, LUT  │ envelopes     │ board RAM    │
├───────────────┴───────────────┴───────────────┴───────────────┴──────────────┤
│ Platform (src/platform/vita)     the only code calling Sce* / vita2d           │
│  vita2d + GXM textures · SceAudioOut ring · SceCtrl/SceTouch · files · threads│
└──────────────────────────────────────────────────────────────────────────────┘
```

The core compiles on any C11 host: the desktop test bench, the QEMU "Vita cost model" and the Vita
build run the very same sources, and must produce the same bytes (golden hashes).

## 1. Core (`src/emu`)

| Part | Source | Origin |
|---|---|---|
| u'nSP CPU (ISA 1.0) | `cpu/unsp/unsp.c` | C port of MAME `unsp*.cpp` (GPL-2.0+) |
| SPG2xx SoC: bus, IRQ routing, scheduler | `machine/spg2xx/spg2xx.c` | MAME `spg2xx.cpp` (BSD-3) |
| I/O: timers, ports, UART, ADC, watchdog | `machine/spg2xx/spg2xx_io.c` | MAME `spg2xx_io.cpp` |
| System DMA | `machine/spg2xx/spg2xx_sysdma.c` | MAME |
| PPU registers + scanline renderer | `video/spg2xx_video.c`, `video/spg_renderer.c` | MAME `spg2xx_video.cpp`, `spg_renderer.cpp` |
| SPU | `audio/spg2xx_audio.c` | MAME `spg2xx_audio.cpp`, `imaadpcm.cpp` |
| I2C EEPROM 24C02 / 24C04 / 24C08 / 24C16 | `machine/i2cmem.c` | MAME `i2cmem.cpp` |
| Serial EEPROM 93C66 | `machine/eeprom93.c` | MAME `eepromser.cpp`, `eeprom.cpp` |
| Board (JAKKS GKR and generic SPG24x) | `machine/spg243/jakks_gkr.c` | MAME `spg2xx_jakks_gkr.cpp`, `spg2xx_jakks.cpp`, `spg2xx.cpp` |
| SPG110 SoC: memory map, video, video DMA | `video/spg110_video.c` | MAME `spg110.cpp`, `spg110_video.cpp` (BSD-3) |

### Memory model
The u'nSP is **word addressed** (16-bit words, 22-bit addresses). ROM dumps are MAME
`ROM_LOAD16_WORD_SWAP` images, i.e. little-endian words. Map: work RAM `0x0000-0x27ff`, PPU
`0x2800-0x28ff`, scroll/palette/sprite RAM `0x2900-0x2fff`, SPU `0x3000-0x37ff`, I/O `0x3d00-0x3dff`,
DMA `0x3e00`, ROM from `0x4000` decoded by the board mask (1M/2M/4M words), optional battery RAM at the
top (`xram=`, Mortal Kombat).

### SPG110 (since 1.1.0)
The older SunPlus SPG110 (`soc=110` in a driver spec) shares the CPU, the I/O block (moved to `0x3200`),
the timers and most of the SPU with the SPG24x. What differs is ported from MAME's `spg110*.cpp`:
- memory map: work RAM `0x0000-0x0fff`, video registers `0x2000-0x20ff`, row scroll / compression
  tables `0x2100-0x22ff`, SPU `0x3000-0x307f` + control `0x3100`, I/O `0x3200`;
- IRQ routing: video IRQ0, timers IRQ3, UART/ADC and external IRQ4, high-frequency timer IRQ5,
  TMB / key IRQ6, SPU beat on the FIQ; SPU channels 0-7 only, phase in channel register `0xe`,
  16-bit PCM;
- a different video chip: its own memory (tile maps, sprite tables, a 256-entry HSL palette converted
  with MAME's calibration table) filled by a video DMA with a busy flag, two tile pages and 256
  sprites drawn per scanline in MAME's priority order.
The video memory and registers live in parts of `SpgState` the SPG110 map never uses, so save states,
the async drawing jobs and the existing SPG24x formats are unchanged. The interpreter is compiled
twice (`unsp.c`, `unsp_ram1000.c`) so that each SoC's work-RAM limit is a constant.

### Scheduling
One deterministic clock in Q16 CPU cycles (27 MHz SPG24X, 450 000 cycles per 60 Hz frame). Every
device event is a timer (`SpgTimer`, 31 of them); the frame loop runs the CPU up to the next event,
fires it, and repeats. Only active timers are scanned (bit mask). The CPU slice is shortened when a
timer is armed inside it, as MAME aborts its timeslice.

### Machine profiles / drivers
A board is a `gkr:` spec string (`docs/DRIVERS.md`): memory map, EEPROM, controller bits, port idle
values, ADC channels, board RAM. Four profiles are built in; `drivers/*.ini` (generated from MAME by
`tools/mame2driver`) add 89 SPG24x / SPG28x sets (PAL units at 50 Hz) and 18 SPG110 sets. Dumps are
identified by CRC32; an unknown dump starts on a generic profile.

## 2. Performance techniques (all bit-identical)

Accuracy comes first: every optimisation below gives **exactly** the same video, audio and RAM as the
straightforward MAME port. This is checked by golden hashes, by full-run hashes on 13 games, by the
async-vs-in-place test and by the save-state replay test (`scripts/stress.sh`).

| Technique | Where | Why it is exact |
|---|---|---|
| Direct ROM / work-RAM reads and writes | `unsp.c` `rd16`/`wr16` | those addresses have no side effects in `spg2xx_read/write` |
| Idle-loop skipping | `unsp.c` `run_loop` | a short backward loop that returns to its head with the same CPU state, with no write and no I/O read, can only repeat until the next event; the remaining whole iterations are consumed at once |
| Lazy audio | `spg2xx.c` | the 70 312.5 Hz SPU tick no longer ends CPU slices: ticks are generated before any CPU write or I/O read (ticks at cycles <= the instruction start), before other events (same tie order), at frame end; the beat IRQ tick stays a real event |
| Active timers only | `spg2xx.c` | same choice as a full scan (ascending index) |
| Sprite lists per batch | `spg_renderer.c` | RAM is constant inside a drawing batch; the per-line coverage test is draw_sprite's own |
| Fast tile strip path | `spg_renderer.c` | unflipped, unblended, fully on-screen strips: same pixels, fewer tests |
| Line timing table, single-store flags, PC fast path | `spg2xx.c`, `unsp.c` | arithmetic identities |

### Asynchronous drawing (3 cores)
MAME draws lines in batches (raster IRQ partial updates, vblank). Instead of drawing, the emulation
queues a copy of what the renderer reads (work RAM 32 KB, video and I/O registers, a shared versioned
copy of the board RAM when there is one). Two workers on cores 1 and 2 draw alternate frames, with the
same renderer code, straight into GPU textures (zero copy). Core 0 only emulates CPU + sound.

```
core 0  ── emulate frame N ── emulate N+1 ── emulate N+2 ──▶   (audio-paced, vsync off)
core 1        └─ draw N (texture 0/1) ─┘        └─ draw N+2 ─┘
core 2                     └─ draw N+1 (texture 2/3) ─┘
GPU     ─────── show N-1 ─────── show N ─────── show N+1 ───▶
```

### Timing and sound
The game loop is paced by the audio clock: it waits while more than 62 ms of sound is queued (vsync
off in game). Below 27 ms queued, the sound is stretched slightly (lower pitch, no gaps) instead of
breaking; in between the game runs freely. Save files are written by a background thread. The console
clocks are never changed (stock ARM 333 MHz).

## 3. PS Vita layer (`src/platform/vita`)

| Service | Implementation |
|---|---|
| Display | vita2d (GXM), 960x544, game picture = one textured quad (4:3, full, x2), point or bilinear filter |
| Game textures | 4 RGBA textures written directly by the drawing threads |
| Sound | SceAudioOut 48 kHz stereo, 256-frame grains, 8192-frame SPSC ring, high-priority thread |
| Input | SceCtrl (buttons, left stick), SceTouch (front panel: menus, pause) |
| Threads | 2 drawing workers (cores 1, 2), I/O worker (core 0), audio thread |
| Files | ux0:data/vitaplugtv/{roms,drivers,saves,config,artwork,logs} |
| Language | system language (French / English), or forced in Settings |
| Network | `net_update.c`: libcurl + OpenSSL (HTTPS only, Mozilla CA list in `app0:assets/cacert.pem`), used only by the update check (`api.github.com`) and the release download |
| Updates | `frontend/update.c` (window, worker thread with a 256 KiB stack), `update_release.c` (release JSON, unit-tested); `net_update.c` checks the SHA-256, unpacks the VPK to `ux0:data/pkg`, builds `head.bin` and installs the helper app `VPTVUPDAT` (`updater/main.c`, `promote.c`: ScePromoterUtil); the helper installs the new version and starts VitaPlugTV, which removes it (`plat_update_cleanup`) |

## 4. Tools and tests

| Tool | Role |
|---|---|
| `scripts/test.sh` | desktop bench: CPU unit tests, API, golden hashes of two original test ROMs, async drawing, EEPROM |
| `scripts/stress.sh` | every dump under ASan/UBSan: random play, save-state replay, async drawing checks |
| `scripts/vitaperf.sh`, `vitaperf_suite.sh` | Vita cost model: the core built for Cortex-A9 under QEMU, ARM instructions per frame and per function -> estimated console ms (`docs/PERFORMANCE.md`) |
| `scripts/autotest.sh` | self-driving run of the real VPK in Vita3K (own data folder), screenshots, golden hashes on ARM |
| `tools/mame2driver` | MAME driver source -> driver file |
| `tools/unsp_asm` | assembler for the original test ROMs |
| `tools/metadata` | info packs (title, text, pictures) from MAME data and your dumps |
