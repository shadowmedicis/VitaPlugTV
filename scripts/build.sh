#!/usr/bin/env bash
# Vita build: configure + compile + package build/VitaPlugTV.vpk. Run inside the container:
#   scripts/vita.sh scripts/build.sh          (BUILD_TYPE=Debug for -O0 -g)
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD_TYPE=${BUILD_TYPE:-Release}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DVPTV_TARGET=vita "$@"
cmake --build build
cp build/src/platform/vita/VitaPlugTV.vpk build/VitaPlugTV.vpk
ls -la build/VitaPlugTV.vpk
