#!/usr/bin/env bash
# Download the SOLIDWORKS installation files with Dassault's own Installation Manager (sldIM),
# run under the patched Wine and driven by script (no mouse needed).
#
#   scripts/03a-download-media.sh <SolidWorksSetupYYYY.exe> [--accept-eula]
#
# The serial number is read from $SW_SERIAL_FILE (a file holding the 24-character serial),
# or prompted for. Without --accept-eula the script waits at the licence agreement for you to tick
# "I accept" and press "Download Now" in the Installation Manager window; passing --accept-eula
# means you accept the SOLIDWORKS licence agreement.
#
# Result: the installation set at the location shown by the Installation Manager.
# Pass that directory to scripts/03b-install-from-media.sh.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"

SETUP="${1:?usage: $0 <SolidWorksSetupYYYY.exe> [--accept-eula]}"
shift
[[ -f "$SETUP" ]] || swl_die "no such file: $SETUP"
[[ -d "$WINEPREFIX/drive_c/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"
command -v 7z >/dev/null || swl_die "7z is required"
exec {prefix_lock}<"$WINEPREFIX"
flock -n "$prefix_lock" || swl_die "another media download is using $WINEPREFIX"
swl_prefix_busy && swl_die "close Windows programs in $WINEPREFIX before starting the download"
swl_prepare_webview2_runtime 1

export SWL_WEBVIEW2_DEBUG_PORT="${SWL_WEBVIEW2_DEBUG_PORT:-9222}"
check_debug_port() {  # check_debug_port [seconds to wait until it is free]
    python3 -I - "$SWL_WEBVIEW2_DEBUG_PORT" "${1:-0}" <<'PY'
import re
import socket
import sys
import time

value, deadline = sys.argv[1], time.monotonic() + int(sys.argv[2])
if not re.fullmatch(r"[0-9]{1,5}", value) or not 1 <= int(value) <= 65535:
    sys.exit("SWL_WEBVIEW2_DEBUG_PORT must be a port number between 1 and 65535")
while True:
    try:
        with socket.socket() as sock:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            sock.bind(("127.0.0.1", int(value)))
        break
    except OSError as error:
        if time.monotonic() >= deadline:
            sys.exit(f"DevTools port {value} is unavailable on 127.0.0.1 ({error.strerror}). "
                     "Choose a free SWL_WEBVIEW2_DEBUG_PORT and retry.")
        time.sleep(0.5)
PY
}
check_debug_port

PY="$SWL_DATA/venv/bin/python"
if [[ ! -x "$PY" ]] || ! "$PY" -c 'import websocket' 2>/dev/null; then
    swl_log "creating Python venv (websocket-client, regipy)"
    python3 -m venv "$SWL_DATA/venv"
    "$SWL_DATA/venv/bin/pip" -q install websocket-client regipy
fi

# The serial number: from a file, or prompted for into a private temporary file
tmp_serial=""
debug_policy_touched=0
manager_pid=""
driver_pid=""
stop_manager() {
    local tick
    [[ -n "$manager_pid" ]] || return 0
    if kill -0 "$manager_pid" 2>/dev/null; then
        # A manager can exit between the process check and taskkill (status 128).
        timeout --kill-after=1s 10s wine taskkill /f /t /im sldIM.exe >>"$SWL_LOGS/sldim.log" 2>&1 ||
            [[ $? == 128 ]] || return 1
        for ((tick=0; tick<20; tick++)); do
            kill -0 "$manager_pid" 2>/dev/null || break
            sleep 0.1
        done
        kill -0 "$manager_pid" 2>/dev/null && return 1
    fi
    wait "$manager_pid" 2>/dev/null || true
    manager_pid=""
}
cleanup() {
    if [[ -n "$driver_pid" ]]; then
        kill -TERM "$driver_pid" 2>/dev/null || true
        wait "$driver_pid" 2>/dev/null || true
    fi
    stop_manager || swl_warn "the Installation Manager could not be closed (see $SWL_LOGS/sldim.log)"
    if [[ -n "$tmp_serial" ]]; then rm -f -- "$tmp_serial"; fi
    if [[ $debug_policy_touched == 1 ]]; then
        SWL_WEBVIEW2_DEBUG_PORT= swl_webview2_args || swl_warn "could not restore the default WebView2 policy"
    fi
    flock -u "$prefix_lock"
}
trap cleanup EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
if [[ -z "${SW_SERIAL_FILE:-}" ]]; then
    tmp_serial=$(mktemp); chmod 600 "$tmp_serial"
    swl_ask_serial "$tmp_serial" || swl_die "could not read the serial number (set SW_SERIAL_FILE)"
    SW_SERIAL_FILE="$tmp_serial" SWL_SERIAL_ASKED=1
fi

# 1. unpack the Installation Manager (a self-extracting zip: sldim/ + setup.exe)
IMDIR="$SWL_DATA/im-$(sha256sum < "$SETUP" | cut -c1-12)"
wv2_required=0
# sldIM checks the installed Evergreen runtime even when its loader uses a fixed browser.
swl_has_evergreen_webview2_runtime || wv2_required=1
wv2_name=MicrosoftEdgeWebView2RuntimeInstallerX64.exe
im_bundle_ready() {
    local dir="$1" entry
    local required=(sldIM.exe)
    if [[ $wv2_required == 1 ]]; then required+=("$wv2_name"); fi
    for entry in "${required[@]}"; do
        if [[ ! -f "$dir/sldim/$entry" || ! -s "$dir/sldim/$entry" ]]; then
            swl_warn "$entry not found or empty in the extracted Installation Manager"
            return 1
        fi
    done
}
if [[ ! -f "$IMDIR/.swl-unpacked" ]] || ! im_bundle_ready "$IMDIR" 2>/dev/null; then
    swl_log "unpacking $(basename "$SETUP")"
    (
        mkdir -p -- "$SWL_DATA"
        unpacked=$(mktemp -d "$IMDIR.unpack.XXXXXXXX")
        trap 'rm -rf -- "$unpacked"' EXIT
        extract_rc=0
        7z x -y -o"$unpacked" "$SETUP" >/dev/null || extract_rc=$?
        case $extract_rc in
            0|1) ;;  # 7z can warn about the PE stub.
            *) swl_die "Could not unpack the Installation Manager (7z exit $extract_rc): $SETUP" ;;
        esac
        # Some zip entries use literal backslashes as path separators.
        (
            cd "$unpacked"
            root=$(pwd -P)
            for f in sldim\\*; do
                [[ -e "$f" || -L "$f" ]] || continue
                target="${f//\\//}"
                case "/$target/" in
                    */../*|*/./*) swl_die "invalid Installation Manager archive entry: $f" ;;
                esac
                parent=$(readlink -m -- "$(dirname -- "$target")")
                [[ "$parent" == "$root" || "$parent" == "$root/"* ]] ||
                    swl_die "invalid Installation Manager archive entry: $f"
                dest="$parent/$(basename -- "$target")"
                [[ ! -L "$f" && ! -e "$dest" && ! -L "$dest" ]] ||
                    swl_die "invalid or duplicate Installation Manager archive entry: $f"
                mkdir -p -- "$parent"
                mv -T -- "$f" "$dest"
            done
        )
        im_bundle_ready "$unpacked" || swl_die "Installation Manager extraction is incomplete: $SETUP"
        touch -- "$unpacked/.swl-unpacked"
        rm -rf -- "$IMDIR"
        mv -T -- "$unpacked" "$IMDIR"
    )
fi

# 2. WebView2 runtime: sldIM's whole UI is WebView2 (SOLIDWORKS' welcome dialog and sign-in too)
if [[ $wv2_required == 1 ]]; then
    swl_install_webview2_runtime "$IMDIR/sldim/$wv2_name" ||
        swl_die "the Installation Manager needs Evergreen WebView2 (see docs/TROUBLESHOOTING.md for the media route)"
fi
# installers leave "reboot pending" behind; sldIM warns about it. Wine's simulated reboot clears it.
swl_prefix_busy && swl_die "close Windows programs in $WINEPREFIX before the simulated reboot"
wine wineboot -r >/dev/null 2>&1 || true
# The manager can run its bundled updater again after the reboot.
swl_start_webview2_scheduler

# 3. sldIM with a DevTools port on its WebView2
debug_policy_touched=1
swl_webview2_args || swl_die "could not enable the WebView2 DevTools policy"
mkdir -p "$SWL_LOGS"
wine_user="$WINEPREFIX/drive_c/users/${USER:-$(id -un)}"
IMLOGS="$wine_user/AppData/Roaming/SOLIDWORKS/Installation Logs"
# sldIM can crash part-way through a download under Wine; a new run resumes (finished files are
# verified by checksum and kept), so try a few times.
rc=3 attempt=1
while ((attempt <= 4)); do
    check_debug_port 30  # after a retry, the previous run's browser needs a few seconds to exit
    swl_log "starting the Installation Manager, attempt $attempt (log: $SWL_LOGS/sldim.log)"
    (
        cd "$IMDIR/sldim"
        WINEDEBUG=err+all,fixme-all exec wine sldIM.exe >>"$SWL_LOGS/sldim.log" 2>&1
    ) &
    manager_pid=$!
    rc=0
    "$PY" -I "$SWL_REPO/scripts/sldim_driver.py" download --serial-file "$SW_SERIAL_FILE" \
        --port "$SWL_WEBVIEW2_DEBUG_PORT" --im-log-dir "$IMLOGS" "$@" &
    driver_pid=$!
    wait "$driver_pid" || rc=$?
    driver_pid=""
    stop_manager || swl_die "could not close the Installation Manager (see $SWL_LOGS/sldim.log)"
    if [[ $rc == 4 ]]; then
        # A typing mistake. Only a serial number that was typed in this session is asked for again.
        [[ "${SWL_SERIAL_ASKED:-0}" == 1 && -t 0 ]] ||
            swl_die "the Installation Manager refused the serial number. Correct it and run the same command again."
        swl_warn "the Installation Manager refused the serial number. Check it and enter it again."
        swl_ask_serial "$SW_SERIAL_FILE" || swl_die "could not read the serial number"
        continue
    fi
    [[ $rc == 3 ]] || break
    attempt=$((attempt + 1))
done
case "$rc" in
    0) # The download also went through Wine's IE cache. Leave the cache alone if an app is using it.
       if ! swl_prefix_busy; then rm -rf -- "$wine_user/AppData/Local/Microsoft/Windows/INetCache/"*; fi
       swl_log "download finished"
       [[ "${SWL_FROM_INSTALL:-0}" == 1 ]] ||
           swl_log "next: ./install.sh --media DIR, with the folder shown by the Installation Manager" ;;
    *) swl_die "Installation Manager step failed (see $SWL_LOGS/sldim.log and $IMLOGS)" ;;
esac
