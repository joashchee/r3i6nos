#!/bin/bash
# configure_rootfs.sh against a fake rootfs, and the session loop against fakes.
set -eu
cd "$(dirname "$0")/.."

T="$(mktemp -d "${TMPDIR:-/tmp}/r3i6nos.XXXXXX")"
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

# --- configure_rootfs.sh
R="$T/rootfs"
mkdir -p "$R/usr/share/doc/foo" "$R/usr/share/man/man1"
touch "$R/usr/share/doc/foo/copyright" "$R/usr/share/doc/foo/changelog.gz" "$R/usr/share/man/man1/x.1"
mkdir -p "$T/love/11.5/bin" "$T/love/notaruntime"
printf '#!/bin/sh\n' > "$T/love/11.5/bin/love"; chmod +x "$T/love/11.5/bin/love"
mkdir -p "$T/native"; printf 'not a real deb' > "$T/native/IO_Checker_Native.deb"
# What the openssh-server package leaves in a fresh rootfs: an enabled service and the build's own host keys.
mkdir -p "$R/etc/systemd/system/multi-user.target.wants" "$R/etc/systemd/system/sockets.target.wants" "$R/etc/ssh"
ln -s /lib/systemd/system/ssh.service "$R/etc/systemd/system/multi-user.target.wants/ssh.service"
ln -s /lib/systemd/system/ssh.service "$R/etc/systemd/system/sshd.service"
ln -s /lib/systemd/system/ssh.socket "$R/etc/systemd/system/sockets.target.wants/ssh.socket"
# And what wpasupplicant leaves: its D-Bus service enabled (it failed at every boot: no D-Bus daemon in the image).
ln -s /lib/systemd/system/wpa_supplicant.service "$R/etc/systemd/system/multi-user.target.wants/wpa_supplicant.service"
ln -s /lib/systemd/system/wpa_supplicant.service "$R/etc/systemd/system/dbus-fi.w1.wpa_supplicant1.service"
touch "$R/etc/ssh/ssh_host_ed25519_key" "$R/etc/ssh/ssh_host_ed25519_key.pub" "$R/etc/ssh/ssh_host_rsa_key" "$R/etc/ssh/sshd_config"
for v in 11.5 12.0; do mkdir -p "$T/loveapps/Love $v"; python3 -I scripts/pack_love.py apps/io-checker-love "$T/loveapps/Love $v/IO_Checker.love" >/dev/null; done
mkdir -p "$T/nttplay"; printf '#!/bin/sh\necho fake nttplay\n' > "$T/nttplay/nttplay"; echo "neumetik abc1234 2026-11-12" > "$T/nttplay/SOURCE"; echo "third-party notice" > "$T/nttplay/NOTICE"
mkdir -p "$T/nttview"; printf '#!/bin/sh\necho fake nttview\n' > "$T/nttview/nttview"; echo "nttview def5678 2026-12-02" > "$T/nttview/SOURCE"; echo "RECOIL MIT" > "$T/nttview/NOTICE"
export R3I6NOS_NTTVIEW_BUILD="$T/nttview"
mkdir -p "$T/ffmpeg"; printf '#!/bin/sh\necho fake ffmpeg\n' > "$T/ffmpeg/ffmpeg"
R3I6NOS_LOVE_BUILD="$T/love" R3I6NOS_NATIVE_BUILD="$T/native" R3I6NOS_LOVE_APPS_BUILD="$T/loveapps" R3I6NOS_FFMPEG_BUILD="$T/ffmpeg" R3I6NOS_NTTPLAY_BUILD="$T/nttplay" scripts/configure_rootfs.sh "$R" >/dev/null

[ -x "$R/opt/love/11.5/bin/love" ]              || fail "LÖVE 11.5 not installed"
[ -x "$R/usr/bin/ffmpeg" ]                      || fail "the minimal ffmpeg is not installed executable"
[ "$("$R/usr/bin/ffmpeg")" = "fake ffmpeg" ]    || fail "the installed ffmpeg is not the one built"
# it is GPL, so what the licence asks ships with it, and survives the trim of /usr/share/doc
[ -f "$R/usr/share/doc/ffmpeg-min/copyright" ]  || fail "ffmpeg's copyright file was trimmed away or never written"
grep -q 'General Public License' "$R/usr/share/doc/ffmpeg-min/copyright" || fail "ffmpeg's copyright file does not name its licence"
[ "$("$R/usr/bin/nttview")" = "fake nttview" ]   || fail "the installed nttview is not the one built"
grep -q 'def5678' "$R/usr/share/doc/nttview/copyright" || fail "nttview's copyright file does not name its commit"
grep -q 'source code stays proprietary' "$R/usr/share/doc/nttview/copyright" || fail "nttview's copyright file does not keep the source proprietary"
grep -q 'RECOIL MIT' "$R/usr/share/nttview/NOTICE" || fail "RECOIL's notice is not in the image"
for f in nttview-report nttview-demo; do
    [ -x "$R/usr/bin/$f" ]                        || fail "$f is not installed executable (rules 9 and 11)"
    [ -L "$R/opt/loveos/bin/$f" ]                 || fail "$f is not linked into the tools folder"
