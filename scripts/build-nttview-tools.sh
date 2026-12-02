#!/bin/bash
# scripts/build-nttview-tools.sh [out-dir]
#
# Makes build/nttview/nttview-report and nttview-demo (rules 9, 11 and 14 for a command-line tool): the generic tool report and Rec demo
# (tools/qjs-node/report.py, demo.py) with nttview's values and the font baked in, commands.txt (tools/nttview/commands.txt) and the sample pictures they
# read (tools/nttview/make_samples.py, made here). nttview itself is not packed here; scripts/configure_rootfs.sh installs these beside it.
# Python 3 standard library only; no Docker, no network.
set -eu
die() { echo "build-nttview-tools: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/build/nttview}"
mkdir -p "$OUT"
COMMIT="$(awk '{print $2}' "$OUT/SOURCE" 2>/dev/null)"; [ -n "$COMMIT" ] || COMMIT=unknown
DATE="$(awk '{print $3}' "$OUT/SOURCE" 2>/dev/null)"; [ -n "$DATE" ] || DATE=unknown
sed -e "s|@TOOL@|nttview|; s|@APP@|nttview|; s|@VERSION@|$COMMIT|; s|@PACKAGE@|nttview|" "$REPO/tools/qjs-node/report.py" > "$OUT/nttview-report"
python3 "$REPO/tools/qjs-node/demo.py" --bake "$OUT/nttview-demo" nttview nttview "$COMMIT" nttview "$COMMIT" "$DATE" "Retro pictures, decoded to PNG" "$REPO/theme/font/ansiapps-mono/ansiapps_cp437.h"
chmod 755 "$OUT/nttview-report" "$OUT/nttview-demo"
cp "$REPO/tools/nttview/commands.txt" "$OUT/commands.txt"
rm -rf "$OUT/samples"
python3 -I "$REPO/tools/nttview/make_samples.py" "$OUT/samples"
{ printf -- '---- ANSIapps Mono font (nttview-demo draws with it; SIL OFL 1.1) ----\n\n'; cat "$REPO/theme/font/ansiapps-mono/README.txt"; printf '\n\n'; cat "$REPO/theme/font/ansiapps-mono/OFL.txt"; } > "$OUT/NOTICE-font"
grep -q '^#@hero ' "$OUT/commands.txt" || die "commands.txt has no #@hero lines"
echo "[*] $OUT: nttview-report, nttview-demo, commands.txt, samples, NOTICE-font"
