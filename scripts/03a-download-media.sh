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
# Result: the installation set in the prefix under
#   C:\users\<you>\Documents\SOLIDWORKS Downloads\SOLIDWORKS <version>
# which scripts/03b-install-from-media.sh installs from.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"

SETUP="${1:?usage: $0 <SolidWorksSetupYYYY.exe> [--accept-eula]}"
shift
[[ -f "$SETUP" ]] || swl_die "no such file: $SETUP"
[[ -d "$WINEPREFIX/drive_c/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"
command -v 7z >/dev/null || swl_die "7z is required"

PY="$SWL_DATA/venv/bin/python"
if [[ ! -x "$PY" ]] || ! "$PY" -c 'import websocket' 2>/dev/null; then
    swl_log "creating Python venv (websocket-client, regipy)"
    python3 -m venv "$SWL_DATA/venv"
    "$SWL_DATA/venv/bin/pip" -q install websocket-client regipy
fi

# The serial number: from a file, or prompted for into a private temporary file
tmp_serial=""
if [[ -z "${SW_SERIAL_FILE:-}" ]]; then
    tmp_serial=$(mktemp); chmod 600 "$tmp_serial"
    read -rsp "SOLIDWORKS serial number (24 characters, spaces allowed): " s; echo
    printf '%s\n' "$s" > "$tmp_serial"; unset s
    SW_SERIAL_FILE="$tmp_serial"
fi
trap 'if [[ -n "$tmp_serial" ]]; then rm -f "$tmp_serial"; fi; swl_webview2_args_default' EXIT
swl_webview2_args_default() { SWL_WEBVIEW2_DEBUG_PORT= swl_webview2_args; }

# 1. unpack the Installation Manager (a self-extracting zip: sldim/ + setup.exe)
IMDIR="$SWL_DATA/im-$(sha256sum "$SETUP" | cut -c1-12)"
if [[ ! -f "$IMDIR/sldim/sldIM.exe" ]]; then
    swl_log "unpacking $(basename "$SETUP")"
    (
        mkdir -p -- "$SWL_DATA"
        unpacked=$(mktemp -d "$IMDIR.unpack.XXXXXXXX")
        trap 'rm -rf -- "$unpacked"' EXIT
        7z x -y -o"$unpacked" "$SETUP" >/dev/null || true  # 7z can warn about the PE stub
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
        [[ -f "$unpacked/sldim/sldIM.exe" ]] || swl_die "sldIM.exe not found after unpacking $SETUP"
        rm -rf -- "$IMDIR"
        mv -T -- "$unpacked" "$IMDIR"
    )
fi

# 2. WebView2 runtime: sldIM's whole UI is WebView2 (SOLIDWORKS' welcome dialog and sign-in too)
WV2="$WINEPREFIX/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application"
if ! compgen -G "$WV2/*/msedgewebview2.exe" >/dev/null; then
    swl_log "installing the WebView2 runtime bundled with the Installation Manager"
    wine "$IMDIR/sldim/MicrosoftEdgeWebView2RuntimeInstallerX64.exe" /silent /install || true
    compgen -G "$WV2/*/msedgewebview2.exe" >/dev/null || swl_die "WebView2 runtime installation failed"
fi
# installers leave "reboot pending" behind; sldIM warns about it. Wine's simulated reboot clears it.
wine wineboot -r >/dev/null 2>&1 || true

# 3. sldIM with a DevTools port on its WebView2
export SWL_WEBVIEW2_DEBUG_PORT="${SWL_WEBVIEW2_DEBUG_PORT:-9222}"
swl_webview2_args
mkdir -p "$SWL_LOGS"
IMLOGS="$WINEPREFIX/drive_c/users/$USER/AppData/Roaming/SOLIDWORKS/Installation Logs"
# sldIM can crash part-way through a download under Wine; a new run resumes (finished files are
# verified by checksum and kept), so try a few times.
rc=3
for attempt in 1 2 3 4; do
    swl_log "starting the Installation Manager, attempt $attempt (log: $SWL_LOGS/sldim.log)"
    (cd "$IMDIR/sldim" && WINEDEBUG=err+all,fixme-all wine sldIM.exe >>"$SWL_LOGS/sldim.log" 2>&1) &
    rc=0
    "$PY" -I "$SWL_REPO/scripts/sldim_driver.py" download --serial-file "$SW_SERIAL_FILE" \
        --port "$SWL_WEBVIEW2_DEBUG_PORT" --im-log-dir "$IMLOGS" "$@" || rc=$?
    [[ $rc == 3 ]] || break
    wineserver -k 2>/dev/null || true; sleep 2
done
case "$rc" in
    0) # close sldIM; its downloads also went through Wine's IE cache, which nothing needs
       wineserver -k 2>/dev/null || true
       rm -rf "$WINEPREFIX/drive_c/users/$USER/AppData/Local/Microsoft/Windows/INetCache/"*
       dl=$(ls -td "$WINEPREFIX/drive_c/users/$USER/Downloads/SOLIDWORKS Downloads/"*/ 2>/dev/null | head -1)
       swl_log "download finished: ${dl:-see the Installation Manager}"
       swl_log "next: scripts/03b-install-from-media.sh \"${dl%/}\"" ;;
    *) swl_die "Installation Manager step failed (see $SWL_LOGS/sldim.log and $IMLOGS)" ;;
esac