done
for f in commands.txt NOTICE-font samples/spectrum.scr samples/koala.koa samples/amiga.iff; do [ -s "$R/usr/share/nttview/$f" ] || fail "nttview's $f is not in the image"; done
grep -q '^APP = "nttview"' "$R/usr/bin/nttview-demo" || fail "nttview-demo has no baked app name"
[ -x "$R/usr/bin/nttplay" ]                      || fail "nttplay is not installed executable"
[ "$("$R/usr/bin/nttplay")" = "fake nttplay" ]   || fail "the installed nttplay is not the one built"
grep -q 'abc1234' "$R/usr/share/doc/nttplay/copyright" || fail "nttplay's copyright file (kept by the doc trim) does not name the Neumetik commit"
grep -q 'free of charge, the right to use this program on the R36S' "$R/usr/share/doc/nttplay/copyright" || fail "nttplay's copyright file does not carry the ansiapps R36S grant"
grep -q 'source code stays proprietary' "$R/usr/share/doc/nttplay/copyright" || fail "nttplay's copyright file does not keep the source proprietary"
[ -s "$R/usr/share/nttplay/NOTICE" ] || fail "nttplay's third-party NOTICE is not in the image"
for f in nttplay-report nttplay-demo; do
    [ -x "$R/usr/bin/$f" ]                        || fail "$f is not installed executable (rules 9 and 11)"
    [ -L "$R/opt/loveos/bin/$f" ]                 || fail "$f is not linked into the tools folder, so Settings cannot list it"
