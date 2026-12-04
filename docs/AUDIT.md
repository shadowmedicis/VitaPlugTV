# Audit (phase 0)

Pinned sources: MAME `d2cacf0864f4687298864d91eefa7eeb76ce477e`, ReBOX `ad8fc7570ed4b48ba791e73f0c5f7309cd98a6af`
(sparse checkout in `.ref/`, not committed).

## Verified facts
- `src/mame/tvgames/spg2xx_jakks_gkr.cpp` defines **jak_spdm** (Spider-Man, `jakksspidermangkr.bin`, 2 MiB,
  CRC `1b2ee700`, machine `jakks_gkr_mv_i2c` = 1M-word map + 24C16) and **jak_sith** (Star Wars RotS,
  `jakksstarwarsgkr.bin`, 2 MiB, CRC `932cde19`, machine `jakks_gkr_sw_i2c` = 2M map + ADC stick, own input layout).
  Both use `SPG24X` at 27 MHz. Star Wars therefore has its **own** profile; it only counts as identified when the CRC matches.
- SPG24X derives from `unsp_device` (u'nSP ISA 1.0). Dumps are `ROM_LOAD16_WORD_SWAP` = little-endian words.
- ReBOX has no u'nSP / SPG2xx driver; reused: its zip reader (`third_party/rebox`) and its audio-ring design.

## File map
| MAME source | VitaPlugTV | License | Notes |
|---|---|---|---|
| cpu/unsp/unsp.cpp, unsp_jumps, unsp_other, unsp_fxxx, unsp_exxx | src/emu/cpu/unsp/unsp.c | GPL-2.0+ | interpreter only (no DRC); unknown opcodes halt instead of fatalerror |
| machine/spg2xx.cpp | src/emu/machine/spg2xx/spg2xx.c | BSD-3 | memory map, IRQ routing, scheduler (MAME timers -> Q16 cycle events) |
| machine/spg2xx_io.cpp | spg2xx_io.c | BSD-3 | SPI timing / SIO transfers not ported (unused by GKR) |
| machine/spg2xx_video.cpp, spg_renderer.cpp | src/emu/video/ | BSD-3 | per-scanline renderer |
| machine/spg2xx_audio.cpp, sound/imaadpcm.cpp | src/emu/audio/ | BSD-3 | one sample per 70312.5 Hz tick |
| machine/spg2xx_sysdma.cpp | spg2xx_sysdma.c | BSD-3 | |
| machine/i2cmem.cpp | src/emu/machine/i2cmem.c | BSD-3 | 24C16 (GKR), 24C04 (spg2xx_jakks.cpp), 24C08 / 24C02 (spg2xx.cpp) |
| machine/eepromser.cpp, eeprom.cpp (master 64479efb) | src/emu/machine/eeprom93.c | BSD-3 | 93C66 (Hasbro boards in spg2xx.cpp) |
| tvgames/spg2xx_jakks_gkr.cpp, spg2xx_jakks.cpp, spg2xx.cpp | src/emu/machine/spg243/jakks_gkr.c | BSD-3 | Game-Key cartridge slot not emulated; generic SPG24x boards via `pa=plain;p1;low;p2` |

## Risks / unknowns
- No commercial dump was available: Spider-Man / Star Wars boot is **not verified**.
- MAME is not installed on the host: trace comparison against MAME (`vptv_run --trace`) is still to do.
- Vita3K timings are not representative; real-hardware FPS must be measured (the app never changes the clocks: stock ARM 333 MHz).
- Vita3K (Vulkan/MoltenVK) does not write rendered frames back to guest memory; screenshots are taken from the macOS window.

## 0.2.0 (2026-11-30): speed on the console, more drivers
Drivers regenerated from MAME `a914b3e2` (2026-11-30), `.ref/mame` updated.

First hardware test (0.1.0, user report): slow game and broken sound; the console log was empty because the
default level ("errors only") wrote nothing. Measured on the desktop core with the user's own dumps: ~0.9 ms/frame on
Apple silicon, i.e. 12-17 ms on the Vita's Cortex-A9 at 333 MHz, at or over the 16.7 ms budget; the vsync-locked
loop then lost frames and the audio ring ran dry. Fixes, all **bit-identical** (same video/audio CRCs after 3000
frames with input on jak_spdm and jak_sith, golden tests unchanged):
- `unsp.c`: ROM and work-RAM reads bypass the bus callback (`spg2xx_read` has no side effect there).
- `unsp.c`: idle-loop skipping. A short backward loop that returns to its head with the same CPU state, with no
  write and no I/O read in between, can only repeat until the next event, and events always fall between two
  `unsp_execute` calls: the remaining whole iterations are consumed at once. In jak_spdm's menus 98.5 % of the
  instructions were the 5-instruction wait loop at `01ce35` (polls RAM `13d4`).
- `spg_renderer.c`: ROM/RAM reads inlined; sprites bucketed by priority once per line (MAME walks the 256 sprites
  4 times per line); fast path for strips that are fully on screen, unflipped and unblended.
- Result: 3000 frames 2.89 s -> 1.61 s (jak_spdm), 2.70 s -> 1.27 s (jak_sith), desktop -O2.
- Frontend: in game the loop is paced by the audio clock (vsync off, waits while > 50 ms are queued) and the
  automatic frame skip stops drawing while < 27 ms are queued; a performance line goes to the log every 10 s.

## 0.2.1 (2026-11-30): second hardware test
Console log (0.2.0, jak_sith): 39 fps, emulation 24.8 ms per frame with only 46 % of the frames drawn,
78 audio underruns in 10 s, i.e. ~85x slower than the desktop core on Apple silicon. The menus were slow too
(home backdrop of ~90 vector pictograms per frame, driver files re-read at each library visit: 222 ms).
Changes, all bit-identical (same CRCs on 3000 frames of jak_spdm / jak_sith with input, golden tests,
new `async_render_*` tests that compare every frame):
- Drawing on core 1: the core queues a copy of RAM + video/I/O registers at each MAME partial update
  (raster IRQ, vblank) and a worker draws it with the same renderer (`vptv_set_render_async`).
- Lazy audio: the 70312.5 Hz tick no longer ends CPU slices; ticks are generated before any CPU write or I/O
  read (ticks at cycles <= the instruction start), before other events (ties in timer order) and at frame end;
  the beat-IRQ tick stays a real event. Fewer slices also let the idle-loop skip cover whole waits.
- Scheduler scans only the active timers (bit mask); idle-loop snapshot kept across slices, copied lazily.
- Direct work-RAM writes (lazy audio synced by an instruction-count threshold).
- Desktop, without drawing: jak_sith 0.198 -> 0.111 ms/frame, jak_spdm 0.302 -> 0.225 ms/frame.
- Frontend: audio stretched (up to 1.35x) when the console is below full speed, so the sound stays continuous;
  log line now splits emulation (cpu+sound) and drawing time.

## 0.2.4 (2026-11-30): pacing and copies
0.2.3 console log (jak_sith): 54-55 fps with emulation 9.6-12 ms, upload 1.1 ms, screen 0.2 ms and a **wait of
4.5-6.5 ms per frame**: the sound stretch (below the queue target) and the pacing wait (above it) shared one
threshold and settled together at stretch ~1.08. Now: stretch only below 27 ms of queued sound, wait only above
62 ms (absorbs the game's own 30-40 ms frames), free running in between. The drawing workers write straight into
GPU textures (two per worker, alternately): no 300 KB copy per frame. The core is built in ARM mode on the Vita
(VitaSDK defaults to Thumb-2); golden hashes unchanged on Vita3K. One render snapshot per frame on both games.
