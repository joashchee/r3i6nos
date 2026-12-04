#!/bin/bash
# scripts/build-nttplay.sh [/path/to/ansiapps-packages]
#
# Makes build/nttplay/ for the image (ROADMAP section 27): nttplay (Neumetik's players as a command-line tool, arm64, Debian 12), NOTICE (its third-party
# list) and SOURCE (the commit). The build is ansiapps-packages' own (ansiapps' code, proprietary, so never copied into this repo):
# its `rust/nttplay/build-nttplay.sh` (Docker, Debian 12 arm64, with its smoke test), run on the checkout beside this one, else the argument, else
# ANSIAPPS_PACKAGES_DIR. CI does not run this: it takes the artifact `nttplay-arm64` of that repository's workflow (.github/workflows/build.yml,
# "Fetch nttplay"). scripts/configure_rootfs.sh puts the binary at /usr/bin/nttplay.
set -eu
die() { echo "build-nttplay: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
PK_IN="${1:-${ANSIAPPS_PACKAGES_DIR:-$REPO/../ansiapps-packages}}"
[ -x "$PK_IN/rust/nttplay/build-nttplay.sh" ] || die "no ansiapps-packages checkout with rust/nttplay/build-nttplay.sh at $PK_IN (pass its path, or set ANSIAPPS_PACKAGES_DIR)"
NT="$(cd "$PK_IN/rust/nttplay" && pwd)"
"$NT/build-nttplay.sh" "$REPO"
for f in nttplay NOTICE SOURCE; do [ -s "$NT/build/nttplay/$f" ] || die "the build left no rust/nttplay/build/nttplay/$f"; done
mkdir -p "$REPO/build/nttplay"
rm -f "$REPO/build/nttplay/nttplay" "$REPO/build/nttplay/NOTICE" "$REPO/build/nttplay/SOURCE"
cp "$NT/build/nttplay/nttplay" "$NT/build/nttplay/NOTICE" "$NT/build/nttplay/SOURCE" "$REPO/build/nttplay/"
chmod 755 "$REPO/build/nttplay/nttplay"
echo "[*] build/nttplay/ ready: $(cat "$REPO/build/nttplay/SOURCE"), $(du -h "$REPO/build/nttplay/nttplay" | cut -f1)"