done
[ -s "$R/usr/share/nttplay/commands.txt" ]        || fail "nttplay's commands.txt is not in the image"
grep -q 'SIL OPEN FONT LICENSE' "$R/usr/share/nttplay/NOTICE-font" || fail "the font's credit does not travel with nttplay-demo"
grep -q '^APP = "nttplay"' "$R/usr/bin/nttplay-demo" || fail "nttplay-demo has no baked app name (the menu reads it)"
for f in NOTICE build.sh README.md; do [ -s "$R/usr/share/ffmpeg-min/$f" ] || fail "ffmpeg's $f (the source offer) is not in the image"; done
grep -q 'f4fa066278f7a47feab316fef905f4db0d5e9b589451949740f83972b30901bd' "$R/usr/share/ffmpeg-min/NOTICE" || fail "NOTICE does not give the ffmpeg source's hash"
if [ -f /usr/share/common-licenses/GPL-2 ]; then [ -s "$R/usr/share/ffmpeg-min/GPL-2" ] || fail "the GPL text is not in the image"; fi
[ ! -e "$R/opt/love/notaruntime" ]              || fail "a folder without bin/love was installed"
[ -x "$R/usr/local/bin/run_app.sh" ]            || fail "run_app.sh not installed executable"
[ -x "$R/usr/local/bin/loveos-session" ]        || fail "loveos-session not installed executable"
[ -x "$R/usr/local/bin/r3i6nos-battery" ]       || fail "r3i6nos-battery not installed executable"
[ -f "$R/opt/loveos/menu/battery.lua" ]         || fail "the menu's battery module not installed"
[ -f "$R/opt/loveos/menu/main.lua" ]            || fail "menu not installed"
[ -f "$R/opt/loveos/theme/r3i6nos_ansiapps.lua" ] || fail "theme not installed"
[ -f "$R/opt/loveos/theme/font/ansiapps-mono/ansiapps_cp437.lua" ]        || fail "theme font data not installed"
[ -f "$R/opt/loveos/theme/font/ansiapps-mono/OFL.txt" ]                   || fail "the font's licence must ship with the theme"
[ -f "$R/opt/loveos/theme/font/ansiapps-mono/README.txt" ]                || fail "ANSIapps Mono's credit must ship with it"
[ -f "$R/opt/loveos/theme/font/ansiapps-mono/ansiapps_mono10x20.lua" ]    || fail "ANSIapps Mono's Lua table must ship with the theme"
[ -f "$R/opt/loveos/test-files/MANIFEST.tsv" ] || fail "the test corpus is not on the boot disk"
[ -f "$R/opt/loveos/test-files/README.md" ]    || fail "the test corpus's README is not on the boot disk"
for f in $(cd corpus/files && find . -type f | sed 's|^\./||'); do cmp -s "corpus/files/$f" "$R/opt/loveos/test-files/$f" || fail "test corpus file not installed: $f"; done
[ -f "$R/opt/loveos/test-files/music/midi/midi.mid" ] || fail "the corpus's sub-folders are not on the boot disk (midi)"
[ -f "$R/opt/loveos/test-files/video/clip.mp4" ] || fail "the corpus's sub-folders are not on the boot disk (video)"
[ "$(cat "$R/etc/hostname")" = r3i6nos ]        || fail "hostname"
# the games cards are mounted by role, not by label (docs/STORAGE.md): no fstab line, the service enabled, the session waits for it
! grep -q 'EASYROMS' "$R/etc/fstab"             || fail "fstab still mounts a card by the EASYROMS label (two cards race for /roms)"
grep -q 'LABEL=BOOT .*nofail' "$R/etc/fstab"    || fail "fstab BOOT nofail"
[ -x "$R/usr/local/bin/r3i6nos-cards" ]         || fail "r3i6nos-cards not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-cards.service" ] || fail "r3i6nos-cards.service not enabled"
grep -q '^ExecStart=/usr/local/bin/r3i6nos-cards mount$' "$R/etc/systemd/system/r3i6nos-cards.service" || fail "the cards unit runs the wrong command"
grep -q '^After=.*r3i6nos-cards.service' "$R/etc/systemd/system/loveos.service" || fail "the session does not wait for the cards"
[ -x "$R/usr/local/bin/r3i6nos-setup" ]         || fail "r3i6nos-setup not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-tidy.service" ] || fail "r3i6nos-tidy.service not enabled (no housekeeping on the cards)"
grep -q '^After=.*r3i6nos-cards.service' "$R/etc/systemd/system/r3i6nos-tidy.service" || fail "the tidy unit does not wait for the cards"
if grep -q '^Before=.*loveos.service' "$R/etc/systemd/system/r3i6nos-tidy.service"; then fail "the tidy unit holds the menu back"; fi
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-setup.service" ] || fail "r3i6nos-setup.service not enabled"
grep -q '^Before=.*r3i6nos-cards.service' "$R/etc/systemd/system/r3i6nos-setup.service" || fail "the setup unit does not run before the cards are mounted"
grep -q '^Before=.*loveos.service' "$R/etc/systemd/system/r3i6nos-setup.service" || fail "the setup unit does not run before the menu"
[ ! -e "$R/opt/libmali" ] || fail "the public image must not contain the Mali driver (rule 2)"
[ -x "$R/usr/local/bin/r3i6nos-sound" ]         || fail "r3i6nos-sound not installed executable"
[ -x "$R/usr/local/bin/r3i6nos-hotplug" ]       || fail "r3i6nos-hotplug not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-hotplug.service" ] || fail "r3i6nos-hotplug.service not enabled (no plug-in toast)"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-sound.service" ] || fail "r3i6nos-sound.service not enabled (no app would be heard)"
[ -x "$R/usr/local/bin/r3i6nos-persist" ] || fail "r3i6nos-persist not installed executable (saved settings could never go on the data card)"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-persist.service" ] || fail "r3i6nos-persist.service not enabled (the saved settings are not restored at boot)"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-persist.path" ] || fail "r3i6nos-persist.path not enabled (a changed Wi-Fi network is not saved to the data card)"
grep -q '^Before=r3i6nos-sound.service loveos.service' "$R/etc/systemd/system/r3i6nos-persist.service" || fail "the settings are not restored before the sound service and the menu"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-sysupdate.path" ] || fail "r3i6nos-sysupdate.path not enabled (a signed system package could never be installed)"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-sysboot.service" ] || fail "r3i6nos-sysboot.service not enabled (a bad system update would never be undone)"
grep -q '^SYSTEM_VERSION=[0-9]' "$R/etc/r3i6nos-release" || fail "the release file has no SYSTEM_VERSION"
grep -q '^r3i6nos-system [0-9]' "$R/var/lib/r3i6nos/system-packages" || fail "the image does not record the system package's baseline version"
grep -q '^Before=loveos.service' "$R/etc/systemd/system/r3i6nos-sound.service" || fail "the speaker is not turned on before the menu"
[ -x "$R/usr/local/bin/r3i6nos-clock" ]         || fail "r3i6nos-clock not installed executable"
[ -L "$R/etc/systemd/system/sysinit.target.wants/r3i6nos-clock.service" ] || fail "the clock is not restored at boot"
[ -L "$R/etc/systemd/system/timers.target.wants/r3i6nos-clock-save.timer" ] || fail "the clock is not saved hourly"
[ -L "$R/etc/systemd/system/timers.target.wants/r3i6nos-bootstate.timer" ] || fail "the boot state is not written for the report"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-clock-set.path" ] || fail "the menu's Date and time requests are not watched"
[ -f "$R/opt/loveos/menu/clock.lua" ]           || fail "the menu's Date and time dialog is missing"
[ -x "$R/usr/local/bin/r3i6nos-runtimes" ]      || fail "r3i6nos-runtimes not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-runtimes.path" ] || fail "a port's request for a runtime is not watched"
[ -x "$R/usr/local/bin/r3i6nos-format" ]        || fail "r3i6nos-format not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-format.path" ] || fail "the menu's Data card format requests are not watched"
[ -f "$R/opt/loveos/menu/datacard.lua" ]        || fail "the menu's Data card dialog is missing"
grep -q '^ExecStartPre=-/usr/local/bin/r3i6nos-format finish' "$R/etc/systemd/system/r3i6nos-cards.service" || fail "a format that needed a restart is not finished before the cards are mounted"
! grep -q 'roms.mount' "$R/etc/systemd/system/loveos.service" || fail "the session still waits for a roms.mount that no longer exists"
[ -d "$R/roms" ]                                || fail "mount point /roms missing"
[ -d "$R/roms2" ]                               || fail "mount point /roms2 missing"
[ "$(readlink "$R/opt/loveos/bin/r3i6nos-report")" = /usr/local/bin/r3i6nos-report ] || fail "the system report is not linked into the reports folder"
[ -x "$R/usr/local/bin/r3i6nos-report" ]        || fail "r3i6nos-report not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/loveos.service" ] || fail "unit not enabled"
# run_app.sh's default pad mapping carries the measured layout (docs/hardware-findings.md): buttons, not a hat
# ... under the GUID read from the unit (KlamANSI's device report, 2026-11-09), with and without the name's CRC; and it reaches SDL as two lines
C="$(bash -c 'unset SDL_GAMECONTROLLERCONFIG; eval "$(sed -n "/^R36S_PAD=/,/}\"\$/p" overlay/usr/local/bin/run_app.sh)"; printf %s "$SDL_GAMECONTROLLERCONFIG"')"
M="$C"
[ "$(printf '%s\n' "$C" | grep -c '^1900bb3e4b4800000011000000010000,R36S GO-Super Gamepad,a:b1,')" = 1 ] || fail "run_app.sh mapping lacks the unit's GUID"
[ "$(printf '%s\n' "$C" | grep -c '^190000004b4800000011000000010000,R36S GO-Super Gamepad,a:b1,')" = 1 ] || fail "run_app.sh mapping lacks the CRC-less GUID"
case "$C" in *03000000341200006048*) fail "run_app.sh still has the spec's guessed GUID" ;; esac
for tok in a:b1 b:b0 x:b2 y:b3 leftshoulder:b4 rightshoulder:b5 lefttrigger:b6 righttrigger:b7 dpup:b8 dpdown:b9 dpleft:b10 dpright:b11 back:b12 start:b13 leftstick:b14 rightstick:b15 leftx:a0 lefty:a1 rightx:a2 righty:a3; do
    case ",$M" in *",$tok,"*) ;; *) fail "run_app.sh mapping lacks $tok" ;; esac
