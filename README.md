# VitaPlugTV

**Plug & Play TV games on your PS Vita.** VitaPlugTV is a homebrew emulator for the SunPlus SPG24x
"plug it in and play" TV games of the 2000s (JAKKS Pacific TV Games, Game-Key Ready, Radica...),
running natively on the PlayStation Vita.

Developed by **shadowmedicis** · GPL-3.0-or-later · English / French interface

<p align="center">
  <img src="docs/vita3k/02b-home-last-game.png" width="45%"> <img src="docs/vita3k/03-library.png" width="45%"><br>
  <img src="docs/vita3k/07-pause.png" width="45%"> <img src="docs/vita3k/05b-mapping.png" width="45%">
</p>

> No ROM, BIOS or commercial artwork is included or downloaded. Use dumps of games you own.

## Features

- **Accurate core**: a C port of MAME's u'nSP CPU and of two SunPlus SoCs, the SPG24x and the
  older SPG110 (video, sound, timers, DMA, I2C EEPROM), verified with golden hashes and MAME-derived drivers.
- **107 games recognised out of the box** from MAME data (Game-Key Ready, JAKKS TV Games, Radica,
  Sharp Cookie, SPG110 JAKKS and Conny units...). Unknown dumps start on a generic profile.
- **Full speed on a stock Vita**: the clocks are never raised. CPU + sound on one core, drawing on the
  two others, audio-paced timing, bit-identical optimisations (`docs/PERFORMANCE.md`).
- **Made for the Vita**: big touch tiles, touch everywhere (library, settings, pause), French or
  English following the system language, LiveArea artwork.
- **Save states**: an automatic resume point (survives closing the app) plus a manual slot per game;
  board EEPROM / battery RAM saved per game.
- **Library**: covers, game sheets, favourites, search, filters; info packs and the app's own captures.
- **Per-game settings**: aspect ratio (4:3, full, pixel x2), filter, frame skip, button mapping,
  machine profile.
- **Updates like a PlayStation Store app**: at start (Wi-Fi on), VitaPlugTV looks for a new release
  on GitHub and offers it with its release notes; *Update* downloads it, checks its SHA-256,
  installs it and restarts. Settings > Updates (automatic / manual), About > △ to check now.

## Installation

1. Install the VPK: copy `VitaPlugTV-x.y.z.vpk` to the Vita and install it with **VitaShell**
   (requires a Vita running HENkaku / Ensō).
2. Launch VitaPlugTV once: it creates `ux0:data/vitaplugtv/`. Later versions install from the app
   itself (see Updates below); installing a newer VPK with VitaShell still works.
3. Put your dumps anywhere on the memory card (or USB/SD2Vita), open **Import** and select them:
   they are copied into `ux0:data/vitaplugtv/roms/` and identified. You can also copy them there
   directly (USB / FTP) and open the Library.
   Accepted: MAME-style `.bin` / `.rom` / `.zip` / `.u1`...`.u99` dumps (16-bit word ROM images, 128 KiB
   to 8 MiB).
4. Pick the game in the **Library** and press **Launch**.

### Controls (default)

| Vita | Console |
|---|---|
| D-pad / left stick | joystick / directions |
| ✕ ○ □ △ | buttons A B C D |
| L / R | buttons E F (e.g. Mortal Kombat: block) |
| START | console Menu / Pause button |
| **L + R + START** or **tap the screen** | VitaPlugTV pause menu (save / load state, reset, settings, quit) |
| **START + SELECT** | back to the home screen (the game is saved) |

Every footer hint is also a touch button. Mapping and pause combination can be changed per game.

### Files

| Folder | Content |
|---|---|
| `ux0:data/vitaplugtv/roms/` | your dumps (the library lists this folder) |
| `ux0:data/vitaplugtv/drivers/` | extra driver files (`.ini`, see `docs/DRIVERS.md`) |
| `ux0:data/vitaplugtv/saves/` | `<game>.resume`, `<game>.state`, `<game>.eeprom` |
| `ux0:data/vitaplugtv/artwork/<game>/` | info packs and captures |
| `ux0:data/vitaplugtv/logs/` | `session.log`, diagnostics exports |


## Updates

