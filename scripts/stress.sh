#!/usr/bin/env bash
# Stability run on the Mac: every identified dump of a folder under AddressSanitizer + UBSan,
# seeded random play, save-state replay and async-drawing checks (tests/desktop/stress.c).
#   scripts/stress.sh [DUMP_DIR] [FRAMES] [SEED]      (default third_party/ROMs, 18000 frames = 5 min of play)
set -euo pipefail
cd "$(dirname "$0")/.."
DIR=${1:-third_party/ROMs}; FRAMES=${2:-18000}; SEED=${3:-1}
mkdir -p build-host
SRC="src/emu/api/vptv.c src/emu/cpu/unsp/unsp.c src/emu/cpu/unsp/unsp_ram1000.c src/emu/machine/spg2xx/spg2xx.c src/emu/machine/spg2xx/spg2xx_io.c
src/emu/machine/spg2xx/spg2xx_sysdma.c src/emu/machine/i2cmem.c src/emu/machine/eeprom93.c src/emu/machine/spg243/jakks_gkr.c src/emu/video/spg2xx_video.c
src/emu/video/spg_renderer.c src/emu/video/spg110_video.c src/emu/audio/spg2xx_audio.c third_party/rebox/zip.c"
${CC:-cc} -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -ffp-contract=off -Isrc/emu/api \
  -o build-host/stress tests/desktop/stress.c $SRC -lz -lm
fail=0
while IFS=$'\t' read -r gset gpath gspec; do
  if ! build-host/stress "$gpath" "$gspec" "$FRAMES" "$SEED"; then echo "FAILED: $gset"; fail=1; fi
done < <(python3 -I tools/perf_identify.py "$DIR")
exit $fail
