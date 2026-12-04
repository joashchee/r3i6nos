#!/bin/bash
# scripts/build-nttview.sh [/path/to/ansiapps-packages/c/nttview]
#
# Makes build/nttview/ for the image (ROADMAP section 45): nttview (the one decoder of retro picture formats, over RECOIL) as a command-line tool, arm64,
# Debian 12, with NOTICE (RECOIL's MIT licence and where it came from) and SOURCE (the nttview commit). The source is ansiapps-packages' c/nttview
# (ansiapps' code, private, so never copied into this repo): in the checkout beside this one, else the argument, else NTTVIEW_DIR. It is only read: the build
# works on a copy inside a Debian 12 container, runs nttview's own contract tests there, and then every line of tools/nttview/commands.txt over the samples.
# Needs only Docker. scripts/configure_rootfs.sh puts the binary at /usr/bin/nttview (CLAUDE.md rule 15: one installed copy, frontends run it).
set -eu
die() { echo "build-nttview: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC_IN="${1:-${NTTVIEW_DIR:-$REPO/../ansiapps-packages/c/nttview}}"
[ -f "$SRC_IN/src/nttview.c" ] || die "no nttview checkout at $SRC_IN (pass its path, or set NTTVIEW_DIR)"
SRC="$(cd "$SRC_IN" && pwd)"
command -v docker >/dev/null || die "Docker is not installed (brew install colima docker, then colima start)"
docker info >/dev/null 2>&1 || die "Docker is not running (colima start)"
commit="$(git -C "$SRC" rev-parse --short HEAD 2>/dev/null || echo unknown)"
[ -z "$(git -C "$SRC" status --porcelain -- . 2>/dev/null)" ] || commit="$commit+dirty"
date="$(git -C "$SRC" log -1 --format=%cs 2>/dev/null || echo undated)"
OUT="$REPO/build/nttview"
mkdir -p "$OUT"
rm -f "$OUT/nttview" "$OUT/NOTICE" "$OUT/SOURCE"
# shellcheck disable=SC2016  # the script is for the shell in the container
inner='set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends gcc libc6-dev make python3 binutils >/dev/null 2>&1
mkdir /tmp/n
cp -R /nttview/Makefile /nttview/src /nttview/scripts /nttview/tests /nttview/third_party /tmp/n/
rm -rf /tmp/n/tests/corpus*
cd /tmp/n
make -s test >/tmp/test.log 2>&1 || { tail -30 /tmp/test.log; exit 1; }
echo "    nttview contract tests: $(grep -c "^ok" /tmp/test.log) ok"
strip build/nttview
needed="$(readelf -d build/nttview | sed -n "s/.*(NEEDED).*\[\(.*\)\]/\1/p" | sort -u | tr "\n" " ")"
echo "    links: $needed"
for lib in $needed; do
    case "$lib" in libc.so.6|libm.so.6|libgcc_s.so.1|ld-linux-aarch64.so.1) ;; *) echo "nttview links $lib, which the R36S rootfs may not have"; exit 1 ;; esac
done
python3 -I /r3/tools/nttview/make_samples.py /tmp/samples
mkdir -p /tmp/w/o && cd /tmp/w
n=0
while IFS= read -r line; do
    case "$line" in ""|\#*) continue ;; esac
    line="$(printf "%s" "$line" | sed "s|/usr/share/nttview/samples|/tmp/samples|g")"
    /tmp/n/build/nttview $line >/tmp/line.log 2>&1 || { echo "failed: nttview $line"; cat /tmp/line.log; exit 1; }
    n=$((n + 1))
done < /r3/tools/nttview/commands.txt
echo "    commands.txt: $n lines ran"
cp /tmp/n/build/nttview /out/nttview
{ printf "nttview for the R36S: third-party software\n\n---- RECOIL, the Retro Computer Image Library (MIT) ----\n\n"
  cat /tmp/n/third_party/RECOIL-VERSION; printf "\n"; cat /tmp/n/third_party/recoil-7.0.0/LICENSE; } > /out/NOTICE
# the container is root: on Linux (CI) the files would stay owned by root, so they are made runnable and handed to the caller here
chmod 755 /out/nttview
chown "$OWNER" /out/nttview /out/NOTICE'
docker run --rm --platform linux/arm64 -e OWNER="$(id -u):$(id -g)" -v "$SRC":/nttview:ro -v "$REPO":/r3:ro -v "$OUT":/out debian:bookworm bash -c "$inner" || die "the build failed"
[ -s "$OUT/nttview" ] || die "the build left no nttview"
[ -s "$OUT/NOTICE" ] || die "the build left no NOTICE"
echo "nttview $commit $date" > "$OUT/SOURCE"
[ -x "$OUT/nttview" ] || die "the built nttview is not executable"
echo "[*] build/nttview/ ready: $(cat "$OUT/SOURCE"), $(du -h "$OUT/nttview" | cut -f1)"