done
case "$M" in *h0.*) fail "run_app.sh mapping still has a hat D-pad" ;; esac

# default apps: only native debs; no LÖVE app is in the image (the folders stay, empty, for the card's games)
[ -z "$(find "$R/opt/loveos/defaults/Love 11.5" "$R/opt/loveos/defaults/Love 12.0" -type f 2>/dev/null)" ] || fail "a LÖVE app is in the image defaults"
[ -f "$R/opt/loveos/defaults/native_deb/IO_Checker_Native.deb" ] || fail "default native deb not installed"
[ "$(find "$R/opt/loveos/defaults" -type f ! -perm -444 | wc -l | tr -d ' ')" = 0 ] || fail "defaults must be world-readable"
R2="$T/rootfs-no-native"; mkdir -p "$R2"
R3I6NOS_LOVE_BUILD="$T/love" R3I6NOS_NATIVE_BUILD="$T/nothing-here" R3I6NOS_LOVE_APPS_BUILD="$T/nothing-here" R3I6NOS_FFMPEG_BUILD="$T/nothing-here" R3I6NOS_ALLOW_NO_NTTPLAY=1 R3I6NOS_NTTPLAY_BUILD="$T/nothing-here" R3I6NOS_ALLOW_NO_NTTVIEW=1 R3I6NOS_NTTVIEW_BUILD="$T/nothing-here" scripts/configure_rootfs.sh "$R2" >/dev/null 2>"$T/warn.txt" \
    || fail "a missing native app must be a warning, not an error"
grep -q 'No native default app' "$T/warn.txt" || fail "no warning when the native app is missing"
if grep -q 'No LÖVE default app' "$T/warn.txt"; then fail "the image still expects a LÖVE app"; fi
grep -q 'No minimal ffmpeg' "$T/warn.txt"   || fail "no warning when ffmpeg is missing"
grep -q 'No nttplay' "$T/warn.txt"          || fail "no warning when nttplay is missing"
grep -q 'No nttview' "$T/warn.txt"          || fail "no warning when nttview is missing"
[ ! -e "$R2/usr/bin/nttview" ] || fail "phantom nttview without a binary"
[ ! -e "$R2/usr/share/nttview" ] || fail "phantom nttview files without a binary"
R5="$T/rootfs-no-nttview"; mkdir -p "$R5"
if R3I6NOS_LOVE_BUILD="$T/love" R3I6NOS_NATIVE_BUILD="$T/native" R3I6NOS_LOVE_APPS_BUILD="$T/loveapps" R3I6NOS_FFMPEG_BUILD="$T/ffmpeg" R3I6NOS_NTTPLAY_BUILD="$T/nttplay" R3I6NOS_NTTVIEW_BUILD="$T/nothing-here" scripts/configure_rootfs.sh "$R5" >/dev/null 2>"$T/err5.txt"; then
    fail "a missing nttview must stop configure_rootfs.sh"
