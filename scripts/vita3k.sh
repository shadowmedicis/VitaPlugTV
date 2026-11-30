#!/usr/bin/env bash
# Installs the current build into Vita3K (in place, keeps ux0:data) and launches it. Run on the Mac.
#   scripts/vita3k.sh            (build first: scripts/vita.sh scripts/build.sh)
set -euo pipefail
cd "$(dirname "$0")/.."
TITLE=VPTV00001
V3K=/Applications/Vita3K.app/Contents/MacOS/Vita3K
FS="$HOME/Library/Application Support/Vita3K/Vita3K/fs"
APP="$FS/ux0/app/$TITLE"
VPK=${1:-build/VitaPlugTV.vpk}
mkdir -p "$APP" && unzip -o -q "$VPK" -d "$APP"
mkdir -p "$FS/ux0/data/vitaplugtv/roms"
exec "$V3K" -l 2 -r "$TITLE"
