#!/bin/bash
# scripts/build-nttfiles.sh [--no-smoke]
#
# Builds NTTFiles (the file manager, once this repo's Commander; its own repository since 2026-12-10) for the firmware image:
# build/native/NTTFiles.deb, where scripts/configure_rootfs.sh picks up the default apps. It runs that repository's own
# r36s/build-deb.sh against this checkout and copies the result. The repository is the one beside this one, or NTTFILES_DIR. Needs Docker.
set -eu
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="${NTTFILES_DIR:-$REPO/../nttfiles}"
[ -x "$SRC/r36s/build-deb.sh" ] || { echo "build-nttfiles: no NTTFiles checkout at $SRC (set NTTFILES_DIR)" >&2; exit 1; }
"$SRC/r36s/build-deb.sh" "$@" "$REPO"
mkdir -p "$REPO/build/native"
cp "$SRC/r36s/build/pkg/NTTFiles.deb" "$REPO/build/native/NTTFiles.deb"
echo "[*] Copied to build/native/NTTFiles.deb"