fi
grep -q 'No nttview' "$T/err5.txt" || fail "the error does not say nttview is missing"
# Without the escape hatch a missing nttplay stops the build: an image that cannot play MIDI or tracker music must not be made by mistake (0.2.0 shipped one).
R4="$T/rootfs-no-nttplay"; mkdir -p "$R4"
if env -u R3I6NOS_ALLOW_NO_NTTPLAY R3I6NOS_LOVE_BUILD="$T/love" R3I6NOS_NATIVE_BUILD="$T/native" R3I6NOS_LOVE_APPS_BUILD="$T/loveapps" R3I6NOS_FFMPEG_BUILD="$T/ffmpeg" R3I6NOS_NTTPLAY_BUILD="$T/nothing-here" scripts/configure_rootfs.sh "$R4" >/dev/null 2>"$T/err4.txt"; then
    fail "a missing nttplay must stop configure_rootfs.sh"
fi
grep -q 'No nttplay' "$T/err4.txt" || fail "the error does not say nttplay is missing"
[ ! -e "$R2/usr/bin/nttplay" ] || fail "phantom nttplay without a binary"
[ ! -e "$R2/usr/share/doc/nttplay" ] || fail "phantom nttplay copyright without a binary"
[ ! -e "$R2/usr/share/nttplay" ] || fail "phantom nttplay NOTICE without a binary"
[ ! -e "$R2/usr/bin/ffmpeg" ] || fail "phantom ffmpeg without a binary"
[ ! -e "$R2/usr/share/ffmpeg-min" ] || fail "phantom ffmpeg licence files without a binary"
[ ! -e "$R2/opt/loveos/defaults/native_deb/IO_Checker_Native.deb" ] || fail "phantom native deb"
[ -x "$R/usr/local/bin/r3i6nos-bootlog" ]        || fail "r3i6nos-bootlog not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-bootlog.service" ] || fail "bootlog unit not enabled"
grep -q '^ConditionPathExists=/boot/r3i6nos-bootlog' overlay/etc/systemd/system/r3i6nos-bootlog.service \
    || fail "bootlog must stay opt-in"

# bootlog writes its file (delays 0 so the test is instant); nothing else on the card
b="$(mktemp -d "${TMPDIR:-/tmp}/bootlog.XXXXXX")"
R3I6NOS_BOOTLOG_OUT="$b/log.txt" R3I6NOS_BOOTLOG_DELAYS="0 0" overlay/usr/local/bin/r3i6nos-bootlog \
    || fail "bootlog exited non-zero"
grep -q '===== cmdline =====' "$b/log.txt" || fail "bootlog wrote no cmdline section"
[ ! -e "$b/log.txt.tmp" ] || fail "bootlog left its temp file"
rm -rf "$b"
[ -f "$R/usr/share/doc/foo/copyright" ]         || fail "copyright was trimmed"
[ ! -e "$R/usr/share/doc/foo/changelog.gz" ]    || fail "doc not trimmed"
[ ! -e "$R/usr/share/man" ]                     || fail "man not trimmed"

# Running it twice must give the same tree (no nested menu/menu or love/11.5/11.5).
# The same fake builds as the first run (not the repository's build/, which CI does not have: a missing nttplay is an error).
R3I6NOS_LOVE_BUILD="$T/love" R3I6NOS_NATIVE_BUILD="$T/native" R3I6NOS_LOVE_APPS_BUILD="$T/loveapps" R3I6NOS_FFMPEG_BUILD="$T/ffmpeg" R3I6NOS_NTTPLAY_BUILD="$T/nttplay" scripts/configure_rootfs.sh "$R" >/dev/null
[ ! -e "$R/opt/love/11.5/11.5" ] || fail "second run nested the runtime"
[ ! -e "$R/opt/loveos/menu/menu" ] || fail "second run nested the menu"

# --- unit file names things that exist in the overlay
exec_start="$(sed -n 's/^ExecStart=//p' overlay/etc/systemd/system/loveos.service)"
[ -x "overlay$exec_start" ] || fail "ExecStart $exec_start is not in the overlay"

