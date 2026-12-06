#!/bin/bash
# run_app.sh - launch a LÖVE game or a native app on the R36S.
# Usage: run_app.sh [love115|love120|native|port|pyxel|renpy|solarus|ags|godot|dos] <path_to_game_or_binary_or_port_script>

set -u

# Command-line tools installed from native_deb (deb_watcher.py, a deb with usr/share/r3i6nos/tool) are on PATH for every app, so a LÖVE game's
# os.execute and io.popen, or a native app's system(), find them by name.
export PATH="${R3I6NOS_TOOLS_DIR:-/opt/loveos/bin}:$PATH"

TYPE="${1:-}"
TARGET="${2:-}"

if [ -z "$TYPE" ] || [ -z "$TARGET" ]; then
    echo "Usage: $0 [love115|love120|native|port|pyxel|renpy|solarus|ags|godot|dos] <path_to_target>" >&2
    exit 1
fi

if [ ! -e "$TARGET" ]; then
    echo "run_app.sh: not found: $TARGET" >&2
    exit 1
fi

# KMS/DRM, no X server, no mouse.
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-kmsdrm}"
export SDL_NOMOUSE=1

# Buttons and axes are MEASURED (input checker on a real R36S, 2026-11-07; docs/hardware-findings.md "Input layout"), 0-based as SDL
# counts: B 0, A 1, X 2, Y 3, L1-R2 4-7, D-pad 8-11 (buttons, not a hat), Select 12, Start 13, L3 14, R3 15, Fn 16; axes 0-3.
# GUID READ from the unit (KlamANSI's device report, 2026-11-09): SDL 2.26.5 calls the pad "GO-Super Gamepad",
# 1900bb3e4b4800000011000000010000 (bus 0x19 host, the name's CRC bb3e, vendor 0x484b, product 0x1100, version 0x0100), 17 buttons,
# 4 axes, 0 hats. SDL's own database maps that pad differently (Select, Start and Fn wrong), and a mapping given here replaces it.
# The second line is the same pad with the CRC zeroed, as SDL before 2.26 builds the GUID (an app bundling an older SDL) and as
# 2.26 falls back to. UNTESTED: that an app using SDL's gamepad API then sees these buttons (the checkers and Commander read raw ones).
R36S_PAD="a:b1,b:b0,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,lefttrigger:b6,righttrigger:b7,dpup:b8,dpdown:b9,dpleft:b10,dpright:b11,back:b12,start:b13,leftstick:b14,rightstick:b15,guide:b16,leftx:a0,lefty:a1,rightx:a2,righty:a3,platform:Linux,"
export SDL_GAMECONTROLLERCONFIG="${SDL_GAMECONTROLLERCONFIG:-1900bb3e4b4800000011000000010000,R36S GO-Super Gamepad,$R36S_PAD
190000004b4800000011000000010000,R36S GO-Super Gamepad,$R36S_PAD}"

KEYS_CFG="${R3I6NOS_KEYS_CFG:-/etc/love_keys.cfg}"
GPTOKEYB_PID=""

start_gptokeyb() {
    # Optional: only when gptokeyb is installed. LÖVE reads the gamepad itself.
    if command -v gptokeyb >/dev/null 2>&1 && [ -f "$KEYS_CFG" ]; then
        gptokeyb "$1" -c "$KEYS_CFG" &
        GPTOKEYB_PID=$!
    fi
}

cleanup() {
    [ -n "$GPTOKEYB_PID" ] && kill "$GPTOKEYB_PID" 2>/dev/null
}
trap cleanup EXIT

run_love() {
    local bin="$1"
    if [ ! -x "$bin" ]; then
        echo "run_app.sh: LÖVE runtime missing: $bin" >&2
        exit 1
    fi
    start_gptokeyb love
    "$bin" "$TARGET"
}

