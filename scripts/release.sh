#!/usr/bin/env bash
# Release VPK (no CPU trace hook, no developer badge, performance log lines only in "Detailed" logs):
#   scripts/vita.sh scripts/release.sh     -> release/VitaPlugTV-<version>.vpk + .sha256
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DVPTV_TARGET=vita -DVPTV_RELEASE=ON >/dev/null
cmake --build build-release
V=$(sed -n 's/^set(VPTV_VERSION "\(.*\)")/\1/p' CMakeLists.txt)
mkdir -p release
cp build-release/src/platform/vita/VitaPlugTV.vpk "release/VitaPlugTV-$V.vpk"
(cd release && sha256sum "VitaPlugTV-$V.vpk" > "VitaPlugTV-$V.vpk.sha256")
ls -la release/
