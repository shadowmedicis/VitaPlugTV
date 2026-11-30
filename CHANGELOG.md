# Changelog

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
