#!/bin/bash
# The shared R36S build images moved to Pockette (2026-12-16): tools/r36s-image.sh there, and its docs/BUILD-IMAGE.md. This only
# forwards to it, for build scripts that still call this path. Point them at Pockette's script, then delete this one.
# PK: the Pockette checkout (POCKETTE_DIR, else the one beside this repo). With none it fails, and callers install the packages themselves.
PK="${POCKETTE_DIR:-$(cd "$(dirname "$0")/../.." && pwd)/pockette}"
[ -f "$PK/tools/r36s-image.sh" ] || { echo "r36s-image: no Pockette checkout at $PK (the shared images are defined there)" >&2; exit 1; }
exec bash "$PK/tools/r36s-image.sh" "$@"
