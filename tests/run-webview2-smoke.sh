#!/usr/bin/env bash
# Check WebView2 rendering and typing through the SOLIDWORKS launcher.
set -euo pipefail
umask 077
ulimit -c 0

if (($# != 2)); then
    printf 'Usage: %s <unpacked WebView2 SDK> <x64 runtime directory>\n' "$0" >&2
    exit 2
fi

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
sdk=$(realpath -- "$1")
runtime=$(realpath -- "$2")
loader=${SWL_TEST_WEBVIEW2_LOADER:-"$sdk/build/native/x64/WebView2Loader.dll"}
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in xvfb-run Xvfb xauth openbox xprop xdotool unshare mount ip timeout x86_64-w64-mingw32-g++; do
    command -v "$tool" >/dev/null || { echo "Missing WebView2 test dependency: $tool" >&2; exit 1; }
done
[[ -r "$sdk/build/native/include/WebView2.h" && -r "$loader" && -s "$runtime/msedgewebview2.exe" ]] ||
    { echo "Supply an unpacked WebView2 SDK and a runtime directory containing msedgewebview2.exe." >&2; exit 1; }
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-webview2.XXXXXXXX")
trap 'rm -rf --one-file-system -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH SWL_WEBVIEW2_DEBUG_PORT
unset WEBVIEW2_BROWSER_EXECUTABLE_FOLDER SWL_WEBVIEW2_DIR
export SWL_WINE_DIR="$wine_dir" SWL_DATA="$work/data" SWL_LOGS="$work/logs"
export SWL_GPU=all SWL_GL_IDENTITY=0 SWL_REALVIEW=0 SWL_PERF_PIPELINE=1 SWL_DPI=
export WINEPREFIX="$work/prefix" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/xdg-data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'
# Mesa cache writes can outlive the browser process during teardown.
export MESA_SHADER_CACHE_DISABLE=true

app_dir="$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
mkdir -p -m 700 -- "$XDG_RUNTIME_DIR" "$app_dir"
mkdir -- "$work/x11"
install -m 600 -- "$loader" "$app_dir/WebView2Loader.dll"
# The Microsoft SDK uses the Windows spelling EventToken.h for the MinGW header.
printf '#include <eventtoken.h>\n' > "$work/EventToken.h"
x86_64-w64-mingw32-g++ -DUNICODE -D_UNICODE -O2 -Wall -Wextra -Wno-cast-function-type \
    -I "$work" -isystem "$sdk/build/native/include" -static-libgcc -static-libstdc++ \
    -o "$app_dir/SLDWORKS.exe" "$repo/tests/native/test_webview2.cpp" -lole32 -luuid -lgdi32 -luser32

timeout --kill-after=5s 110s unshare --user --map-current-user --keep-caps --net --mount \
    bash -c '
        if [[ -d /tmp/.X11-unix ]]; then mount --bind "$3/x11" /tmp/.X11-unix || exit; fi
        exec xvfb-run -a -s "-screen 0 1280x800x24 -nolisten tcp" bash -s -- "$@"
    ' bash "$repo" "$runtime" "$work" <<'PROBE'
set -euo pipefail
repo=$1 runtime=$2 work=$3
source "$repo/lib/common.sh"
swl_use_wine
ip link set lo up

openbox >"$work/openbox.log" 2>&1 &
wm=$!
app=
cleanup() {
    if [[ -n "$app" ]]; then kill "$app" 2>/dev/null || true; fi
    timeout --kill-after=2s 5s "$SWL_WINE_DIR/bin/wineserver" -k >/dev/null 2>&1 || true
    timeout --kill-after=2s 5s "$SWL_WINE_DIR/bin/wineserver" -w >/dev/null 2>&1 || true
    if [[ -n "$app" ]]; then wait "$app" 2>/dev/null || true; fi
    kill "$wm" 2>/dev/null || true
    wait "$wm" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 143' TERM
for ((i = 0; i < 50; i++)); do
    if xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id #'; then break; fi
    kill -0 "$wm" 2>/dev/null || break
    sleep .1
done
if ! xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id #'; then
    tail -10 "$work/openbox.log" >&2
    exit 1
fi

timeout --kill-after=3s 30s wine wineboot -i >"$work/wineboot.log" 2>&1 ||
    { tail -12 "$work/wineboot.log" >&2; exit 1; }
SWL_WEBVIEW2_DIR="$runtime" swl_prepare_webview2_runtime 1
swl_webview2_args
unset WEBVIEW2_BROWSER_EXECUTABLE_FOLDER SWL_WEBVIEW2_DIR

log="$SWL_LOGS/solidworks-latest.log"
"$repo/bin/solidworks" >"$work/launch.log" 2>&1 &
app=$!
wait_for_log() {
    local marker=$1 i
    for ((i = 0; i < 100; i++)); do
        if grep -Fq "$marker" "$log" 2>/dev/null; then return; fi
        kill -0 "$app" 2>/dev/null || break
        sleep .2
    done
    printf 'The WebView2 fixture did not report %s.\n' "$marker" >&2
    tail -16 "$work/launch.log" >&2
    if [[ -f "$log" ]]; then tail -16 "$log" >&2; fi
    return 1
}

wait_for_log PAGE_READY
window=$(xdotool search --onlyvisible --name '^SWL WebView2 fixture$' | sed -n '1p')
xdotool windowactivate --sync "$window"
xdotool windowmove --sync "$window" 100 100
wait_for_log RENDERING_PASSED
xdotool windowsize --sync "$window" 900 550
if ! wait_for_log RESIZE_PASSED; then
    xdotool getwindowgeometry "$window" >&2
    exit 1
fi
xdotool mousemove --window "$window" 110 43 click 1
sleep .15
xdotool type --clearmodifiers wine-webview
status=0
wait "$app" || status=$?
app=
if ((status)); then tail -16 "$log" >&2; exit "$status"; fi
grep -E 'WebView2 runtime |RENDERING_PASSED|RESIZE_PASSED|KEYBOARD_PASSED' "$log"
PROBE
