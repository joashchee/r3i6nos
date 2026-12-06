#!/bin/bash
# scripts/build-dos-trial.sh
#
# TEMPORARY (docs/DOS-APPS.md, "Before a new image"): what to copy to a data card to try the DOS runtime on a unit whose menu does not
# list DOS/ folders yet. Makes build/dos-trial/card/: native_deb/ (the runtime from scripts/build-dos-runtime.sh, and one menu entry each
# for the pad test and IO Checker for DOS) and DOS/ (their folders; IO Checker is the released zip from ../ansiapps-dos/site, only read).
# Then installs and starts them in a clean Debian 12 under a virtual display. Needs Docker; no arguments. Remove this once images have DOS/.
set -eu
die() { echo "build-dos-trial: $*" >&2; exit 1; }
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SITE="${R3I6NOS_DOS_SITE:-$REPO/../ansiapps-dos/site}"
RUNTIME="$REPO/build/runtimes/r3i6nos-runtime-dos.deb"
OUT="$REPO/build/dos-trial"
[ -f "$RUNTIME" ] || die "no $RUNTIME: run scripts/build-dos-runtime.sh first"
[ -f "$SITE/apps.json" ] || die "no $SITE/apps.json (ansiapps-dos beside this repository)"
command -v docker >/dev/null || die "Docker is not installed"
docker info >/dev/null 2>&1 || die "Docker is not running (colima start)"
rm -rf "$OUT"
mkdir -p "$OUT/card/native_deb" "$OUT/card/DOS/Pad_Test" "$OUT/in"
cp "$RUNTIME" "$OUT/card/native_deb/"
cp "$REPO/tools/runtimes/samples/DOS/Pad_Test/PADTEST.COM" "$OUT/card/DOS/Pad_Test/"
python3 -I - "$SITE" "$OUT/card/DOS/IO_Checker" <<'PY'
import hashlib, io, json, os, sys, zipfile
site, dest = sys.argv[1], sys.argv[2]
app = next(a for a in json.load(open(site + "/apps.json"))["apps"] if a["slug"] == "iocheck")
f = next(f for f in app["files"] if f["kind"] == "dosbox")
if ".." in f["path"] or f["path"].startswith("/"):
    sys.exit("unsafe path in apps.json")
data = open(site + "/" + f["path"], "rb").read()
if hashlib.sha256(data).hexdigest() != f["sha256"]:
    sys.exit("IO Checker's zip does not match the sha256 in apps.json")
os.makedirs(dest)
z = zipfile.ZipFile(io.BytesIO(data))
for i in z.infolist():
    parts = i.filename.split("/")
    if len(parts) == 2 and parts[0] == "IOCHECK" and parts[1] and parts[1] not in (".", "..") and parts[1] != "dosbox.conf":
        open(os.path.join(dest, parts[1]), "wb").write(z.read(i))
open(os.path.join(dest, "r3i6nos-run.txt"), "w").write("IOCHECK.EXE\n")
print(f"[*] IO Checker for DOS {app['version']} from {f['name']}")
PY
# shellcheck disable=SC2016  # the script is for the shell in the container
inner='set -eu
export DEBIAN_FRONTEND=noninteractive
for name in DOS_Pad_Test DOS_IO_Checker; do
    S=/tmp/$name; mkdir -p "$S/usr/games" "$S/DEBIAN"
    install -m 755 /rt/trial/start "$S/usr/games/$name"
    pkg="r36s-$(printf "%s" "$name" | tr "[:upper:]_" "[:lower:]-")"
    printf "Package: %s\nVersion: 0.1\nArchitecture: arm64\nMaintainer: r3i6nos <noreply@users.noreply.github.com>\nDepends: r3i6nos-runtime-dos\nDescription: temporary menu entry for a DOS program\n" "$pkg" > "$S/DEBIAN/control"
    dpkg-deb --root-owner-group -Zxz --build "$S" "/o/card/native_deb/$name.deb" >/dev/null
done
chown -R "$OWNER" /o/card
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends python3 libsdl2-2.0-0 libegl1 libgles2 libgl1-mesa-dri libasound2 xvfb xauth >/dev/null 2>&1
rm -rf /tmp/card && cp -R /o/card /tmp/card && mkdir /tmp/card/r3i6nos
R3I6NOS_DEB_DIR=/tmp/card/native_deb R3I6NOS_DEB_DIR2=/nonexistent R3I6NOS_DEFAULT_DEB_DIR=/nonexistent R3I6NOS_APP_ROOT=/opt/native_apps \
R3I6NOS_LAUNCHER_DIR=/opt/launchers R3I6NOS_TOOLS_DIR=/opt/loveos/bin R3I6NOS_PKG_PROGRESS=/tmp/progress python3 -I /watcher/deb_watcher.py
Xvfb :9 -screen 0 640x480x24 >/dev/null 2>&1 &
sleep 2
export PATH="/opt/loveos/bin:$PATH" DISPLAY=:9 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy HOME=/tmp R3I6NOS_DOS_CARDS=/tmp/card
printf "5000 button 12 1\n5050 button 13 1\n" > /tmp/leave.script
for name in DOS_Pad_Test DOS_IO_Checker; do
    test -x "/opt/launchers/$name.sh"
    R3I6NOS_PAD_SCRIPT=/tmp/leave.script timeout 60 "/opt/launchers/$name.sh" || { cat /tmp/card/r3i6nos/runtime-dos.log; exit 1; }
    grep -q "Select and Start held" /tmp/card/r3i6nos/runtime-dos.log || { echo "$name did not run"; tail -15 /tmp/card/r3i6nos/runtime-dos.log; exit 1; }
    echo "    $name: started from its menu entry and left"
done
[ -s /tmp/card/DOS/Pad_Test/R.BIN ] || { echo "the pad test did not run in its card folder"; exit 1; }'
docker run --rm --platform linux/arm64 -e OWNER="$(id -u):$(id -g)" -v "$OUT":/o -v "$REPO/tools/dos-runtime":/rt:ro -v "$REPO/overlay/usr/local/bin":/watcher:ro \
    debian:bookworm bash -c "$inner" || die "the trial did not start in a clean Debian 12"
echo "[*] Done. Copy to the data card:    cp -X -R $OUT/card/native_deb $OUT/card/DOS /Volumes/R3I6NOSDATA/"
