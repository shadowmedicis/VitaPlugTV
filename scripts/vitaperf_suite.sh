#!/usr/bin/env bash
# Vita cost model over every dump of a folder that a pre-installed driver identifies (SPG24x only):
#   scripts/vitaperf_suite.sh [DUMP_DIR] [FRAMES]      (default: third_party/ROMs, 1800 frames)
# Prints one line per game; details in build-perf/. Dumps are never committed (.gitignore).
set -euo pipefail
cd "$(dirname "$0")/.."
DIR=${1:-third_party/ROMs}; FRAMES=${2:-1800}
python3 -I tools/perf_identify.py "$DIR" | while IFS=$'\t' read -r set path spec; do
  out=$(scripts/vitaperf.sh "$path" "$spec" "$FRAMES" 2>&1 | sed -n 2,3p)
  emu=$(echo "$out" | sed -n 1p | sed 's/.*-> est. //'); drw=$(echo "$out" | sed -n 2p | sed 's/.*-> est. //; s/ (budget.*//')
  printf "%-10s emulation %s | drawing %s\n" "$set" "$emu" "$drw"
done
