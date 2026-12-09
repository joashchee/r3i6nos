#!/bin/bash
# scripts/mirror-kit-theme.sh [--check]
#
# The UI kit owns the R36S UI (ansiapps-packages ui/kit, vendored at src/ui/r36s by
# `node ../ansiapps-packages/ui/kit/scripts/sync.mjs r3i6nos`, lock file ansiapps-ui.lock.json; ROADMAP section 48).
# theme/ keeps the font tables (theme/font/) and, flat, a byte-identical mirror of the kit's headers and Lua files, because the image
# installs theme/ at /opt/loveos/theme and the ports that read ../r3i6nos/theme use `-I theme`. NEVER edit a mirrored file: change it in the
# kit, sync, then run this. --check fails when the mirror differs from src/ui/r36s or the vendored copies from the lock file.
set -eu
cd "$(dirname "$0")/.."
check=0
[ "${1:-}" = "--check" ] && check=1
bad=0
if command -v node >/dev/null; then
    node src/ui/check.mjs || bad=1
else
    echo "NOT RUN: node is not installed; the vendored copies were not compared with ansiapps-ui.lock.json"
fi
for f in src/ui/r36s/*; do
    b="$(basename "$f")"
    if [ "$check" = 1 ]; then
        cmp -s "$f" "theme/$b" || { echo "theme/$b differs from $f (run scripts/mirror-kit-theme.sh)" >&2; bad=1; }
    else
        cp "$f" "theme/$b"
    fi
done
exit "$bad"
