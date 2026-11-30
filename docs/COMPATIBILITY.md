# Compatibility

Statuses: **not identified** · **identified** (a driver knows the dump, not tested) · **boot** (tested:
reaches menus and gameplay on the core) · **playable** (tested on a PS Vita through a whole game) ·
**not emulated** (another SoC).

72 SPG24x sets are known through the pre-installed drivers (`drivers/*.ini`, generated from MAME
a914b3e2) and 18 SPG110 sets are listed as not emulated. Tests: 30 s boot run with button presses, then
18 000 frames (5 min) of seeded random play under AddressSanitizer/UBSan with save-state replay and
asynchronous-drawing checks every few frames (`scripts/stress.sh`): 0 failures on every game below.

| Game | MAME set | Status | Notes |
|---|---|---|---|
| Spider-Man (Game-Key Ready) | jak_spdm | boot | also played on a PS Vita: 58-60 fps (0.2.5 logs) |
| Star Wars: Revenge of the Sith | jak_sith | boot | played on a PS Vita: 58.9 fps, 0 underruns (0.2.5) |
| Star Wars: Revenge of the Sith (prototype) | jak_sithp | boot | |
| Star Wars: Original Trilogy | jak_swot | boot | played on a PS Vita: 59.6 fps (0.2.5) |
| The Batman | jak_batm | boot | |
| Mortal Kombat | jak_mk | boot | battery RAM at 0x3e0000, block on L / R |
| WALL-E | jak_wall | boot | heavy frames: 14 % over 16.7 ms (model) |
| Cinderella: Once Upon a Midnight | jak_cind | boot | |
| Sleeping Beauty: Tales of Enchantment | jak_slpb | boot | |
| Disney-Pixar Classics | jak_pix | boot | |
| Spider-Man 3 | jak_spd3 | boot | |
| Superman in Super Villain Showdown | jak_supm | boot | |
| Jeopardy! | jak_jpdy | boot | |
| Deal or No Deal | jak_dond | boot | |
| Spider-Man (SPG110, two sets) | jak_spdmo, jak_spdmoa | not emulated | SPG110: video registers at 0x2000 |
| Classic Arcade Pinball | jak_capb | not emulated | SPG110 |
| VitaPlugTV Test Card, Hardware Test | — | built-in tests | golden hashes on desktop and Vita (ARM) |

Every other set of `drivers/*.ini` is **identified**: reports are welcome (game, CRC, what happens,
`ux0:data/vitaplugtv/logs/session.log`).