VitaPlugTV checks `https://api.github.com/repos/shadowmedicis/VitaPlugTV/releases/latest` when it
starts (only with Wi-Fi on; the request carries no personal data, the user agent is `VitaPlugTV/x.y.z`).
When a newer version exists, a window shows its release notes with **Update**, **Later** and **Skip this
version**. *Update* downloads the release VPK to `ux0:data/vitaplugtv/update/`, checks it against the
`.vpk.sha256` published with the release, unpacks it for the console's package installer and restarts
through a small helper app (*VitaPlugTV Updater*, `VPTVUPDAT`), which installs the new version and
starts VitaPlugTV again; VitaPlugTV then removes the helper. Games, saves and settings are kept.
Requires *Enable Unsafe Homebrew* in the HENkaku settings (as VitaShell's own updater).

## Compatibility

Tested (boot to menus and gameplay, 5 minutes of random play with save-state replay checks):
The Batman, Cinderella, Deal or No Deal, Disney-Pixar Classics, Jeopardy!, Mortal Kombat,
Sleeping Beauty, Spider-Man (GKR), Spider-Man 3, Star Wars: Revenge of the Sith (and prototype),
Star Wars: Original Trilogy, Superman, WALL-E; on the SPG110 (1.1.0): Classic Arcade Pinball and the
two older Spider-Man units. Details: `docs/COMPATIBILITY.md`.

Not yet supported: SPG28x / GPL16x and other SoCs, boards with special peripherals (camera, light gun,
wireless pads), two-chip SPG110 sets. MAME lists every SPG110 game as imperfect; VitaPlugTV follows it.

## Building

Requirements: Docker (the VitaSDK image is built from `docker/Dockerfile` on first use), Python 3,
a C compiler for the desktop tools.

```sh
scripts/test.sh                       # desktop test bench (CPU, machine, golden hashes, async drawing)
scripts/vita.sh scripts/build.sh      # build/VitaPlugTV.vpk (developer build)
scripts/vita.sh scripts/release.sh    # release/VitaPlugTV-<version>.vpk + sha256
scripts/vita3k.sh                     # install into Vita3K (macOS) and launch
```

### Testing

```sh
scripts/test.sh                                   # unit + golden tests (CI)
scripts/stress.sh third_party/ROMs 18000          # your dumps under ASan/UBSan: random play,
                                                  # save-state replay, async drawing checks
V3K_LANG=1 scripts/autotest.sh                    # the real VPK driven in Vita3K, screenshots + report
scripts/vitaperf_suite.sh third_party/ROMs        # estimated console timings (Vita cost model)
```

`third_party/ROMs/` is ignored by git: put your own dumps there for the local tools.

## Architecture

```
frontend (menus, library, drivers, saves)        src/frontend      no Vita API
core API vptv.h                                   src/emu/api
 ├ u'nSP CPU interpreter (MAME port)              src/emu/cpu/unsp
 ├ SPG24x SoC: bus, IRQ, timers, DMA, scheduler   src/emu/machine/spg2xx
 ├ PPU + scanline renderer                        src/emu/video
 ├ SPG110: memory map, video DMA, HSL palette     src/emu/video/spg110_video.c
 ├ SPU (16 channels, ADPCM)                       src/emu/audio
 └ boards: JAKKS GKR, generic SPG24x, EEPROM      src/emu/machine/spg243, i2cmem
platform: vita2d/GXM, SceAudioOut, SceCtrl/Touch  src/platform/vita
```

Core 0 emulates CPU + sound (paced by the audio clock), cores 1 and 2 draw alternate frames straight
into GPU textures. Full description: **`docs/ARCHITECTURE.md`**; performance work and measurements:
**`docs/PERFORMANCE.md`**; drivers and the MAME generator: **`docs/DRIVERS.md`**.

## Credits

- **MAME** team: u'nSP core (Segher Boessenkool, Ryan Holtz, David Haywood), SPG2xx devices and
  JAKKS / Radica drivers (Ryan Holtz, David Haywood), i2cmem (smf), imaadpcm. The game database is
  generated from MAME's driver sources.
- **ReBOX** zip reader. **VitaSDK**, **vita2d**, libpng, FreeType, zlib.
- Fonts: Exo 2 and JetBrains Mono (SIL Open Font License).
- See `LICENSES/THIRD_PARTY_NOTICES.md`.

## Legal

VitaPlugTV is free software under the GNU GPL v3 or later. It contains no copyrighted game code,
BIOS or artwork. Game names are trademarks of their respective owners; this project is not
affiliated with JAKKS Pacific, SunPlus, Sony or the MAME team.
