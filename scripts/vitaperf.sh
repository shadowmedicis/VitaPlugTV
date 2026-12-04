#!/usr/bin/env bash
# "Vita cost model" on the Mac: the core built for the console's CPU (32-bit ARM, Cortex-A9, ARM mode,
# -O3, like the VPK) runs under QEMU with a plugin counting instructions and memory accesses per frame;
# tests/perf/model.py turns the counts into estimated milliseconds on the Vita (calibrated on console logs).
#   scripts/vitaperf.sh ROM MACHINE [FRAMES] [STATE]  one dump (your own, never committed); STATE = a .resume
#                                                     file from the console: same scene as its log
#   scripts/vitaperf.sh                               the built-in test programs
# Results: build-perf/<name>.{emu,draw}.txt and a summary line in build-perf/history.csv
set -euo pipefail
cd "$(dirname "$0")/.."
DOCKER="$(command -v docker || echo /Applications/Docker.app/Contents/Resources/bin/docker)"
"$DOCKER" image inspect vitaplugtv-perf >/dev/null 2>&1 || "$DOCKER" build -f docker/perf.Dockerfile -t vitaplugtv-perf docker
mkdir -p build-perf
if [ $# -eq 0 ]; then
  [ -f build-desktop/hwtest.bin ] || scripts/test.sh >/dev/null
  set -- build-desktop/hwtest.bin jakks_gkr_mv_i2c 600
fi
ROM=$1; MACHINE=$2; FRAMES=${3:-1800}; STATE=${4:-}
ROMDIR=$(cd "$(dirname "$ROM")" && pwd); ROMFILE=$(basename "$ROM")
NAME=${ROMFILE%.*}
STATEDIR=/tmp; STATEARG=""
if [ -n "$STATE" ]; then
  STATEDIR=$(cd "$(dirname "$STATE")" && pwd); STATEARG="/state/$(basename "$STATE")"; NAME="$NAME@$(basename "$STATE")"
fi
"$DOCKER" run --rm -e PERF_CFLAGS="${PERF_CFLAGS:-}" -e MACHINE="$MACHINE" -v "$PWD":/work -v "$ROMDIR":/roms:ro -v "$STATEDIR":/state:ro -w /work vitaplugtv-perf bash -c '
set -e
gcc -O2 -shared -fPIC $(pkg-config --cflags glib-2.0) -o /tmp/count.so tests/perf/count_plugin.c
# same CPU settings as the VPK core (VitaSDK: cortex-a9 tuning, NEON, hard float; core in ARM mode)
arm-linux-gnueabihf-gcc -O3 -DNDEBUG -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -marm -ffp-contract=off -fno-fast-math -w $PERF_CFLAGS \
  -Isrc/emu/api -o /tmp/vita_bench tests/perf/vita_bench.c src/emu/api/vptv.c src/emu/cpu/unsp/unsp.c src/emu/cpu/unsp/unsp_ram1000.c \
  src/emu/machine/spg2xx/spg2xx.c src/emu/machine/spg2xx/spg2xx_io.c src/emu/machine/spg2xx/spg2xx_sysdma.c \
  src/emu/machine/i2cmem.c src/emu/machine/eeprom93.c src/emu/machine/spg243/jakks_gkr.c src/emu/video/spg2xx_video.c src/emu/video/spg_renderer.c src/emu/video/spg110_video.c \
  src/emu/audio/spg2xx_audio.c third_party/rebox/zip.c -static -lz -lm
for phase in emu draw; do
  qemu-arm -plugin /tmp/count.so,out=build-perf/'"$NAME"'.$phase.txt,profile=1 \
    /tmp/vita_bench /roms/'"$ROMFILE"' "$MACHINE" '"$FRAMES"' $phase '"$STATEARG"'
done'
python3 -I tests/perf/model.py "build-perf/$NAME" "$NAME"
