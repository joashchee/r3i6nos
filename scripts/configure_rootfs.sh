#!/bin/bash
# configure_rootfs.sh <rootfs-dir>
#
# Puts r3i6nos onto an existing Debian rootfs: overlay, menu, fstab, hostname,
# journal and unit settings. Plain file operations only (no chroot, no root
# needed), so tests/test_configure_rootfs.sh can run it on a laptop.
# build_rootfs.sh runs it after debootstrap, then does the parts that need a chroot.

set -eu

ROOTFS="${1:?Usage: $0 <rootfs-dir>}"
REPO="$(cd "$(dirname "$0")/.." && pwd)"

[ -d "$ROOTFS" ] || { echo "configure_rootfs: no such directory: $ROOTFS" >&2; exit 1; }

echo "[*] Installing overlay and menu..."
rm -f "$ROOTFS/etc/sudoers.d/r3i6nos"   # it ends up 0440, which a second run (not as root) could not overwrite
cp -a "$REPO/overlay/." "$ROOTFS/"
# cp -a keeps the owner of the checkout (uid 1001, the CI runner, on GitHub), onto the files AND the directories they sit in (/etc,
# /etc/sudoers.d, /usr/local/bin): sudo refuses a sudoers.d that root does not own, and nothing in an image may belong to a build machine's
# user. Every path the overlay brought is root's. (Not root = a test on a laptop: nothing to chown, and chown would fail.)
if [ "$(id -u)" -eq 0 ]; then
    # "." is included: cp -a gave the image's own root directory the checkout's owner too
    (cd "$REPO/overlay" && find . -print0) | (cd "$ROOTFS" && xargs -0 chown -h 0:0)
fi
mkdir -p "$ROOTFS/opt/loveos"
rm -rf "$ROOTFS/opt/loveos/menu"
cp -a "$REPO/menu" "$ROOTFS/opt/loveos/menu"
# The r3i6nos-ansiapps theme, shared by the menu and every LÖVE app (they add /opt/loveos/theme to package.path).
rm -rf "$ROOTFS/opt/loveos/theme"
cp -a "$REPO/theme" "$ROOTFS/opt/loveos/theme"
# The test corpus: one file of each format the apps read (corpus/README.md), always on the boot disk; flash-macos.sh also copies it to EASYROMS.
rm -rf "$ROOTFS/opt/loveos/test-files"
cp -a "$REPO/corpus/files" "$ROOTFS/opt/loveos/test-files"
cp "$REPO/corpus/README.md" "$ROOTFS/opt/loveos/test-files/README.md"
chmod 755 "$ROOTFS"/usr/local/bin/*

# LÖVE runtimes built by build_love.sh (build/love/<version>/) go to /opt/love/<version>/.
LOVE_BUILD="${R3I6NOS_LOVE_BUILD:-$REPO/build/love}"
if [ -d "$LOVE_BUILD" ]; then
    for dir in "$LOVE_BUILD"/*/; do
        [ -x "${dir}bin/love" ] || continue
        ver="$(basename "$dir")"
        echo "[*] Installing LÖVE $ver..."
        mkdir -p "$ROOTFS/opt/love"
        rm -rf "$ROOTFS/opt/love/$ver"
        cp -a "$dir" "$ROOTFS/opt/love/$ver"
    done
else
    echo "[!] No LÖVE runtimes in $LOVE_BUILD: the menu cannot start until phase 3 builds them" >&2
fi

