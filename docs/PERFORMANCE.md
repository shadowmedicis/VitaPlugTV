# Performance on the PS Vita

Target: 60 frames per second on a stock PS Vita (ARM Cortex-A9 at 333 MHz, the app never changes the
clocks), with continuous sound and the emulated hardware running at its true speed.

## Measuring without the console: the Vita cost model

The Mac (or any Linux/Docker host) is 60-90x faster than the Vita and that ratio depends on the code,
so timing on the host says little. `scripts/vitaperf.sh` measures the *work* instead:

1. the core is compiled for the console's CPU (32-bit ARM, `-mcpu=cortex-a9 -mfpu=neon
   -mfloat-abi=hard -marm -O3`, like the VPK);
2. it runs under QEMU with a plugin (`tests/perf/count_plugin.c`) that counts every ARM instruction
   and memory access, per frame and per function (`profile=1`), or per instruction address (`pcs=1`,
   annotated with `tests/perf/annotate.sh`);
3. `tests/perf/model.py` converts the counts to milliseconds with cycles-per-instruction fitted on
   console logs (`tests/perf/calibration.txt`).

```sh
scripts/vitaperf.sh DUMP MACHINE [FRAMES] [STATE]   # one game, optionally from a console .resume file
scripts/vitaperf_suite.sh [DUMP_DIR] [FRAMES]       # every identified dump of a folder
PERF_CFLAGS="-fno-inline" scripts/vitaperf.sh ...   # finer profile (functions not inlined)
```

Validation: from the same resume point, the model predicted 15.44 ms of emulation per frame for
Star Wars RotS where the console measured 15.55 ms. The instruction counts are exact and
deterministic; compare versions with them, and use the milliseconds against the 16.7 ms budget.

## Results (1800 frames, model, version 1.0.0)

Emulation runs on core 0, drawing on cores 1 and 2 (33 ms each per picture at 60 fps).

| Game | Emulation avg (ms) | Frames over 16.7 ms | Drawing avg (ms) |
|---|---|---|---|
| Spider-Man (GKR) | 9.4 | 0.5 % | 21.6 |
| Star Wars: Revenge of the Sith | 8.7 | 2.8 % | 20.5 |
| Star Wars: Original Trilogy | 7.4 | 2.0 % | 20.9 |
| The Batman | 5.9 | 2.9 % | 17.9 |
| WALL-E | 11.9 | 13.9 % | 18.1 |
| Mortal Kombat | 14.6 | 22.5 % | 15.9 |
| Disney-Pixar Classics | 7.8 | 5.7 % | 19.6 |
| Spider-Man 3 | 7.2 | 6.2 % | 18.8 |

SPG110 games (1.1.0, 1800 frames): Classic Arcade Pinball 5.0 ms emulation / 20.3 ms drawing,
Spider-Man (SPG110) 8.5 ms / 16.0 ms. MAME's SPG110 renderer walks every sprite and tile four times
per line (38-45 ms per picture in a straight port); VitaPlugTV decodes them once per batch or line,
lists sprites per priority and reads on-screen tile rows straight from ROM, with the same pixels
(frame-by-frame comparison against the straight port).

Frames over budget are the games' heavy frames (game logic every other frame, level loads); the
62 ms sound queue absorbs them, so the speed stays right and the sound continuous.

## Optimisation checklist (PS Vita / Cortex-A9)

| Technique | Status in VitaPlugTV |
|---|---|
| Profile first, A/B one change at a time | cost model + console logs (`perf:` lines, diagnostics export); every change measured, regressions reverted (two inlining regressions caught that way) |
| Algorithms before micro-optimisation | idle-loop skipping, lazy audio, sprite lists per batch, active-timer mask |
| ARM vs Thumb-2 | measured: ARM has 2.5 % more instructions but 4-8 % fewer memory accesses; core built in ARM, `-DVPTV_CORE_THUMB=ON` for an on-console A/B |
| `-O2`/`-O3`/`-Os`, LTO, unrolling | measured: `-O3` kept; `-Os` +17 %; LTO +2 % instructions, +24 % memory accesses (not used) |
| Specialised copies of hot loops | the interpreter is compiled per work-RAM size (constant limit), the SPU sample path per SoC: 1.1.0 is 2.3 % faster than 1.0.0 on Star Wars (7.75 vs 7.93 ms) |
| Data locality, no allocation per frame | fixed arrays, preallocated queues; diagnostics show 0 allocations per frame |
| Avoid software division (no hardware divider on A9) | 64-bit divisions removed from the scanline path |
| Fewer memory round trips | flags computed in a register, instruction counter in a register |
| Multithreading with persistent workers | 2 drawing workers + I/O worker, bit-identical results, no locks in the frame loop |
| Zero-copy GPU upload | drawing threads write into the GXM textures |
| GPU: one quad per frame, no render-target switches | vita2d, a single textured quad for the game |
| Audio: preallocated ring, no allocation in the callback | SPSC ring, high-priority output thread |
| Background I/O | save states written by a worker thread |
| NEON | the hot paths are branchy (interpreter, bit-packed tiles, palette gathers) and the compiler already vectorises the plain loops (`-mfpu=neon -O3`); no hand-written NEON gave a measurable gain |
| PGO | not available: VitaSDK has no profile runtime for the console |
| Dynamic recompilation (JIT) | not done on purpose: the interpreter is the accuracy reference; a block JIT is the next step for the heaviest games |
| Clock raising | deliberately not used |
