#!/usr/bin/env bash
# Builds the self-test variant, runs it in Vita3K, collects screenshots + report into docs/vita3k/.
# Run on the Mac: scripts/autotest.sh   (then reinstall the normal build: scripts/vita3k.sh)
#   V3K_LANG=2 scripts/autotest.sh  -> French console (sys-lang 2), restored afterwards
set -euo pipefail
cd "$(dirname "$0")/.."
TITLE=VPTV00001
V3K=/Applications/Vita3K.app/Contents/MacOS/Vita3K
V3K_FS="$HOME/Library/Application Support/Vita3K/Vita3K/fs"
scripts/vita.sh bash -c 'set -o pipefail; cmake -S . -B build-autotest -G Ninja -DCMAKE_BUILD_TYPE=Release -DVPTV_TARGET=vita -DVPTV_AUTOTEST=ON >/dev/null && cmake --build build-autotest | tail -1'
APP="$V3K_FS/ux0/app/$TITLE"; DATA="${V3K_FS:?}/ux0/data/vitaplugtv_autotest"; OUT="$DATA/autotest"
# the self-test build has its own data folder (never your dumps or saves): start it empty
rm -rf "${DATA:?}"
mkdir -p "$APP" && unzip -o -q build-autotest/src/platform/vita/VitaPlugTV.vpk -d "$APP"
rm -rf "$OUT"
# import test material: a copy of the hardware test ROM and a driver that identifies it
IMP="$V3K_FS/ux0/data/vptv_import_test"; rm -rf "$IMP"; mkdir -p "$IMP"
cp build-autotest/hwtest.bin "$IMP/my_game.bin"
CRC=$(python3 -c "import zlib,sys; print('%08x' % zlib.crc32(open(sys.argv[1],'rb').read()))" "$IMP/my_game.bin")
SPEC=$(grep -A9 '^\[jak_spdm\]' drivers/jakks_gkr.ini | grep '^machine=' | cut -d= -f2-)
printf '; autotest driver\n[vptv_drvtest]\ntitle=Driver Test Game\nmaker=VitaPlugTV autotest\nyear=2026\nrom=my_game.bin\nsize=0x40000\ncrc=%s\nmachine=%s\n' "$CRC" "$SPEC" > "$IMP/test_driver.ini"
# an info pack built by the metadata tool from the dump (captures by the core, text/photo from Wikipedia/Commons)
[ -x build-host/vptv_run ] || scripts/build_host_tools.sh >/dev/null
DRV_TMP=$(mktemp -d); cp "$IMP/test_driver.ini" "$DRV_TMP/d.ini"; sed -i '' 's/^title=Driver Test Game$/title=Driver Test Game (Game-Key Ready)/' "$DRV_TMP/d.ini"
python3 tools/metadata/vptv_meta.py --drivers "$DRV_TMP/d.ini" --out "$IMP" --rom "$IMP/my_game.bin" || echo "metadata tool failed"
rm -rf "$DRV_TMP"
cleanup_import() { rm -rf "${IMP:?}"; }
# Frame dumps read guest memory, which needs Vita3K "surface sync" on: flip it for the run, restore after.
CFG="$V3K_FS/../config.yml"; mkdir -p build-autotest; BACKUP=build-autotest/config.backup.yml
cp "$CFG" "$BACKUP"
trap 'cp "$BACKUP" "$CFG"; cleanup_import' EXIT
sed -i '' 's/^disable-surface-sync: true/disable-surface-sync: false/' "$CFG"
[ -n "${V3K_LANG:-}" ] && sed -i '' "s/^sys-lang: .*/sys-lang: ${V3K_LANG}/" "$CFG"
# window capture helper (Vita3K's Vulkan backend leaves the guest framebuffer black, so the BMP dumps are empty there)
[ -x build-autotest/winid ] || swiftc -O tools/v3k_capture/winid.swift -o build-autotest/winid
mkdir -p docs/vita3k && rm -f docs/vita3k/*.png
"$V3K" --frontend sdl -l 2 -r "$TITLE" > build-autotest/vita3k.log 2>&1 &
PID=$!
last=""
for i in $(seq 1 2400); do   # 0.1 s steps, 4 min max
  grep -q '^RESULT' "$OUT/report.txt" 2>/dev/null && break
  kill -0 $PID 2>/dev/null || break
  shot=$(cat "$OUT/shot.txt" 2>/dev/null || true)
  if [ -n "$shot" ] && [ "$shot" != "$last" ]; then
    last=$shot; sleep 0.35
    WID=$(build-autotest/winid 2>/dev/null || true)
    [ -n "$WID" ] && screencapture -x -o -l"$WID" "docs/vita3k/$shot.png" || echo "capture failed for $shot (Screen Recording permission?)"
  fi
  sleep 0.1
done
sleep 2; kill $PID 2>/dev/null || true
cp "$OUT/report.txt" docs/vita3k/report.txt 2>/dev/null || echo "no report (app did not finish, see build-autotest/vita3k.log)"
cp "$DATA/logs/session.log" docs/vita3k/session.log 2>/dev/null || true
cat docs/vita3k/report.txt 2>/dev/null || true