# Default apps, built into the image so the menu is never empty (the games card's own files are listed beside
# them, and replace one of the same name): only native ARM64 .deb apps (NTTFiles, built by build-nttfiles.sh from
# its own repository, and the native IO Checker, built by build_native_apps.sh; deb_watcher.py installs them at boot). No LÖVE app is in the image (the LÖVE IO Checker stays in
# apps/io-checker-love/ for a card or a Mac). None is built here: each app has its own build.
DEFAULTS="$ROOTFS/opt/loveos/defaults"
rm -rf "$DEFAULTS"
mkdir -p "$DEFAULTS/Love 11.5" "$DEFAULTS/Love 12.0" "$DEFAULTS/native_deb"
NATIVE_BUILD="${R3I6NOS_NATIVE_BUILD:-$REPO/build/native}"
have_native=""
for deb in "$NATIVE_BUILD"/*.deb; do
    if [ -f "$deb" ]; then cp "$deb" "$DEFAULTS/native_deb/"; have_native=1; fi
done
if [ -z "$have_native" ]; then
    echo "[!] No native default app in $NATIVE_BUILD: run scripts/build_native_apps.sh (the image will have no native app)" >&2
fi
if [ ! -f "$NATIVE_BUILD/NTTFiles.deb" ]; then
    echo "[!] No NTTFiles.deb in $NATIVE_BUILD: run scripts/build-nttfiles.sh (the image will have no file manager)" >&2
fi
find "$DEFAULTS" -type d -exec chmod 755 {} + -o -type f -exec chmod 644 {} +

# The minimal ffmpeg (tools/ffmpeg-min/README.md, built by scripts/build-ffmpeg-min.sh): NTTFiles's Play tab and Picture tab (video, WebP, TIFF, PSD) and
# Rec demo's H.264 + AAC encode find it as /usr/bin/ffmpeg. It is GPL-2.0-or-later (x264), so what that licence asks of whoever ships the binary
# ships with it: the licence text, NOTICE (the source's URLs and hashes) and the build script and README (the configure flags). Under
# /usr/share/ffmpeg-min, because the trim below deletes every other file in /usr/share/doc; only `copyright` stays there, pointing at it.
FFMPEG_BUILD="${R3I6NOS_FFMPEG_BUILD:-$REPO/build/ffmpeg-min}"
if [ -f "$FFMPEG_BUILD/ffmpeg" ]; then
    mkdir -p "$ROOTFS/usr/bin" "$ROOTFS/usr/share/ffmpeg-min" "$ROOTFS/usr/share/doc/ffmpeg-min"
    FFDOC="$ROOTFS/usr/share/ffmpeg-min"
    cp "$FFMPEG_BUILD/ffmpeg" "$ROOTFS/usr/bin/ffmpeg"
    chmod 755 "$ROOTFS/usr/bin/ffmpeg"
    cp "$REPO/NOTICE" "$REPO/tools/ffmpeg-min/build.sh" "$REPO/tools/ffmpeg-min/README.md" "$FFDOC/"
    chmod 644 "$FFDOC/NOTICE" "$FFDOC/build.sh" "$FFDOC/README.md"
    for gpl in "$ROOTFS/usr/share/common-licenses/GPL-2" /usr/share/common-licenses/GPL-2; do
        if [ -f "$gpl" ]; then cp "$gpl" "$FFDOC/GPL-2"; chmod 644 "$FFDOC/GPL-2"; break; fi
    done
    [ -f "$FFDOC/GPL-2" ] || echo "[!] No GPL-2 text found (the rootfs's base-files or this machine's): /usr/share/ffmpeg-min/GPL-2 is missing, and shipping ffmpeg needs it" >&2
    cat > "$ROOTFS/usr/share/doc/ffmpeg-min/copyright" <<'EOF'
/usr/bin/ffmpeg is FFmpeg 5.1.6 built with x264 by tools/ffmpeg-min/build.sh of https://github.com/joashchee/r3i6nos.
Licence: GNU General Public License, version 2 or (at your option) any later version (the whole binary: x264 is GPL-2.0-or-later).
The licence text, the exact source (URLs and SHA-256 of both tarballs) and the build script with its configure flags are in /usr/share/ffmpeg-min/
(GPL-2, NOTICE, build.sh, README.md). No patches were applied to either source.
EOF
    chmod 644 "$ROOTFS/usr/share/doc/ffmpeg-min/copyright"
else
    echo "[!] No minimal ffmpeg in $FFMPEG_BUILD: run scripts/build-ffmpeg-min.sh (the image will have no ffmpeg: NTTFiles shows only Info for video, WebP, TIFF and PSD, and Rec demo cannot make its .mp4)" >&2
fi

# nttplay (ROADMAP section 27, built by scripts/build-nttplay.sh from the Neumetik repository): Neumetik's players as a command-line tool, so NTTFiles plays
# MIDI, the Tracker's formats and music as text the way it plays video through ffmpeg: `nttplay probe FILE`, `nttplay decode FILE ...`. It is always part of
# the image: /usr/bin/nttplay, under the same R36S grant as the other ansiapps command-line ports (Composer, Painter, Animator: free to use on the R36S and to
# pass on complete and unmodified, source stays proprietary), with the third-party NOTICE (the ported code its replayers carry) in /usr/share/nttplay, because
# the trim below deletes every other file in /usr/share/doc; only `copyright` stays there, pointing at it.
NTTPLAY_BUILD="${R3I6NOS_NTTPLAY_BUILD:-$REPO/build/nttplay}"
if [ -f "$NTTPLAY_BUILD/nttplay" ]; then
    mkdir -p "$ROOTFS/usr/bin" "$ROOTFS/usr/share/nttplay" "$ROOTFS/usr/share/doc/nttplay"
    cp "$NTTPLAY_BUILD/nttplay" "$ROOTFS/usr/bin/nttplay"
    chmod 755 "$ROOTFS/usr/bin/nttplay"
    if [ -s "$NTTPLAY_BUILD/NOTICE" ]; then
        cp "$NTTPLAY_BUILD/NOTICE" "$ROOTFS/usr/share/nttplay/NOTICE"
        chmod 644 "$ROOTFS/usr/share/nttplay/NOTICE"
    else
        echo "[!] No NOTICE in $NTTPLAY_BUILD: nttplay carries ported third-party code whose licences must travel with it; run scripts/build-nttplay.sh" >&2
    fi
    NTT_SRC="$(cat "$NTTPLAY_BUILD/SOURCE" 2>/dev/null || echo "neumetik (commit not recorded)")"
    cat > "$ROOTFS/usr/share/doc/nttplay/copyright" <<EOF
/usr/bin/nttplay is Neumetik's players as a command-line tool (r36s/lib/src/bin/nttplay.rs of the Neumetik repository), built by scripts/build-nttplay.sh of
https://github.com/joashchee/r3i6nos from: $NTT_SRC
Copyright 2026 ansiapps. All rights reserved.

ansiapps gives everyone, free of charge, the right to use this program on the R36S handheld (with r3i6nos or any other system) and to pass it on,
complete and unmodified, free of charge. This grant covers this R36S program only: the Neumetik source code stays proprietary to ansiapps, and no right
to copy, change or sell it, or to use its code in another product, is given. Music, modules and other files you play with it stay yours and under their
own terms.

Third-party code ported into Neumetik, with its licences, is listed in /usr/share/nttplay/NOTICE.
EOF
    chmod 644 "$ROOTFS/usr/share/doc/nttplay/copyright"
    # Rules 9, 11 and 14 for a command-line tool (ROADMAP section 27): nttplay-report and nttplay-demo (the generic tool report and Rec demo, baked by
    # scripts/build-nttplay-tools.sh with nttplay's commands.txt) sit beside it, and Settings > Device reports / Rec demos find them in the tools folder.
    # They are made here, from this repo's own scripts, so CI (which only fetches nttplay) has them too. The font's credit and licence travel with them.
    "$REPO/scripts/build-nttplay-tools.sh" "$NTTPLAY_BUILD" >/dev/null
    install -m 755 "$NTTPLAY_BUILD/nttplay-report" "$NTTPLAY_BUILD/nttplay-demo" "$ROOTFS/usr/bin/"
    install -m 644 "$NTTPLAY_BUILD/commands.txt" "$NTTPLAY_BUILD/NOTICE-font" "$ROOTFS/usr/share/nttplay/"
    mkdir -p "$ROOTFS/opt/loveos/bin"
    ln -sfn /usr/bin/nttplay-report "$ROOTFS/opt/loveos/bin/nttplay-report"
    ln -sfn /usr/bin/nttplay-demo "$ROOTFS/opt/loveos/bin/nttplay-demo"
else
    # Always in the image (CLAUDE.md rule 15): an image without it cannot play MIDI, tracker modules or music as text in NTTFiles (found on the unit
    # 2026-11-17, 0.2.0), so this is an error. Only a test or a development image may go without: R3I6NOS_ALLOW_NO_NTTPLAY=1.
    if [ "${R3I6NOS_ALLOW_NO_NTTPLAY:-0}" = 1 ]; then
        echo "[!] No nttplay in $NTTPLAY_BUILD (R3I6NOS_ALLOW_NO_NTTPLAY=1): the image will have no nttplay: NTTFiles cannot play MIDI, tracker modules or music written as text" >&2
    else
        echo "[x] No nttplay in $NTTPLAY_BUILD: run scripts/build-nttplay.sh. The image must carry /usr/bin/nttplay (without it NTTFiles cannot play MIDI, tracker modules or music written as text); R3I6NOS_ALLOW_NO_NTTPLAY=1 builds without it for a test only." >&2
        exit 1
    fi
fi

# nttview (ROADMAP section 45, built by scripts/build-nttview.sh from the nttview repository): the one decoder of retro picture formats, shipped like nttplay:
# /usr/bin/nttview, frontends run it and none carries its own. Same R36S grant as nttplay (the source stays proprietary); RECOIL's MIT notice travels in
# /usr/share/nttview/NOTICE, outside /usr/share/doc, which the trim below empties.
NTTVIEW_BUILD="${R3I6NOS_NTTVIEW_BUILD:-$REPO/build/nttview}"
if [ -f "$NTTVIEW_BUILD/nttview" ]; then
    [ -s "$NTTVIEW_BUILD/NOTICE" ] || { echo "[x] No NOTICE in $NTTVIEW_BUILD: RECOIL's licence must travel with nttview; run scripts/build-nttview.sh" >&2; exit 1; }
    # rules 9, 11 and 14 for a command-line tool: made here from this repo's scripts
    "$REPO/scripts/build-nttview-tools.sh" "$NTTVIEW_BUILD" >/dev/null
    mkdir -p "$ROOTFS/usr/bin" "$ROOTFS/usr/share/nttview/samples" "$ROOTFS/usr/share/doc/nttview" "$ROOTFS/opt/loveos/bin"
    install -m 755 "$NTTVIEW_BUILD/nttview" "$NTTVIEW_BUILD/nttview-report" "$NTTVIEW_BUILD/nttview-demo" "$ROOTFS/usr/bin/"
    install -m 644 "$NTTVIEW_BUILD/NOTICE" "$NTTVIEW_BUILD/NOTICE-font" "$NTTVIEW_BUILD/commands.txt" "$ROOTFS/usr/share/nttview/"
    install -m 644 "$NTTVIEW_BUILD"/samples/* "$ROOTFS/usr/share/nttview/samples/"
    ln -sfn /usr/bin/nttview-report "$ROOTFS/opt/loveos/bin/nttview-report"
    ln -sfn /usr/bin/nttview-demo "$ROOTFS/opt/loveos/bin/nttview-demo"
    NTV_SRC="$(cat "$NTTVIEW_BUILD/SOURCE" 2>/dev/null || echo "nttview (commit not recorded)")"
    cat > "$ROOTFS/usr/share/doc/nttview/copyright" <<EOF
/usr/bin/nttview is ansiapps' retro picture decoder (the nttview repository), built by scripts/build-nttview.sh of
https://github.com/joashchee/r3i6nos from: $NTV_SRC
Copyright 2026 ansiapps. All rights reserved.

ansiapps gives everyone, free of charge, the right to use this program on the R36S handheld (with r3i6nos or any other system) and to pass it on,
complete and unmodified, free of charge. This grant covers this R36S program only: the nttview source code stays proprietary to ansiapps, and no right
to copy, change or sell it, or to use its code in another product, is given. Pictures you open with it stay yours and under their own terms.

It is built on RECOIL, the Retro Computer Image Library (MIT), listed with its licence in /usr/share/nttview/NOTICE.
EOF
    chmod 644 "$ROOTFS/usr/share/doc/nttview/copyright"
elif [ "${R3I6NOS_ALLOW_NO_NTTVIEW:-0}" = 1 ]; then
    echo "[!] No nttview in $NTTVIEW_BUILD (R3I6NOS_ALLOW_NO_NTTVIEW=1): the image will have no retro picture decoder" >&2
else
    echo "[x] No nttview in $NTTVIEW_BUILD: run scripts/build-nttview.sh. The image carries /usr/bin/nttview; R3I6NOS_ALLOW_NO_NTTVIEW=1 builds without it for a test only." >&2
    exit 1
fi

# Mount points and places the boot scripts write to.
mkdir -p "$ROOTFS"/{roms,roms2,boot,opt/love,opt/native_apps,opt/launchers/native}

echo "[*] System settings..."
# Settings > About shows which build this is, and asks GitHub whether it is the newest (only when a person chooses it).
# VERSION is the release this build belongs to; the commit says exactly what it was built from. R3I6NOS_COMMIT overrides
# it for a tree without git; safe.directory lets root (CI's sudo) read a checkout another user owns. sudo drops GITHUB_ACTIONS,
# so CI says who built it with R3I6NOS_BUILT_BY (build.yml); the first report from a unit showed a CI image as "local".
"$REPO/scripts/release_file.sh" > "$ROOTFS/etc/r3i6nos-release"
if [ ! -f "$ROOTFS/etc/r3i6nos/packages.pub" ]; then
    echo "[!] No /etc/r3i6nos/packages.pub in the image: run scripts/publish-packages.sh keygen once and commit overlay/etc/r3i6nos/packages.pub. Until then this image can check no catalog and install no system update." >&2
fi
# What the system package "r3i6nos-system" is at: a later one is installed only if its version is higher (r3i6nos-sysupdate), so an old catalog
# can never take a newer image backwards.
mkdir -p "$ROOTFS/var/lib/r3i6nos"
echo "r3i6nos-system $("$REPO/scripts/system_version.sh")" > "$ROOTFS/var/lib/r3i6nos/system-packages"
echo "r3i6nos" > "$ROOTFS/etc/hostname"
cat > "$ROOTFS/etc/hosts" <<'EOF'
127.0.0.1 localhost
127.0.1.1 r3i6nos
EOF

# Labels match assemble_image.sh. The games cards are not here: r3i6nos-cards.service mounts them by role (docs/STORAGE.md),
# the system card's partition 3 at /roms and a card in the second slot at /roms2, because both may be labelled EASYROMS.
cat > "$ROOTFS/etc/fstab" <<'EOF'
LABEL=ROOTFS   /      ext4  defaults,noatime,errors=remount-ro  0 1
LABEL=BOOT     /boot  vfat  defaults,noatime,nofail             0 2
tmpfs          /tmp   tmpfs defaults,nosuid,nodev,size=64m      0 0
EOF

# Journal in RAM: no SD card wear, and the logs are only for debugging a boot.
mkdir -p "$ROOTFS/etc/systemd/journald.conf.d"
cat > "$ROOTFS/etc/systemd/journald.conf.d/volatile.conf" <<'EOF'
[Journal]
Storage=volatile
RuntimeMaxUse=16M
EOF

echo "[*] Enabling loveos.service..."
mkdir -p "$ROOTFS/etc/systemd/system/multi-user.target.wants"
ln -sfn /etc/systemd/system/loveos.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/loveos.service"
ln -sfn /etc/systemd/system/r3i6nos-bootlog.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-bootlog.service"
ln -sfn /etc/systemd/system/r3i6nos-cards.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-cards.service"
# Housekeeping (docs/STORAGE.md): the ._, .DS_Store and Thumbs.db files a computer left on BOOT and the cards go, beside the menu.
ln -sfn /etc/systemd/system/r3i6nos-tidy.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-tidy.service"
# The console prepares its own card from the original (docs/TWO-SLOT-SETUP.md): a no-op on every ordinary boot.
ln -sfn /etc/systemd/system/r3i6nos-setup.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-setup.service"
# The menu's saved settings (Wi-Fi, time zone, clock, sound levels, battery history) live on the data card too, so a reflash does not lose them
# (docs/SAVED-SETTINGS.md): restored at boot before the sound service and the menu, saved at shutdown and when the Wi-Fi network or the zone changes.
ln -sfn /etc/systemd/system/r3i6nos-persist.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-persist.service"
ln -sfn /etc/systemd/system/r3i6nos-persist.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-persist.path"
mkdir -p "$ROOTFS/etc/systemd/system/timers.target.wants"
ln -sfn /etc/systemd/system/r3i6nos-persist-boot.timer \
    "$ROOTFS/etc/systemd/system/timers.target.wants/r3i6nos-persist-boot.timer"
mkdir -p "$ROOTFS/var/lib/r3i6nos-persist"
# The RK817 codec's outputs stay off until its "Playback Path" is set (r3i6nos-sound): without this no app is heard.
ln -sfn /etc/systemd/system/r3i6nos-sound.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-sound.service"
# Hot-plug toasts (docs/HOTPLUG.md): the jack, USB devices and the DC port, as lines in /run/r3i6nos-hotplug/events for the top of the display.
ln -sfn /etc/systemd/system/r3i6nos-hotplug.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-hotplug.service"
# The system's own device report (docs/STORAGE.md), listed in Settings > Device reports with the tools' reports.
mkdir -p "$ROOTFS/opt/loveos/bin"
ln -sfn /usr/local/bin/r3i6nos-report "$ROOTFS/opt/loveos/bin/r3i6nos-report"
# The clock (docs/CLOCK.md): restored at boot and saved at shutdown and hourly; the menu's Date and time requests are set by a root helper.
mkdir -p "$ROOTFS/etc/systemd/system/sysinit.target.wants" "$ROOTFS/etc/systemd/system/timers.target.wants"
ln -sfn /etc/systemd/system/r3i6nos-clock.service \
    "$ROOTFS/etc/systemd/system/sysinit.target.wants/r3i6nos-clock.service"
ln -sfn /etc/systemd/system/r3i6nos-clock-save.timer \
    "$ROOTFS/etc/systemd/system/timers.target.wants/r3i6nos-clock-save.timer"
# how the boot went, for the device report (systemctl answers only root: no D-Bus in the image)
ln -sfn /etc/systemd/system/r3i6nos-bootstate.timer \
    "$ROOTFS/etc/systemd/system/timers.target.wants/r3i6nos-bootstate.timer"
ln -sfn /etc/systemd/system/r3i6nos-clock-set.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-clock-set.path"
# Settings > Network and SSH: a path unit that only watches for the menu's request (the helper runs per request, never at boot).
ln -sfn /etc/systemd/system/r3i6nos-net.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-net.path"
# Settings > Data card: a path unit that only watches for the menu's Format request; the helper formats only the card that is not the boot card.
ln -sfn /etc/systemd/system/r3i6nos-format.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-format.path"
# PortMaster runtimes (docs/PORTMASTER.md): a path unit that only watches for the launcher's sudo shim asking to use a runtime; the helper extracts it once.
ln -sfn /etc/systemd/system/r3i6nos-runtimes.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-runtimes.path"
# System packages (docs/PACKAGES-OTA.md): a path unit that only watches for a staged package, and a boot step that undoes an update the menu never
# confirmed. The helper installs nothing the catalog's key (/etc/r3i6nos/packages.pub) did not sign.
ln -sfn /etc/systemd/system/r3i6nos-sysupdate.path \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-sysupdate.path"
ln -sfn /etc/systemd/system/r3i6nos-sysboot.service \
    "$ROOTFS/etc/systemd/system/multi-user.target.wants/r3i6nos-sysboot.service"
# SSH is off until a person starts it in Settings, and every card makes its own host keys then (not the build's, which every card would share).
rm -f "$ROOTFS"/etc/systemd/system/multi-user.target.wants/{ssh,sshd}.service "$ROOTFS"/etc/systemd/system/sshd.service \
    "$ROOTFS"/etc/systemd/system/sockets.target.wants/ssh.socket "$ROOTFS"/etc/ssh/ssh_host_*
mkdir -p "$ROOTFS/etc/ssh/sshd_config.d"
# sudo ignores a sudoers file that is not root-owned and 0440 (the overlay copy keeps the builder's owner and mode).
if [ -f "$ROOTFS/etc/sudoers.d/r3i6nos" ]; then
    chmod 0440 "$ROOTFS/etc/sudoers.d/r3i6nos"
    chmod 0750 "$ROOTFS/etc/sudoers.d"   # root-owned (the chown above) and not writable by anyone else: sudo checks both
fi
# The wpasupplicant package enables its own D-Bus wpa_supplicant.service. The image has no D-Bus daemon, so it failed at
# every boot ("Failed to start wpa_supplicant"), and Wi-Fi at boot breaks rule 6 anyway: r3i6nos-net starts
# `wpa_supplicant -B` itself, only when a person joins a network. Unwire it and mask it so nothing pulls it in.
rm -f "$ROOTFS"/etc/systemd/system/multi-user.target.wants/wpa_supplicant.service \
    "$ROOTFS"/etc/systemd/system/dbus-fi.w1.wpa_supplicant1.service
ln -sfn /dev/null "$ROOTFS/etc/systemd/system/wpa_supplicant.service"
ln -sfn /lib/systemd/system/multi-user.target "$ROOTFS/etc/systemd/system/default.target"
for unit in apt-daily.timer apt-daily-upgrade.timer; do
    ln -sfn /dev/null "$ROOTFS/etc/systemd/system/$unit"
done

echo "[*] Trimming (licence texts stay: redistribution needs them)..."
rm -rf "$ROOTFS"/usr/share/{man,info,lintian}
if [ -d "$ROOTFS/usr/share/doc" ]; then
    find "$ROOTFS/usr/share/doc" -type f ! -name copyright -delete
    find "$ROOTFS/usr/share/doc" -mindepth 1 -type d -empty -delete
fi

echo "[*] Configured: $ROOTFS"
