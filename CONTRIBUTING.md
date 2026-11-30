# Contributing

- **Never** commit or link ROMs, BIOS, dumps, save files or commercial artwork. `third_party/ROMs/`
  is ignored for your local tests.
- Accuracy first: a change to the core must keep `scripts/test.sh` green and, if you have dumps,
  `scripts/stress.sh` (0 failures) and identical full-run hashes. Performance changes are measured
  with `scripts/vitaperf.sh` (ARM instructions and memory accesses per frame) before and after.
- New games: generate drivers with `tools/mame2driver` from MAME sources; a set only moves past
  "identified" after a real test (`docs/COMPATIBILITY.md`).
- Style: C11, tabs, comments explain *why*; the core never includes Vita headers.
- Bug reports: game, dump CRC, VitaPlugTV version, what happens, and
  `ux0:data/vitaplugtv/logs/session.log` (Settings > Logs > Detailed gives performance lines).