# Settings > Network and SSH: the helper and its two units are installed, only the watcher is enabled, and SSH is off with no shared host keys
[ -x "$R/usr/local/bin/r3i6nos-net" ]                || fail "r3i6nos-net not installed executable"
[ -L "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-net.path" ] || fail "the net path unit is not enabled"
[ ! -e "$R/etc/systemd/system/multi-user.target.wants/r3i6nos-net.service" ] || fail "the helper service must not be wanted by a target (rule 6: nothing at boot)"
grep -q '^KillMode=process$' "$R/etc/systemd/system/r3i6nos-net.service" || fail "r3i6nos-net.service lets systemd kill wpa_supplicant when the helper exits (Wi-Fi dropped 3 s after joining)"
grep -q '^PathExists=/run/loveos/net/request' "$R/etc/systemd/system/r3i6nos-net.path" || fail "the path unit watches the wrong file"
! grep -q '^\[Install\]' "$R/etc/systemd/system/r3i6nos-net.service" || fail "the helper service must have no [Install]"
[ ! -e "$R/etc/systemd/system/multi-user.target.wants/ssh.service" ] || fail "ssh.service is enabled at boot"
[ ! -e "$R/etc/systemd/system/sshd.service" ] || fail "the sshd alias is still there"
[ ! -e "$R/etc/systemd/system/sockets.target.wants/ssh.socket" ] || fail "ssh.socket is still wired to start"
[ "$(stat -c %a "$R/etc/sudoers.d/r3i6nos" 2>/dev/null || stat -f %Lp "$R/etc/sudoers.d/r3i6nos")" = 440 ] || fail "the sudoers file is not 0440 (sudo would ignore it)"
# As root (a real build, or Debian under Docker with the overlay chowned to some other uid) nothing the overlay brought may keep the
# checkout's owner: sudo refuses a sudoers.d that root does not own, which is what shipped on 2026-11-15 (the CI runner's uid 1001).
if [ "$(id -u)" -eq 0 ]; then
    for path in . etc etc/sudoers.d etc/sudoers.d/r3i6nos usr/local/bin etc/modprobe.d; do
        [ "$(stat -c %u "$R/$path")" = 0 ] || fail "$path is not owned by root (uid $(stat -c %u "$R/$path")): the overlay's owner leaked into the image"
    done
fi
grep -q '^blacklist r8188eu$' "$R/etc/modprobe.d/r3i6nos-wifi.conf" || fail "the staging r8188eu (wext only, no scan with iw) is not blacklisted"
! grep -v '^#' "$R/etc/sudoers.d/r3i6nos" | grep -q NOPASSWD || fail "sudo must ask for the password: every app runs as that user"
[ -z "$(ls "$R"/etc/ssh/ssh_host_* 2>/dev/null)" ] || fail "host keys from the build are in the image: every card would share them"
[ -f "$R/etc/ssh/sshd_config" ] || fail "sshd_config was removed along with the host keys"
[ -d "$R/etc/ssh/sshd_config.d" ] || fail "the sshd drop-in folder is missing"
[ ! -e "$R/etc/systemd/system/multi-user.target.wants/wpa_supplicant.service" ] || fail "wpa_supplicant.service is enabled at boot"
if [ -e "$R/etc/systemd/system/dbus-fi.w1.wpa_supplicant1.service" ] || [ -L "$R/etc/systemd/system/dbus-fi.w1.wpa_supplicant1.service" ]; then
    fail "the wpa_supplicant D-Bus alias is still there"
fi
[ "$(readlink "$R/etc/systemd/system/wpa_supplicant.service")" = /dev/null ] || fail "wpa_supplicant.service is not masked"
# Settings > About: the build says what it is, and the helper that shows it is installed
grep -qx "VERSION=$(tr -d '[:space:]' < VERSION)" "$R/etc/r3i6nos-release" || fail "r3i6nos-release has the wrong VERSION"
grep -Eq '^COMMIT=([0-9a-f]{40}|unknown)$' "$R/etc/r3i6nos-release" || fail "r3i6nos-release has no COMMIT"
grep -qx 'REPO=joashchee/r3i6nos' "$R/etc/r3i6nos-release" || fail "r3i6nos-release names no repository"
grep -Eq '^MODIFIED=[01]$' "$R/etc/r3i6nos-release" || fail "r3i6nos-release has no MODIFIED"
[ -x "$R/usr/local/bin/r3i6nos-about" ] || fail "r3i6nos-about not installed executable"
R3I6NOS_ETC="$R/etc" python3 -I "$R/usr/local/bin/r3i6nos-about" info | grep -q "r3i6nos $(tr -d '[:space:]' < VERSION)" || fail "r3i6nos-about info does not read the build's version"

# --- loveos-session: menu picks, run_app gets the type and target, then exits (ONCE)
cat > "$T/menu" <<EOF
#!/bin/bash
printf 'love115\t/roms/Love 11.5/a game.love\n' > "\$R3I6NOS_NEXT"
printf '%s|%s\n' "\${LD_LIBRARY_PATH:-}" "\${LOVE_GRAPHICS_USE_OPENGLES:-}" > "$T/env"
EOF
cat > "$T/run_app" <<EOF
#!/bin/bash
printf '%s|%s\n' "\$1" "\$2" > "$T/got"
EOF
printf '#!/bin/bash\nexit 0\n' > "$T/watcher"
chmod +x "$T/menu" "$T/run_app" "$T/watcher"