# A game for a game-engine runtime (docs/RUNTIMES.md, ROADMAP section 33): the runtime is a package (r3i6nos-runtime-<engine>) whose command is on PATH. The game runs in
# its own process group, and r3i6nos-portquit ends it when Select+Start are held for 2 seconds, as for a PortMaster port: a Pyxel game has no menu and Ren'Py and
# Solarus quit by their own screens, so a game that hangs or ignores the pad must still leave a way back to the menu.
run_runtime() {
    local cmd="$1" pkg="$2"
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "run_app.sh: $cmd is not installed: put $pkg.deb in native_deb/ on the card (docs/RUNTIMES.md)" >&2
        exit 1
    fi
    local quit="${R3I6NOS_PORTQUIT:-/usr/local/bin/r3i6nos-portquit}"
    if command -v setsid >/dev/null 2>&1 && [ -x "$quit" ]; then
        # The first runs on the unit (2026-11-22): only Pyxel ran, Ren'Py, Solarus and Godot hung with no way back. Nothing recorded why, so every launch now writes
        # r3i6nos/runtime-<type>.log on the data card (else the system card): the engine's own output, and every 5 s for the first two minutes the process's state
        # (R running, S waiting, D stuck in the kernel, which is what a GPU hang looks like and which SIGKILL cannot end), its CPU and what it waits on.
        local log="" d
        for d in "${R3I6NOS_LOG_DIR:-}" /roms2/r3i6nos /roms/r3i6nos; do
            if [ -n "$d" ] && [ -d "$d" ] && [ -w "$d" ]; then log="$d/runtime-$TYPE.log"; break; fi
        done
        local began
        began="$(date +%s)"
        if [ -n "$log" ]; then
            { echo "== $(date '+%Y-%m-%d %H:%M:%S') $TYPE $TARGET"; echo "cmd: $cmd"; } > "$log" 2>/dev/null || log=""
        fi
        if [ -n "$log" ]; then
            setsid "$cmd" "$TARGET" <&0 >>"$log" 2>&1 &
        else
            setsid "$cmd" "$TARGET" <&0 &
        fi
        local game_pid=$!
        "$quit" "$game_pid" >>"${log:-/dev/null}" 2>&1 &
        local quit_pid=$!
        local watch_pid=""
        if [ -n "$log" ]; then
            (
                i=0
                while [ "$i" -lt 24 ] && kill -0 "$game_pid" 2>/dev/null; do
                    sleep 5
                    i=$((i + 1))
                    st="$(awk '{print $3, "cpu_ticks=" $14+$15, "threads=" $20}' "/proc/$game_pid/stat" 2>/dev/null)"
                    dthreads="$(grep -l '^State:.D' /proc/"$game_pid"/task/*/status 2>/dev/null | wc -l)"
                    echo "t=$((i * 5))s state=${st:-gone} D_threads=$dthreads wchan=$(cat "/proc/$game_pid/wchan" 2>/dev/null) rss_kb=$(awk '/VmRSS/{print $2}' "/proc/$game_pid/status" 2>/dev/null)" >> "$log"
                    sync "$log" 2>/dev/null || true
                done
            ) &
            watch_pid=$!
        fi
        wait "$game_pid"
        local rc=$?
        [ -z "$log" ] || echo "== exit $rc after $(( $(date +%s) - began )) s" >> "$log"
        kill "$quit_pid" 2>/dev/null
        wait "$quit_pid" 2>/dev/null
        if [ -n "$watch_pid" ]; then kill "$watch_pid" 2>/dev/null; wait "$watch_pid" 2>/dev/null; fi
        exit "$rc"
    fi
    "$cmd" "$TARGET"
}

case "$TYPE" in
    love115) run_love "${R3I6NOS_LOVE115:-/opt/love/11.5/bin/love}" ;;
    love120) run_love "${R3I6NOS_LOVE120:-/opt/love/12.0/bin/love}" ;;
    pyxel) run_runtime r3i6nos-run-pyxel r3i6nos-runtime-pyxel ;;
    renpy) run_runtime r3i6nos-run-renpy r3i6nos-runtime-renpy ;;
    solarus) run_runtime r3i6nos-run-solarus r3i6nos-runtime-solarus ;;
    ags) run_runtime r3i6nos-run-ags r3i6nos-runtime-ags ;;
    godot) run_runtime r3i6nos-run-godot r3i6nos-runtime-godot ;;
    dos) run_runtime r3i6nos-run-dos r3i6nos-runtime-dos ;;
    native)
        if [ ! -x "$TARGET" ]; then
            echo "run_app.sh: not executable: $TARGET" >&2
            exit 1
        fi
        "$TARGET"
        ;;
    port)
        # A port PortMaster installed (docs/PORTMASTER.md): its own bash script, run from its folder. PortMaster's scripts call sudo to find out whether they
        # are root; the shim says no, so they run as this user (a password prompt nobody can answer would hang them).
        # The package is extracted under its file's name (/opt/native_apps/PortMaster); if the shim is not found there a failing sudo is made on the spot,
        # so a port never reaches the real one and its password prompt.
        PM_SHIM="${R3I6NOS_PORTMASTER_SHIM:-/opt/native_apps/PortMaster/usr/share/portmaster/shim}"
        if [ ! -x "$PM_SHIM/sudo" ]; then
            PM_SHIM="$(mktemp -d "${TMPDIR:-/tmp}/r3i6nos-sudo.XXXXXX")"
            printf '#!/bin/sh\nexit 1\n' > "$PM_SHIM/sudo"
            chmod 755 "$PM_SHIM/sudo"
        fi
        export PATH="$PM_SHIM:$PATH"
        cd "$(dirname "$TARGET")" || exit 1
        # A port normally quits through gptokeyb (Select+Start), which needs /dev/uinput; when that does not work a port that fails or ignores the pad cannot be left.
        # So the port runs in its own process group and r3i6nos-portquit ends the group when Select+Start are held for 2 seconds (docs/PORTMASTER.md).
        PORTQUIT="${R3I6NOS_PORTQUIT:-/usr/local/bin/r3i6nos-portquit}"
        if command -v setsid >/dev/null 2>&1 && [ -x "$PORTQUIT" ]; then
            setsid bash "$TARGET" <&0 &
            port_pid=$!
            "$PORTQUIT" "$port_pid" &
            quit_pid=$!
            wait "$port_pid"
            port_rc=$?
            kill "$quit_pid" 2>/dev/null
            wait "$quit_pid" 2>/dev/null
            exit "$port_rc"
        fi
        bash "$TARGET"
        ;;
    *)
        echo "run_app.sh: unknown application type: $TYPE" >&2
        exit 1
        ;;
esac
