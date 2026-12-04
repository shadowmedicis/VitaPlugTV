# Installing MAME drivers and importing games

## Folders (all owned by the app)
| Folder | Content |
|---|---|
| `ux0:data/vitaplugtv/roms/` | the app's ROM folder: the library lists and launches only what is here |
| `ux0:data/vitaplugtv/drivers/` | installed driver files (`*.ini`) |
| `ux0:data/vitaplugtv/saves/` | `<game>.eeprom` (board EEPROM), `<game>.state` (manual save), `<game>.resume` (automatic resume point) |

## Importing from the file explorer
Home > **Importer un jeu** (or START in the library, or Settings > Dossier des dumps). Browse `ux0:`, `uma0:`, `ur0:`, `imc0:`...:
- `.bin` / `.zip` (MAME-style set) is **copied** into `roms/`, identified by CRC, and its game sheet opens.
- `.ini` is checked and copied into `drivers/`; the library is re-identified immediately.
△ shows every file, □ jumps to `roms/`, ○ goes to the parent folder.

## Driver files
MAME's C++ drivers cannot run on the Vita, so a VitaPlugTV driver is the **data** of a MAME driver:
which ROM file, its size/CRC, and how the board is wired (memory map, EEPROM, input bits, port C, ADC).

```ini
[jak_spdm]
title=Spider-Man (JAKKS Pacific TV Game, Game-Key Ready)
maker=JAKKS Pacific, Inc. / Digital Eclipse
year=2004
rom=jakksspidermangkr.bin
size=0x200000
crc=1b2ee700
machine=gkr:map=1m;eeprom=1;up=8000;down=4000;left=2000;right=1000;a=0800;b=0400;c=0200;d=0100;menu=0020;p3=fffe;adc=----;center=000;name=spg243-mv_i2c
```
`machine` keys: `map` 1m/2m/4m (mem_map_1m...), `eeprom` 0/1/4/8/2 (none, I2C_24C16, I2C_24C04, I2C_24C08, I2C_24C02; SDA bit 0 / SCL bit 1 of port C) or 66 (93C66 on port A: CS bit 0, CLK 1, DI 2, DO 3), `up..menu` P1 bit
(hex) of each control, `p3` port C idle value, `adc` four chars for ADC channels 0-3 (`x`, `y`, `-`), `center` stick rest
value, `name` label. Generic SPG24x boards (not Game-Key Ready) add `pa=plain` (port A = P1, no Game-Key mode), `p1` (P1 with
nothing pressed), `low` (controls wired active low) and `p2` (port B value).
Other keys: `soc=110` (SunPlus SPG110 instead of the SPG24x), `soc=28x` (SPG28x: 64 sprites), `pal=1` (50 Hz PAL unit:
540000 cycles per frame, PAL flag set), `port=b` (the controls are on port B), `i2c=a` / `i2c=b` (the I2C
EEPROM is on that port instead of port C), `m3=` (the menu button is this bit of port C), `xram=` (battery-backed
board RAM from this word address), `e` / `f` (buttons 5 and 6). Extra `adc` characters: `0` (bound to an empty input
port: reads 0) and `p` (pinball plunger: pulled with the left stick or by holding the d-pad down).
A built-in profile id (`jakks_gkr_mv_i2c`, ...) is also accepted. A dump that no driver identifies starts on a generic
profile (`jakks_gkr_1m_i2c`, or `_2m_` above 2 MiB), changeable in the game settings.

## Pre-installed drivers (generated from MAME)
The VPK ships `drivers/*.ini` (read from `app0:drivers/`, then your own `ux0:data/vitaplugtv/drivers/`), MAME `a914b3e2`:

| File | MAME source | Sets |
|---|---|---|
| `jakks_gkr.ini` | spg2xx_jakks_gkr.cpp (Game-Key Ready) | 23 |
| `jakks.ini` | spg2xx_jakks.cpp (JAKKS TV Games, 24C04) | 37 |
| `spg2xx_other.ini` | spg2xx.cpp, spg2xx_jakks_sharp.cpp (generic SPG24x / SPG28x boards, PAL units) | 29 |
| `spg110.ini` | spg110.cpp (SPG110: JAKKS, Conny) | 18 (+2 known, not emulated) |