R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu" \
R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" \
    overlay/usr/local/bin/loveos-session
[ "$(cat "$T/got")" = 'love115|/roms/Love 11.5/a game.love' ] || fail "session passed: $(cat "$T/got")"
[ -d "$T/run/net" ] || fail "the session did not make the folder Settings > Network leaves its requests in"
[ "$(cat "$T/env")" = '|' ] || fail "no GPU dir, yet the session set GPU env: $(cat "$T/env")"

# Packages waiting (rule 18, ROADMAP section 41 step 9): the watcher says "pending", so the session leaves it to the menu's splash (R3I6NOS_MENU_WATCH) and
# does not run it; with nothing waiting (or a watcher that says nothing, as above) the session runs it itself and sets no variable.
cat > "$T/watcher_pending" <<EOF
#!/bin/bash
if [ "\${1:-}" = --pending ]; then echo pending; else echo ran >> "$T/watcher_ran"; fi
EOF
cat > "$T/menu_watch" <<EOF
#!/bin/bash
printf 'love115\t/x.love\n' > "\$R3I6NOS_NEXT"
printf '%s' "\${R3I6NOS_MENU_WATCH:-unset}" > "$T/menu_watch_env"
EOF
chmod +x "$T/watcher_pending" "$T/menu_watch"
rm -f "$T/watcher_ran"
R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu_watch" R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher_pending" \
    overlay/usr/local/bin/loveos-session
[ "$(cat "$T/menu_watch_env")" = "$T/watcher_pending" ] || fail "packages waiting: the menu was not given the watcher: $(cat "$T/menu_watch_env")"
[ ! -e "$T/watcher_ran" ] || fail "packages waiting: the session ran the watcher itself"
R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu_watch" R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" \
    overlay/usr/local/bin/loveos-session
[ "$(cat "$T/menu_watch_env")" = unset ] || fail "nothing waiting: the menu was given the watcher"

# Battery history: a sample at the session start, around each app (with the app's name), every interval while it runs, and at shutdown.
printf '#!/bin/bash\necho "$*" >> "%s/bat"\n' "$T" > "$T/battery"; chmod +x "$T/battery"
cat > "$T/run_slow" <<EOF
#!/bin/bash
printf '%s|%s\n' "\$1" "\$2" > "$T/got"
sleep 2.5
EOF
chmod +x "$T/run_slow"
rm -f "$T/bat"
R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu" R3I6NOS_RUN_APP="$T/run_slow" R3I6NOS_WATCHER="$T/watcher" \
R3I6NOS_BATTERY="$T/battery" R3I6NOS_BATTERY_INTERVAL=1 overlay/usr/local/bin/loveos-session
[ "$(sed -n 1p "$T/bat")" = "sample session" ]                    || fail "no session sample first: $(cat "$T/bat")"
[ "$(sed -n 2p "$T/bat")" = "sample app-start a game" ]           || fail "no app-start sample with the app's name: $(cat "$T/bat")"
[ "$(grep -c '^sample tick a game$' "$T/bat")" -ge 1 ]            || fail "no tick while the app ran: $(cat "$T/bat")"
[ "$(tail -n 1 "$T/bat")" = "sample app-end a game" ]             || fail "the last sample is not the app-end: $(cat "$T/bat")"
sleep 1.2
[ "$(tail -n 1 "$T/bat")" = "sample app-end a game" ]             || fail "the ticker kept sampling after the app ended: $(cat "$T/bat")"
# a missing or failing sampler never stops a game
printf '#!/bin/bash\nexit 1\n' > "$T/battery_bad"; chmod +x "$T/battery_bad"
rm -f "$T/got"
R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu" R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" \
R3I6NOS_BATTERY="$T/battery_bad" overlay/usr/local/bin/loveos-session
[ -e "$T/got" ] || fail "a failing battery sampler stopped the app from starting"
rm -f "$T/got"
R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu" R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" \
R3I6NOS_BATTERY="$T/nonexistent" overlay/usr/local/bin/loveos-session
[ -e "$T/got" ] || fail "a missing battery sampler stopped the app from starting"

# With the Mali blob dir present: it goes first on LD_LIBRARY_PATH and LÖVE is told to use GLES.
mkdir -p "$T/libmali"
LD_LIBRARY_PATH=/other R3I6NOS_ONCE=1 R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu" \
R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" R3I6NOS_GPU_DIR="$T/libmali" \
    overlay/usr/local/bin/loveos-session
[ "$(cat "$T/env")" = "$T/libmali:/other|1" ] || fail "GPU env wrong: $(cat "$T/env")"

