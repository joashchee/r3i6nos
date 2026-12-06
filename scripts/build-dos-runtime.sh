#!/bin/bash
# scripts/build-dos-runtime.sh [--rebuild]
#
# Makes build/runtimes/r3i6nos-runtime-dos.deb (docs/DOS-APPS.md, ROADMAP section 46): DOSBox Staging from a pinned commit, built for the
# Cortex-A35 with its ARM64 recompiler and r3i6nos's patches (tools/dos-runtime/patches/), and the command r3i6nos-run-dos, packed as a
# "tool" package like the other runtimes. It ships no DOS programs, games or sound patches. Needs only Docker; no arguments.
# The package is then installed by the real deb_watcher.py in a clean Debian 12 and run there under a virtual X display: the pad (a
# script of presses) against the DOS pad test, the way out, the long file name calls, IO Checker for DOS with every upload checked
# (when ../ansiapps-dos is there), and a start on an emulated ARMv8.0 CPU.
#   --rebuild   compile DOSBox Staging again even if build/dos-runtime/dist already holds this commit and these patches.
set -eu
die() { echo "build-dos-runtime: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
COMMIT=10de14255b48900d631985d7ffaf33ad7a9f707b      # DOSBox Staging v0.81.2; its subprojects/*.wrap pin what meson fetches by hash
TAG=v0.81.2
URL=https://github.com/dosbox-staging/dosbox-staging.git
OPTIONS="--buildtype=release -Duse_opengl=false -Duse_fluidsynth=false -Duse_mt32emu=false -Duse_slirp=false -Duse_sdl2_net=false -Duse_alsa=false"
# For the unit's CPU, never the build machine's: use_zlib_ng defaults to native, which puts -march=native on EVERY file (the first trial,
# built on an Apple CPU, died with SIGILL on the unit, 2026-12-05).
OPTIONS="$OPTIONS -Duse_zlib_ng=false -Dc_args=-mcpu=cortex-a35 -Dcpp_args=-mcpu=cortex-a35"
# DOSBox 0.74-3's source, for its lighter OPL emulator (patches/import-dbopl.py)
OLD_URL=https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz
OLD_SHA256=c0d13dd7ed2ed363b68de615475781e891cd582e8162b5c3669137502222260a
VERSION=0.81.2-r3i6nos1
PKG=r3i6nos-runtime-dos
RT="$REPO/tools/dos-runtime"
PATCHES="$RT/patches"
SITE="${R3I6NOS_DOS_SITE:-$REPO/../ansiapps-dos/site}"
WORK="$REPO/build/dos-runtime"
OUT="$REPO/build/runtimes"
REBUILD=0
if [ "${1:-}" = "--rebuild" ]; then REBUILD=1; shift; fi
[ $# -eq 0 ] || die "unknown argument: $1"
command -v docker >/dev/null || die "Docker is not installed (brew install colima docker, then colima start)"
docker info >/dev/null 2>&1 || die "Docker is not running (colima start)"
mkdir -p "$WORK/in" "$OUT"

changes="$(cat "$PATCHES/r3i6nos.patch" "$PATCHES/import-dbopl.py" "$PATCHES/lfn.patch" "$PATCHES/pad.patch" "$PATCHES"/r3_*.cpp "$PATCHES"/r3_*.h | shasum -a 256 | cut -c1-16)"
want="DOSBox Staging $TAG $COMMIT $OPTIONS changes $changes"
if [ "$REBUILD" = 1 ] || [ ! -x "$WORK/dist/dosbox" ] || [ "$(cat "$WORK/dist/STAMP" 2>/dev/null || true)" != "$want" ]; then
    rm -rf "$WORK/dist"
    mkdir -p "$WORK/dist"
    echo "[*] Compiling DOSBox Staging $TAG (about ten minutes)..."
    # shellcheck disable=SC2016  # the script is for the shell in the container
    compile='set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends git ca-certificates curl python3 g++ meson ninja-build pkg-config cmake libsdl2-dev libpng-dev zlib1g-dev libasound2-dev libopusfile-dev libspeexdsp-dev >/dev/null 2>&1
git init -q /tmp/s && cd /tmp/s
git fetch -q --depth 1 "$URL" "$COMMIT"
git checkout -q FETCH_HEAD
[ "$(git rev-parse HEAD)" = "$COMMIT" ] || { echo "not the pinned commit"; exit 1; }
git apply /patches/r3i6nos.patch
curl -fsSL --retry 3 -o /tmp/old.tar.gz "$OLD_URL"
echo "$OLD_SHA256  /tmp/old.tar.gz" | sha256sum -c - >/dev/null || { echo "DOSBox 0.74-3 does not match its pinned sha256"; exit 1; }
mkdir /tmp/old && tar xzf /tmp/old.tar.gz -C /tmp/old
python3 -I /patches/import-dbopl.py /tmp/old/dosbox-0.74-3 /tmp/s
git apply /patches/lfn.patch
git apply /patches/pad.patch
cp /patches/r3_lfn.cpp /patches/r3_lfn.h src/dos/
cp /patches/r3_pad.cpp /patches/r3_pad.h src/gui/
meson setup build $OPTIONS >/tmp/setup.log 2>&1 || { tail -30 /tmp/setup.log; exit 1; }
grep -q "CPU core target arch  : ARMV8LE" /tmp/setup.log || { echo "no ARM64 recompiler in this build"; exit 1; }
if grep -q -E "march=native|mcpu=native" build/compile_commands.json; then echo "compiling for the build machine'\''s CPU"; exit 1; fi
ninja -C build -j"$(nproc)" >/tmp/build.log 2>&1 || { tail -30 /tmp/build.log; exit 1; }
strip build/dosbox
mkdir -p /out/lib /out/licences
cp build/dosbox /out/dosbox
cp -R build/resources /out/resources
cp LICENSE /out/licences/dosbox-staging.LICENSE
for d in subprojects/iir*/; do [ -f "$d/COPYING" ] && cp "$d/COPYING" /out/licences/iir1.COPYING; done
for so in libopusfile.so.0 libopus.so.0 libogg.so.0 libspeexdsp.so.1 libpng16.so.16; do
    cp -L "/usr/lib/aarch64-linux-gnu/$so" "/out/lib/$so"
done
for p in libopusfile0 libopus0 libogg0 libspeexdsp1 libpng16-16; do cp "/usr/share/doc/$p/copyright" "/out/licences/$p.copyright"; done
chown -R "$OWNER" /out'
    docker run --rm --platform linux/arm64 -e OWNER="$(id -u):$(id -g)" -e URL="$URL" -e COMMIT="$COMMIT" -e OPTIONS="$OPTIONS" \
        -e OLD_URL="$OLD_URL" -e OLD_SHA256="$OLD_SHA256" -v "$PATCHES":/patches:ro -v "$WORK/dist":/out debian:bookworm bash -c "$compile" || die "the compile failed"
    [ -x "$WORK/dist/dosbox" ] || die "the compile left no dosbox"
    echo "$want" > "$WORK/dist/STAMP"
fi

ours="$(git -C "$REPO" rev-parse --short HEAD 2>/dev/null || echo unknown)"
[ -z "$(git -C "$REPO" status --porcelain -- tools/dos-runtime scripts/build-dos-runtime.sh 2>/dev/null)" ] || ours="$ours+dirty"
{
    echo "DOSBox Staging $TAG, $URL commit $COMMIT"
    echo "meson options: $OPTIONS"
    echo "changed by r3i6nos $ours (changes/ beside this file); DBOPL from $OLD_URL sha256 $OLD_SHA256"
} > "$WORK/in/SOURCE"

# shellcheck disable=SC2016  # the script is for the shell in the container
pack='set -eu
S=/tmp/stage; L=$S/usr/lib/r3i6nos-runtimes/dos; D=$S/usr/share/doc/$PKG
mkdir -p "$L" "$D/changes" "$S/usr/bin" "$S/usr/share/r3i6nos" "$S/DEBIAN"
cp /w/dist/dosbox "$L/"; cp -R /w/dist/resources /w/dist/lib "$L/"
install -m 755 /rt/run "$S/usr/bin/r3i6nos-run-dos"
echo "$PKG" > "$S/usr/share/r3i6nos/tool"
cp /w/dist/licences/* "$D/"
cp /usr/share/common-licenses/GPL-2 "$D/GPL-2"
cp /w/in/SOURCE "$D/SOURCE"
cp /rt/patches/README.md /rt/patches/*.patch /rt/patches/import-dbopl.py /rt/patches/r3_*.cpp /rt/patches/r3_*.h "$D/changes/"
{ echo "DOSBox Staging $TAG (GPL-2.0-or-later, GPL-2 here), changed by r3i6nos; the source is the commit in SOURCE with changes/."
  echo "The libraries in usr/lib/r3i6nos-runtimes/dos/lib are Debian 12 packages; their copyright files are here."
  echo "No DOS programs, games or sound patches are included."; } > "$D/NOTICE"
find "$S" -type d -exec chmod 755 {} +
find "$S/usr" -type f -exec chmod u+rw,go+r {} +
cat > "$S/DEBIAN/control" <<CONTROL
Package: $PKG
Version: $VERSION
Architecture: arm64
Maintainer: r3i6nos <noreply@users.noreply.github.com>
Installed-Size: $(du -sk "$S/usr" | cut -f1)
Depends: libc6, libstdc++6, libsdl2-2.0-0, zlib1g, libasound2
Section: games
Priority: optional
Homepage: https://www.dosbox-staging.org/
Description: DOSBox Staging $TAG (GPL), for running DOS programs on r3i6nos
 Run one with r3i6nos-run-dos <folder or program>. No programs or games are included.
CONTROL
find "$S" -exec touch -h -d "2026-01-01 00:00:00 UTC" {} +
dpkg-deb --root-owner-group -Zxz --build "$S" "/o/$PKG.deb" >/dev/null
chown "$OWNER" "/o/$PKG.deb"'
rm -f "$OUT/$PKG.deb"
docker run --rm --platform linux/arm64 -e OWNER="$(id -u):$(id -g)" -e PKG="$PKG" -e VERSION="$VERSION" -e TAG="$TAG" \
    -v "$WORK":/w:ro -v "$RT":/rt:ro -v "$OUT":/o debian:bookworm bash -c "$pack" || die "packing failed"
[ -s "$OUT/$PKG.deb" ] || die "no package was made"

# IO Checker for DOS, the released zip, only read and checked against its own list; without it that part of the self-test is left out
rm -f "$WORK/in/iocheck.zip"
if [ -f "$SITE/apps.json" ]; then
    python3 -I - "$SITE" "$WORK/in/iocheck.zip" <<'PY'
import hashlib, json, shutil, sys
site, dest = sys.argv[1], sys.argv[2]
app = next(a for a in json.load(open(site + "/apps.json"))["apps"] if a["slug"] == "iocheck")
f = next(f for f in app["files"] if f["kind"] == "dosbox")
if ".." in f["path"] or f["path"].startswith("/"):
    sys.exit("unsafe path in apps.json")
if hashlib.sha256(open(site + "/" + f["path"], "rb").read()).hexdigest() != f["sha256"]:
    sys.exit("IO Checker's zip does not match the sha256 in apps.json")
shutil.copy(site + "/" + f["path"], dest)
print(f"[*] IO Checker {app['version']} for the self-test: {f['name']} matches apps.json")
PY
else
    echo "NOT RUN: IO Checker for DOS (no $SITE/apps.json)"
fi

echo "[*] Installing it with deb_watcher.py in a clean Debian 12 and running it (about ten minutes)..."
rm -rf "$WORK/selftest"
mkdir -p "$WORK/selftest"
# shellcheck disable=SC2016  # the script is for the shell in the container
clean='set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends python3 libsdl2-2.0-0 libegl1 libgles2 libgl1-mesa-dri libasound2 xvfb xauth qemu-user unzip util-linux >/dev/null 2>&1
mkdir -p /tmp/deb && cp "/o/$PKG.deb" /tmp/deb/
R3I6NOS_DEB_DIR=/tmp/deb R3I6NOS_DEB_DIR2=/nonexistent R3I6NOS_DEFAULT_DEB_DIR=/nonexistent R3I6NOS_APP_ROOT=/opt/native_apps \
R3I6NOS_LAUNCHER_DIR=/opt/launchers R3I6NOS_TOOLS_DIR=/opt/loveos/bin R3I6NOS_PKG_PROGRESS=/tmp/progress python3 -I /watcher/deb_watcher.py
export PATH="/opt/loveos/bin:$PATH" DISPLAY=:9 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy HOME=/tmp/home
mkdir -p "$HOME"
r3i6nos-run-dos --version | grep -i "dosbox"
Xvfb :9 -screen 0 640x480x24 >/dev/null 2>&1 &
sleep 2
echo "    the pad, on the DOS pad test..."
mkdir /tmp/Pad_Test && cp /samples/DOS/Pad_Test/PADTEST.COM /tmp/Pad_Test/
R3I6NOS_PAD_SCRIPT=/rt/test/pad.script timeout 120 r3i6nos-run-dos /tmp/Pad_Test > /w/pad.log 2>&1 || { tail -15 /w/pad.log; exit 1; }
python3 -I /rt/test/padtest.py check /tmp/Pad_Test
grep -q "real-time priority" /w/pad.log || { echo "the sound thread did not get real-time priority"; exit 1; }
echo "    the way out: Select and Start held..."
rm -f /tmp/Pad_Test/R.BIN
s=$(date +%s)
R3I6NOS_PAD_SCRIPT=/rt/test/exit.script timeout 40 r3i6nos-run-dos /tmp/Pad_Test > /w/exit.log 2>&1 || { tail -15 /w/exit.log; exit 1; }
grep -q "Select and Start held" /w/exit.log || { echo "Select and Start did not leave"; exit 1; }
[ $(( $(date +%s) - s )) -lt 30 ] || { echo "leaving took too long"; exit 1; }
echo "    long file names..."
mkdir /tmp/lfn && python3 -I /rt/test/lfntest.py build /tmp/lfn
timeout 90 r3i6nos-run-dos /tmp/lfn/LFNTEST.COM > /w/lfn.log 2>&1 || { tail -15 /w/lfn.log; exit 1; }
python3 -I /rt/test/lfntest.py check /tmp/lfn | tail -1
if [ -f /in/iocheck.zip ]; then
    echo "    IO Checker for DOS, every upload checked against the picture..."
    mkdir /tmp/io && cd /tmp/io && unzip -q /in/iocheck.zip && echo "IOCHECK.EXE /A" > IOCHECK/r3i6nos-run.txt
    printf "[sdl]\ntexture_renderer = software\n[cpu]\ncycles = 20000\n" > IOCHECK/r3i6nos-dos.conf
    R3I6NOS_UPLOAD_VERIFY=1 timeout 400 r3i6nos-run-dos /tmp/io/IOCHECK > /w/io.log 2>&1 || { tail -15 /w/io.log; exit 1; }
    cp /tmp/io/IOCHECK/IOCHECK.TXT /w/
    grep "^r3 upload: " /w/io.log
    grep -q -E "^r3 upload: [1-9][0-9]* frames, .* 0 differences$" /w/io.log || { echo "an upload left something behind"; exit 1; }
    cd /
fi
echo "    on an emulated ARMv8.0 CPU (the instruction set of the Cortex-A35)..."
L=/opt/native_apps/$PKG/usr/lib/r3i6nos-runtimes/dos
printf "#!/bin/sh\nexec qemu-aarch64 -cpu cortex-a53 %s/dosbox \"\$@\"\n" "$L" > /tmp/a53
mkdir -p /tmp/a53rt && cp /tmp/a53 /tmp/a53rt/dosbox && chmod 755 /tmp/a53rt/dosbox && cp -R "$L/lib" /tmp/a53rt/
rm -f /tmp/Pad_Test/R.BIN
R3I6NOS_DOS_RT=/tmp/a53rt R3I6NOS_PAD_SCRIPT=/rt/test/exit-slow.script timeout 600 r3i6nos-run-dos /tmp/Pad_Test > /w/a53.log 2>&1 || true
if grep -q -E "SIGILL|[Ii]llegal instruction" /w/a53.log; then echo "illegal instruction on an ARMv8.0 CPU"; exit 1; fi
grep -q "Select and Start held" /w/a53.log || { echo "it did not run on the emulated ARMv8.0 CPU"; tail -8 /w/a53.log; exit 1; }
[ -e /tmp/Pad_Test/R.BIN ] || { echo "the DOS program did not start on the emulated ARMv8.0 CPU"; exit 1; }'
# --ulimit rtprio=20: the limit loveos.service gives the menu's programs on the unit
docker run --rm --platform linux/arm64 --ulimit rtprio=20 -e PKG="$PKG" -v "$OUT":/o:ro -v "$RT":/rt:ro -v "$WORK/in":/in:ro -v "$WORK/selftest":/w \
    -v "$REPO/tools/runtimes/samples":/samples:ro -v "$REPO/overlay/usr/local/bin":/watcher:ro debian:bookworm bash -c "$clean" \
    || die "the clean-room run failed (build/dos-runtime/selftest/)"
echo "[*] Done: $OUT/$PKG.deb ($(du -k "$OUT/$PKG.deb" | cut -f1) KiB)"
echo "    Push it:  scripts/push-packages.sh UNIT build/runtimes/$PKG.deb    or copy it to native_deb/ on a card"