```sh
MAME_COMMIT=<hash> python3 tools/mame2driver/mame2driver.py <mame>/src/mame/tvgames/spg2xx_jakks.cpp > drivers/jakks.ini
MAME_COMMIT=<hash> python3 tools/mame2driver/mame2driver.py --spg110 <mame>/src/mame/tvgames/spg110.cpp > drivers/spg110.ini
```
For the SPG110 file the few input layouts of spg110.cpp (pinball plunger, controls on port B...) are transcribed in the
generator (`SPG110_INPUTS`); it lists sets with two ROM chips (EA Sports, PAL) as known but not emulated, and skips the
cartridge-only karaoke unit.
The generator only writes sets wired like the boards the core emulates (SPG24x, inputs on port A, I2C on port C, ADC sticks,
standard memory maps, MAME handlers it knows); every other set is listed in the file as skipped with the reason
(custom memory map, port B wheel, ROM checksum patch, PAL, other SoC, controls outside port A...).
Every generated spec is checked to load in the core (`vptv_run --machine <spec>`).
The test suite checks that the generated `jak_spdm` driver runs identically to the built-in profile.
Sets installed from a driver are **identifié** only: nothing is claimed playable until tested.

## Save states
- Pause menu (L+R+START, or tap the screen): **Sauvegarder l'état** / **Charger l'état** (one slot per game).
- **START + SELECT** in game: back to the home screen at once (the resume point is saved first).
- Automatic resume point: written when the pause menu opens, when you quit to the library, when the app exits, and
  every 30 s of play, so a game left via the PS button (even if the app is then closed) resumes where it was.
  The game sheet and the home card then offer **Reprendre** (and **Recommencer** for a fresh start).

## Game information and pictures (info packs)
When a dump is recognised (by CRC, through the built-in list or an installed driver), the game sheet shows:
- **Fiche technique**: hardware, dump path, size, CRC (with the reference it matches), machine profile;
- **Présentation**: publisher, developer, year, genre, description and the credits of every source;
- **Images**: title screen, in-game picture and a photo of the hardware; the cover (or a capture) fills the left panel,
  the background picture dims behind the sheet, the icon shows on the home card. Switch tabs with L / R.

Everything comes from `ux0:data/vitaplugtv/artwork/<set>/` (`info.ini`, `cover.png`, `title.png`, `screenshot.png`,
`hardware.png`, `icon.png`, `background.png`; any of them optional; the old `artwork/<set>.png` still works as a cover).

**The app makes its own pictures**: after 5 s of play it saves the title screen, and when you quit after 30 s or more it
saves an in-game screenshot (only when the pack has none). Every recognised game gets real pictures from your dump.

**Building a full pack on the computer** (`tools/metadata/vptv_meta.py`):
```sh
scripts/build_host_tools.sh                       # native core runner, for the captures
python3 tools/metadata/vptv_meta.py --drivers drivers/jakks_gkr.ini --out packs --rom ~/dumps/jak_spdm.zip
```
It writes `packs/<set>/` from: MAME's data (always), your dump (title screen + in-game captures made by the core),
ScreenScraper.fr when **your** credentials are set (`SS_DEVID`, `SS_DEVPASSWORD`, `SS_USER`, `SS_PASSWORD`: box art,
synopsis, screenshots; not covered by the tests), and Wikipedia / Wikimedia Commons (series text CC BY-SA, freely
licensed hardware photo with author and licence). `--offline` keeps MAME data and your dump only.
Import the folder with the app's explorer (**START** on `packs/<set>`) or copy it to `artwork/`.
What exists online for these JAKKS sets is limited: Wikipedia has the product-line pages, Commons a few photos
(GameKey, series units); per-game box art mostly exists only on ScreenScraper. Packs stay on your devices: they are
not part of the VitaPlugTV repository or releases.