# Settings > Shutdown: the menu asks for "system<TAB>poweroff"; the session leaves the flag, exits
# (even without ONCE), and runs no app; r3i6nos-poweroff acts on the flag once, and only on it.
cat > "$T/menu_off" <<EOF2
#!/bin/bash
printf 'system\tpoweroff\n' > "\$R3I6NOS_NEXT"
EOF2
chmod +x "$T/menu_off"
rm -f "$T/got" "$T/run/poweroff" "$T/bat"
env R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu_off" R3I6NOS_BATTERY="$T/battery" \
R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" overlay/usr/local/bin/loveos-session &
sess=$!
( sleep 10; kill "$sess" 2>/dev/null ) &
wd=$!
wait "$sess" || fail "session did not exit 0 on a poweroff request"
kill "$wd" 2>/dev/null
[ -e "$T/run/poweroff" ] || fail "no poweroff flag left"
[ "$(tail -n 1 "$T/bat")" = "sample shutdown" ] || fail "no shutdown sample before the power-off: $(cat "$T/bat")"
[ ! -e "$T/got" ] || fail "a poweroff request ran an app"
printf '#!/bin/bash\necho "$*" > "%s/ctl"\n' "$T" > "$T/systemctl"; chmod +x "$T/systemctl"
R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_SYSTEMCTL="$T/systemctl" overlay/usr/local/bin/r3i6nos-poweroff
[ "$(cat "$T/ctl")" = "--no-block poweroff" ] || fail "poweroff ran: $(cat "$T/ctl" 2>/dev/null)"
[ ! -e "$T/run/poweroff" ] || fail "flag not consumed"
rm -f "$T/ctl"
R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_SYSTEMCTL="$T/systemctl" overlay/usr/local/bin/r3i6nos-poweroff
[ ! -e "$T/ctl" ] || fail "powered off without the flag"
# Settings > Data card can ask for a restart: "system<TAB>reboot" leaves the reboot flag (and not the poweroff one), and r3i6nos-poweroff reboots on it.
cat > "$T/menu_reboot" <<EOF3
#!/bin/bash
printf 'system\treboot\n' > "\$R3I6NOS_NEXT"
EOF3
chmod +x "$T/menu_reboot"
rm -f "$T/got" "$T/run/poweroff" "$T/run/reboot" "$T/bat" "$T/ctl"
env R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_MENU_LOVE="$T/menu_reboot" R3I6NOS_BATTERY="$T/battery" \
R3I6NOS_RUN_APP="$T/run_app" R3I6NOS_WATCHER="$T/watcher" overlay/usr/local/bin/loveos-session &
sess=$!
( sleep 10; kill "$sess" 2>/dev/null ) &
wd=$!
wait "$sess" || fail "session did not exit 0 on a reboot request"
kill "$wd" 2>/dev/null
[ -e "$T/run/reboot" ] || fail "no reboot flag left"
[ ! -e "$T/run/poweroff" ] || fail "a reboot request left the poweroff flag"
[ ! -e "$T/got" ] || fail "a reboot request ran an app"
R3I6NOS_NEXT_DIR="$T/run" R3I6NOS_SYSTEMCTL="$T/systemctl" overlay/usr/local/bin/r3i6nos-poweroff
[ "$(cat "$T/ctl")" = "--no-block reboot" ] || fail "reboot ran: $(cat "$T/ctl" 2>/dev/null)"
[ ! -e "$T/run/reboot" ] || fail "reboot flag not consumed"
grep -q '^ExecStopPost=+/usr/local/bin/r3i6nos-poweroff' overlay/etc/systemd/system/loveos.service || fail "unit lacks ExecStopPost"
grep -q '^StateDirectory=r3i6nos-battery' overlay/etc/systemd/system/loveos.service || fail "unit has no state folder for the battery history"
grep -q '^Restart=on-failure' overlay/etc/systemd/system/loveos.service || fail "unit would restart after a clean shutdown exit"
# the audio threads' real-time priority (docs/SOUND.md): the limit is the unit's, in [Service], and nothing between the unit and an app may change it
# (tests/test_rtprio_docker.sh runs the chain)
[ "$(sed -n '/^\[Service\]/,/^\[Install\]/p' overlay/etc/systemd/system/loveos.service | grep -c '^LimitRTPRIO=20$')" = 1 ] || fail "the session unit has no LimitRTPRIO=20 under [Service]"
grep -q '^LimitRTPRIO=20$' "$R/etc/systemd/system/loveos.service" || fail "the image's session unit has no real-time priority limit"
if grep -nE '(ulimit|prlimit|setpriv|systemd-run|runuser|sudo -u)[[:space:]]' overlay/usr/local/bin/loveos-session overlay/usr/local/bin/run_app.sh | grep -v '^[^:]*:[0-9]*:[[:space:]]*#'; then
    fail "something on the way from the session to an app changes its limits or leaves the session"
fi

echo "configure_rootfs and session: ok"
