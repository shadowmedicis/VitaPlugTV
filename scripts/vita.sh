#!/usr/bin/env bash
# Runs a command inside the VitaSDK container with the project mounted at /work.
#   scripts/vita.sh                  -> interactive shell
#   scripts/vita.sh scripts/build.sh -> Vita VPK
# Image: $VPTV_IMAGE, else vitaplugtv-sdk, else an existing vitacell-sdk (same content); built from
# docker/Dockerfile on first use (VitaSDK through vdpm: ~2 GB, once).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DOCKER="$(command -v docker || echo /Applications/Docker.app/Contents/Resources/bin/docker)"
IMAGE="${VPTV_IMAGE:-}"
if [ -z "$IMAGE" ]; then
  for cand in vitaplugtv-sdk:latest vitacell-sdk:latest; do
    if "$DOCKER" image inspect "$cand" >/dev/null 2>&1; then IMAGE=$cand; break; fi
  done
fi
if [ -z "$IMAGE" ]; then
  echo "Building the VitaSDK image vitaplugtv-sdk (first use)..." >&2
  "$DOCKER" build -t vitaplugtv-sdk "$ROOT/docker" >&2
  IMAGE=vitaplugtv-sdk:latest
fi
TTY=""; [ -t 0 ] && [ -t 1 ] && TTY="-it"
exec "$DOCKER" run --rm $TTY -v "$ROOT":/work -w /work "$IMAGE" "${@:-bash}"
