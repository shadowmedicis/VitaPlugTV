#!/usr/bin/env bash
# Builds the desktop bench tools natively on the host (macOS clang or Linux gcc, zlib), without Docker:
#   build-host/vptv_run  (used by tools/metadata/vptv_meta.py for screenshots from your dumps)
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build-host
CC=${CC:-cc}
SRC="src/emu/api/vptv.c src/emu/cpu/unsp/unsp.c src/emu/cpu/unsp/unsp_ram1000.c src/emu/machine/spg2xx/spg2xx.c src/emu/machine/spg2xx/spg2xx_io.c
src/emu/machine/spg2xx/spg2xx_sysdma.c src/emu/machine/i2cmem.c src/emu/machine/eeprom93.c src/emu/machine/spg243/jakks_gkr.c src/emu/video/spg2xx_video.c
src/emu/video/spg_renderer.c src/emu/video/spg110_video.c src/emu/audio/spg2xx_audio.c third_party/rebox/zip.c tests/desktop/vptv_run.c tests/desktop/png.c"
$CC -std=c11 -O2 -ffp-contract=off -Isrc/emu/api -o build-host/vptv_run $SRC -lz -lm
echo "build-host/vptv_run"
