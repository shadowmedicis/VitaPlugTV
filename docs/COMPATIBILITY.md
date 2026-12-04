# Compatibility

Statuses: **not identified** · **identified** (a driver knows the dump, not tested) · **boot** (tested:
reaches menus and gameplay on the core) · **playable** (tested on a PS Vita through a whole game) ·
**not emulated** (another SoC, or a board feature the core lacks).

107 sets are known through the pre-installed drivers (`drivers/*.ini`, generated from MAME a914b3e2):
89 SPG24x / SPG28x (PAL units included) and 18 SPG110 (since 1.1.0), plus 2 SPG110 dumps listed as not emulated (two ROM chips). MAME
itself marks every SPG110 set "not working" (imperfect graphics and sound): VitaPlugTV follows its
emulation, imperfections included. Tests: 30 s boot run with button presses, then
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
| Spider-Man (SPG110, old stick) | jak_spdmo | boot | SPG110 (1.1.0): title, menus, levels |
| Spider-Man (SPG110, new stick) | jak_spdmoa | boot | SPG110 (1.1.0) |
| Classic Arcade Pinball | jak_capb | boot | SPG110 (1.1.0): ✕ = Menu (picks a table), flippers on L / R (or ○ / □), hold the d-pad down ~1 s (or pull the left stick) for the plunger |
| EA Sports Classics (two-chip sets) | easports, easportsa | not emulated | two ROM chips (the one-chip easportsu is identified) |
| VitaPlugTV Test Card, Hardware Test, SPG110 test | — | built-in tests | golden hashes on desktop and Vita (ARM) |

Every other set of `drivers/*.ini` is **identified**: reports are welcome (game, CRC, what happens,
`ux0:data/vitaplugtv/logs/session.log`).
