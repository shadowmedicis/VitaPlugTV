#!/usr/bin/env bash
# Generates the static font instances (Exo 2, JetBrains Mono from their variable OFL fonts) and the
# LiveArea PNGs (8-bit palettized, as the Vita requires) from assets/design/*.svg.
# Runs inside the container: scripts/vita.sh scripts/make_assets.sh
set -euo pipefail
cd "$(dirname "$0")/.."
F=assets/fonts; D=assets/design; OUT=sce_sys; LA=$OUT/livearea/contents
mkdir -p "$LA"
inst() { python3 -m fontTools.varLib.instancer -q --update-name-table "$1" wght=$2 -o "$3"; }
inst $F/Exo2-VF.ttf 500 $F/Exo2-Medium.ttf
inst $F/Exo2-VF.ttf 600 $F/Exo2-SemiBold.ttf
inst $F/Exo2-VF.ttf 700 $F/Exo2-Bold.ttf
inst $F/Exo2-Italic-VF.ttf 800 $F/Exo2-ExtraBoldItalic.ttf
inst $F/Exo2-Italic-VF.ttf 500 $F/Exo2-MediumItalic.ttf
inst $F/JetBrainsMono-VF.ttf 400 $F/JetBrainsMono-Regular.ttf
mkdir -p ~/.fonts && cp $F/Exo2-Medium.ttf $F/Exo2-SemiBold.ttf $F/Exo2-Bold.ttf $F/Exo2-ExtraBoldItalic.ttf $F/Exo2-MediumItalic.ttf ~/.fonts/ && fc-cache -f >/dev/null 2>&1 || true
fc-match "Exo 2:weight=800:slant=italic"
render() { rsvg-convert -w "$2" -h "$3" "$1" -o "$4.tmp.png"; pngquant --force --speed 1 256 --output "$4" "$4.tmp.png"; rm "$4.tmp.png"; }
render $D/icon.svg    128 128 $OUT/icon0.png
render $D/pic0.svg    960 544 $OUT/pic0.png
render $D/bg0.svg     840 500 $LA/bg0.png
render $D/startup.svg 280 158 $LA/startup.png
render $D/icon.svg    256 256 docs/mockups/icon-256.png
render $D/backdrop.svg 960 544 assets/backdrop.png
file $OUT/icon0.png $OUT/pic0.png $LA/*.png
ls -la $F/*.ttf
