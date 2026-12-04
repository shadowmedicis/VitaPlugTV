# Changelog

## 1.2.0 — More boards, in-app updates
- More games recognised: 107 sets (was 90). PAL units now run at 50 Hz with the PAL flag (driver
  key `pal=1`, 540000 cycles per frame as MAME's spg2xx_pal), the SPG28x is supported (`soc=28x`,
  64 sprites), and boards with their controls on port B are generated (`port=b`).
- Board EEPROMs: I2C 24C08 / 24C02 and an I2C EEPROM on port A or B (`i2c=a|b`), and the 93C66
  serial EEPROM (`eeprom=66`, C port of MAME's eepromser). New sets: Whac-A-Mole, Backyard Baseball
  & Soccer, My Little Pony: Grand Puzzleventure, Littlest Pet Shop (saves kept in `saves/<game>.eeprom`).
- Menu / pause button on port C (`m3=`), used by Backyard Baseball & Soccer.
- Updates from the GitHub releases, like a PlayStation Store app: checked at start (Settings >
  Updates: automatic / manual, About > △ to check now), release notes shown with Update / Later /
  Skip this version, download with progress, SHA-256 check, installation through the console's
  package installer with a small helper app (VPTVUPDAT), restart. HTTPS by libcurl + OpenSSL with the
  Mozilla CA list in the VPK.

## 1.1.0 — SPG110
- New SoC: SunPlus SPG110 (C port of MAME's spg110 devices): memory map, IRQ routing, video chip
  with video DMA, HSL palette, tile pages and sprites, SPU differences. Classic Arcade Pinball and
  the two older Spider-Man units boot to gameplay; 18 SPG110 sets recognised (`drivers/spg110.ini`).
- SPG110 drawing optimised (bit-identical to the straight MAME port): 16-20 ms per picture on the
  Vita cost model instead of 38-45 ms, within the two drawing cores' budget.
- SPG110 sound: a channel left enabled after a one-shot sound restarts when the game enables it again
  (MAME's rule played only the first sounds of Spider-Man), and the output uses the 1/4 scale
  (about 20 dB quieter otherwise). Both differ from MAME on purpose, SPG110 only.
- Title-screen capture written by the background I/O thread (it cost ~25 ms on the emulation core:
  a late frame and a few sound underruns at each first launch).
- Pinball plunger (left stick, or hold the d-pad down), controls on port B, ADC inputs bound to
  empty ports (driver keys `soc=`, `port=`, `adc` `0` / `p`).
- SPG24x games: identical pictures and sound (full-run hashes on 13 games), emulation 1-2 % faster
  (interpreter and SPU sample path specialised per SoC). Save states from 1.0.0 still load.
- Tests: an original SPG110 test program with golden hashes and async-drawing check in CI.

## 1.0.0 — first public release
- Core: u'nSP + SPG24x (C port of MAME), bit-identical optimisations: idle-loop skipping, lazy audio,
  direct memory paths, active-timer scheduling, per-batch sprite lists.
- Drawing on two extra cores straight into GPU textures; audio-paced timing; sound stretch instead
  of crackles when a game frame is very heavy; background save writes; stock clocks only.
- 72 SPG24x games recognised from MAME (JAKKS GKR, JAKKS TV Games, Radica, Sharp Cookie), Mortal
  Kombat battery RAM and 6 buttons, 24C04/24C16 EEPROMs; 18 SPG110 games listed as not emulated.
- Touch interface: home tiles, library 4x2 grid, game sheet, settings, file explorer, pause menu.
- Shortcuts: L+R+START or tap = pause menu, START+SELECT = home screen.
- English / French following the system language.
- Dumps: .bin / .zip / .u1-.u99 / .rom, CRC identification with a cache, automatic profile for
  unknown dumps.
- Tools: Vita cost model (QEMU + plugin), sanitizer stress test, Vita3K self-test, MAME driver
  generator.

## 0.2.x — test builds
Hardware feedback rounds: logs, speed (audio pacing, async drawing, core optimisations), touch UI,
library fixes.
