#!/usr/bin/env bash
# Desktop test bench (host gcc, no Vita code): builds the portable core, the test ROMs and
# runs every unit / machine / golden test. Run on the Mac:  scripts/test.sh
#   (inside the container directly: VPTV_IN_CONTAINER=1 scripts/test.sh)
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -z "${VPTV_IN_CONTAINER:-}" ] && [ ! -f /.dockerenv ]; then
  exec scripts/vita.sh env VPTV_IN_CONTAINER=1 scripts/test.sh "$@"
fi
cmake -S . -B build-desktop -G Ninja -DCMAKE_BUILD_TYPE=${BUILD_TYPE:-RelWithDebInfo} -DVPTV_TARGET=desktop >/dev/null
cmake --build build-desktop
cd build-desktop && ctest --output-on-failure "$@"
