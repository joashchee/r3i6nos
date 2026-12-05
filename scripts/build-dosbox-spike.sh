#!/bin/bash
# scripts/build-dosbox-spike.sh [--rebuild]
#
# Makes build/dosbox-spike/DOSBox_spike.deb, a trial package for a unit (docs/DOS-APPS.md, ROADMAP section 46): DOSBox Staging built from a
# pinned commit with its ARM64 recompiler, the released IO Checker for DOS (from ../ansiapps-dos/site, only read, checked against its
# apps.json) and tools/dosbox-spike/dosbox-spike, which times small DOS probes and one IO Checker run and writes a report. Not the DOS runtime, never published.
# Needs only Docker. The package is then installed by the real deb_watcher.py in a clean Debian 12 and run there under a virtual X display.
#   --rebuild   compile DOSBox Staging again even if build/dosbox-spike/dist already holds this commit.
set -eu
die() { echo "build-dosbox-spike: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
COMMIT=10de14255b48900d631985d7ffaf33ad7a9f707b      # DOSBox Staging v0.81.2; its subprojects/*.wrap pin what meson fetches by hash
TAG=v0.81.2
URL=https://github.com/dosbox-staging/dosbox-staging.git
OPTIONS="--buildtype=release -Duse_opengl=false -Duse_fluidsynth=false -Duse_mt32emu=false -Duse_slirp=false -Duse_sdl2_net=false -Duse_alsa=false"
# For the unit's CPU, never the build machine's: use_zlib_ng defaults to native, which puts -march=native on EVERY file (the first spike,
# built on an Apple CPU, died with SIGILL on the unit, 2026-12-05).
OPTIONS="$OPTIONS -Duse_zlib_ng=false -Dc_args=-mcpu=cortex-a35 -Dcpp_args=-mcpu=cortex-a35"
# DOSBox 0.74-3's source, for its lighter OPL emulator (tools/dosbox-spike/patches/import-dbopl.py)
OLD_URL=https://deb.debian.org/debian/pool/main/d/dosbox/dosbox_0.74-3.orig.tar.gz
OLD_SHA256=c0d13dd7ed2ed363b68de615475781e891cd582e8162b5c3669137502222260a
PATCHES="$REPO/tools/dosbox-spike/patches"
SITE="${R3I6NOS_DOS_SITE:-$REPO/../ansiapps-dos/site}"
OUT="$REPO/build/dosbox-spike"
REBUILD=0
if [ "${1:-}" = "--rebuild" ]; then REBUILD=1; shift; fi
[ $# -eq 0 ] || die "unknown argument: $1"
command -v docker >/dev/null || die "Docker is not installed (brew install colima docker, then colima start)"
docker info >/dev/null 2>&1 || die "Docker is not running (colima start)"
[ -f "$SITE/apps.json" ] || die "no $SITE/apps.json (ansiapps-dos beside this repository, or set R3I6NOS_DOS_SITE)"

mkdir -p "$OUT/in"
# IO Checker for DOS, the released DOSBox zip, checked against what its own list says
python3 -I - "$SITE" "$OUT/in/iocheck.zip" <<'PY'
import hashlib, json, shutil, sys
site, dest = sys.argv[1], sys.argv[2]
app = next(a for a in json.load(open(site + "/apps.json"))["apps"] if a["slug"] == "iocheck")
f = next(f for f in app["files"] if f["kind"] == "dosbox")
if ".." in f["path"] or f["path"].startswith("/"):
    sys.exit("unsafe path in apps.json")
data = open(site + "/" + f["path"], "rb").read()
if hashlib.sha256(data).hexdigest() != f["sha256"]:
    sys.exit("IO Checker's zip does not match the sha256 in apps.json")
shutil.copy(site + "/" + f["path"], dest)
print(f"[*] IO Checker {app['version']} ({app['commit']}): {f['name']} matches apps.json")
open(dest + ".version", "w").write(f"{app['version']} {app['commit']} {f['sha256']}\n")
PY

changes="$(cat "$PATCHES/r3i6nos.patch" "$PATCHES/import-dbopl.py" "$PATCHES/timing.patch" | shasum -a 256 | cut -c1-16)"
want="DOSBox Staging $TAG $COMMIT $OPTIONS changes $changes"
if [ "$REBUILD" = 1 ] || [ ! -x "$OUT/dist/dosbox" ] || [ "$(cat "$OUT/dist/STAMP" 2>/dev/null || true)" != "$want" ]; then
    rm -rf "$OUT/dist"
    mkdir -p "$OUT/dist"
    echo "[*] Compiling DOSBox Staging $TAG (about five minutes)..."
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
git apply /patches/timing.patch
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
        -e OLD_URL="$OLD_URL" -e OLD_SHA256="$OLD_SHA256" -v "$PATCHES":/patches:ro -v "$OUT/dist":/out debian:bookworm bash -c "$compile" || die "the compile failed"
    [ -x "$OUT/dist/dosbox" ] || die "the compile left no dosbox"
    echo "$want" > "$OUT/dist/STAMP"
fi

ours="$(git -C "$REPO" rev-parse --short HEAD 2>/dev/null || echo unknown)"
[ -z "$(git -C "$REPO" status --porcelain -- tools/dosbox-spike scripts/build-dosbox-spike.sh 2>/dev/null)" ] || ours="$ours+dirty"
{
    echo "DOSBox Staging $TAG, $URL commit $COMMIT"
    echo "meson options: $OPTIONS"
    echo "changed by r3i6nos (usr/share/doc/dosbox-spike/changes/), DBOPL from $OLD_URL sha256 $OLD_SHA256"
    echo "IO Checker for DOS $(cat "$OUT/in/iocheck.zip.version")"
    echo "r3i6nos $ours, built $(date +%Y-%m-%d)"
} > "$OUT/in/SOURCE"

# shellcheck disable=SC2016  # the script is for the shell in the container
pack='set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends unzip >/dev/null 2>&1
S=/tmp/stage; L=$S/usr/lib/dosbox-spike; D=$S/usr/share/doc/dosbox-spike
mkdir -p "$L" "$D" "$S/usr/games" "$S/DEBIAN"
cp /b/dist/dosbox "$L/"; cp -R /b/dist/resources /b/dist/lib "$L/"
unzip -q /b/in/iocheck.zip -d "$L"
[ -f "$L/IOCHECK/IOCHECK.EXE" ] || { echo "no IOCHECK.EXE in the zip"; exit 1; }
rm -f "$L/IOCHECK/dosbox.conf"
cp /b/in/SOURCE "$L/SOURCE"; cp /b/in/SOURCE "$D/SOURCE"
cp /b/dist/licences/* "$D/"
mkdir -p "$D/changes"
cp /r3/patches/README.md /r3/patches/r3i6nos.patch /r3/patches/import-dbopl.py /r3/patches/timing.patch "$D/changes/"
cp /usr/share/common-licenses/GPL-2 "$D/GPL-2"
{ echo "A trial package for one unit, not for publishing."
  echo "DOSBox Staging is GPL-2.0-or-later (GPL-2 here); its source is the commit in SOURCE."
  echo "IO Checker for DOS is ansiapps, with its own notices in usr/lib/dosbox-spike/IOCHECK/."
  echo "The libraries in usr/lib/dosbox-spike/lib are Debian 12 packages; their copyright files are here."; } > "$D/NOTICE"
install -m 755 /r3/dosbox-spike "$S/usr/games/dosbox-spike"
install -m 644 /r3/probe.py "$L/probe.py"
find "$S" -type d -exec chmod 755 {} +
cat > "$S/DEBIAN/control" <<CONTROL
Package: r36s-dosbox-spike
Version: 0.81.2-spike8
Architecture: arm64
Maintainer: r3i6nos <noreply@users.noreply.github.com>
Installed-Size: $(du -sk "$S/usr" | cut -f1)
Depends: libc6, libstdc++6, libsdl2-2.0-0, zlib1g, python3-minimal, libpython3-stdlib
Section: misc
Priority: optional
Description: DOSBox Staging speed trial for r3i6nos (runs IO Checker for DOS and writes a report)
CONTROL
dpkg-deb --root-owner-group -Zxz --build "$S" /b/DOSBox_spike.deb >/dev/null
chown "$OWNER" /b/DOSBox_spike.deb'
rm -f "$OUT/DOSBox_spike.deb"
docker run --rm --platform linux/arm64 -e OWNER="$(id -u):$(id -g)" -v "$OUT":/b -v "$REPO/tools/dosbox-spike":/r3:ro debian:bookworm bash -c "$pack" || die "packing failed"
[ -s "$OUT/DOSBox_spike.deb" ] || die "no package was made"

echo "[*] Installing it with deb_watcher.py in a clean Debian 12 and running it (about twenty minutes)..."
rm -rf "$OUT/selftest"
mkdir -p "$OUT/selftest"
# shellcheck disable=SC2016  # the script is for the shell in the container
clean='set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends python3-minimal libpython3-stdlib libsdl2-2.0-0 libegl1 libgles2 libgl1-mesa-dri libasound2 xvfb xauth qemu-user >/dev/null 2>&1
mkdir -p /tmp/deb && cp /b/DOSBox_spike.deb /tmp/deb/
R3I6NOS_DEB_DIR=/tmp/deb R3I6NOS_DEB_DIR2=/nonexistent R3I6NOS_DEFAULT_DEB_DIR=/nonexistent R3I6NOS_APP_ROOT=/opt/native_apps \
R3I6NOS_LAUNCHER_DIR=/opt/launchers R3I6NOS_PKG_PROGRESS=/tmp/progress python3 -I /watcher/deb_watcher.py
test -x /opt/launchers/DOSBox_spike.sh
Xvfb :9 -screen 0 640x480x24 >/dev/null 2>&1 &
sleep 2
rc=0
DISPLAY=:9 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy R3I6NOS_DOSSPIKE_OUT=/tmp/out /opt/launchers/DOSBox_spike.sh || rc=$?
cp /tmp/out/r36s-report.txt /b/selftest/
cp /tmp/out/run-*/IOCHECK-*.TXT /b/selftest/ 2>/dev/null || true
cp /tmp/out/run-*/*/dosbox.log /b/selftest/last-dosbox.log 2>/dev/null || true
chown -R "$OWNER" /b/selftest
[ "$rc" = 0 ] || { echo "the run reported a failure"; exit 1; }
[ "$(tail -1 /tmp/out/r36s-report.txt)" = end ] || { echo "the report does not end"; exit 1; }
n=$(grep -c "^INFO probe .*: speed " /tmp/out/r36s-report.txt || true)
[ "$n" = 10 ] || { echo "$n of 10 probes gave figures"; grep probe /tmp/out/r36s-report.txt; exit 1; }
n=$(grep -c "^INFO time .* screen: " /tmp/out/r36s-report.txt || true)
[ "$n" = 10 ] || { echo "$n of 10 timer reports (9 probes and IO Checker)"; grep time /tmp/out/r36s-report.txt; exit 1; }
[ -s /tmp/out/run-*/IOCHECK-timed-8000.TXT ] || { echo "no IOCHECK.TXT for timed-8000"; exit 1; }
grep -q "lighter emulator (DBOPL)" /tmp/out/run-*/640-fm/dosbox.log || { echo "the lighter FM emulator was not used"; exit 1; }
# the sound probes must really make sound: each again with SDL writing what it plays to a file
for p in 640-fm; do
    rm -f /tmp/sound.raw
    DISPLAY=:9 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=/tmp/sound.raw R3I6NOS_DOSSPIKE_PASSES=$p R3I6NOS_DOSSPIKE_TICKS=210 \
    R3I6NOS_DOSSPIKE_OUT=/tmp/snd-$p /opt/launchers/DOSBox_spike.sh >/dev/null || { echo "probe $p failed"; exit 1; }
    python3 -I -c "
import array, sys
a = array.array(\"h\", open(\"/tmp/sound.raw\", \"rb\").read()[:8000000//2*2])
peak = max(map(abs, a)) if a else 0
print(\"    probe $p: loudest sample\", peak)
sys.exit(0 if peak > 500 else 1)" || { echo "probe $p is silent"; exit 1; }
done
# The build machine has a newer CPU than the unit: IO Checker again on an emulated ARMv8.0 core (the instruction set of the Cortex-A35),
# with each emulator core. Emulation is far too slow to finish a pass, so each runs for a while: it must start the program (its 640x480
# mode) and meet no illegal instruction. The first spike died on the unit while setting up its sound, which this reaches.
L=/opt/native_apps/DOSBox_spike/usr/lib/dosbox-spike
for core in dynamic normal; do
    echo "    on an emulated ARMv8.0 CPU, core=$core..."
    rm -rf /tmp/old && mkdir -p /tmp/old/c && cp "$L"/IOCHECK/* /tmp/old/c/
    printf "[sdl]\noutput=texturenb\ntexture_renderer=software\n[cpu]\ncore=%s\ncycles=3000\n[sblaster]\nsbtype=sb16\n[gus]\ngus=true\n[autoexec]\nmount c /tmp/old/c\nc:\nIOCHECK /A\nexit\n" "$core" > /tmp/old/t.conf
    old=0
    ( cd /tmp/old && DISPLAY=:9 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy HOME=/tmp/old LD_LIBRARY_PATH="$L/lib" timeout 300 qemu-aarch64 -cpu cortex-a53 "$L/dosbox" -conf t.conf > log 2>&1 ) || old=$?
    cp /tmp/old/log "/b/selftest/dosbox-armv8.0-$core.log"
    chown "$OWNER" "/b/selftest/dosbox-armv8.0-$core.log"
    if grep -q -E "SIGILL|[Ii]llegal instruction" /tmp/old/log; then echo "illegal instruction on an ARMv8.0 CPU (core=$core)"; exit 1; fi
    if [ "$old" != 0 ] && [ "$old" != 124 ]; then echo "exit $old on the emulated ARMv8.0 CPU (core=$core)"; tail -5 /tmp/old/log; exit 1; fi
    grep -q "VESA 640x480" /tmp/old/log || { echo "IO Checker did not start on the emulated ARMv8.0 CPU (core=$core)"; tail -5 /tmp/old/log; exit 1; }
done'
# --ulimit rtprio=20: the limit loveos.service gives the menu's programs on the unit
docker run --rm --platform linux/arm64 --ulimit rtprio=20 -e OWNER="$(id -u):$(id -g)" -v "$OUT":/b -v "$REPO/overlay/usr/local/bin":/watcher:ro debian:bookworm bash -c "$clean" \
    || die "the clean-room run failed (build/dosbox-spike/selftest/)"
echo "[*] Done: $OUT/DOSBox_spike.deb ($(du -k "$OUT/DOSBox_spike.deb" | cut -f1) KiB); the self-test's report: $OUT/selftest/r36s-report.txt"
echo "    Push it:  scripts/push-packages.sh UNIT build/dosbox-spike/DOSBox_spike.deb"
