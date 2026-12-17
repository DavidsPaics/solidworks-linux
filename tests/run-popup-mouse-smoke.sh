#!/usr/bin/env bash
# Send real X11 pointer events to owned Win32 popups on a disposable display.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in xvfb-run Xvfb xauth xdotool {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing popup mouse test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-popup-mouse.XXXXXXXX")
export WINEPREFIX="$work/prefix"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 -- "$XDG_RUNTIME_DIR"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/popup-$arch.exe" \
        "$repo/tests/native/test_owned_popup_mouse.c" -luser32
done

timeout --kill-after=5s 90s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -s -- \
    "$wine_dir/bin/wine" "$work" <<'PROBE'
set -euo pipefail
wine=$1
work=$2

click_popup() {
    local x=$1 duration=$2 window=$3 actual
    xdotool mousemove --sync "$x" 170
    actual=$(xdotool getmouselocation --shell | sed -n 's/^WINDOW=//p')
    if [[ "$actual" != "$window" ]]; then
        echo "Pointer at $x,170 is on X window $actual instead of popup $window" >&2
        return 1
    fi
    xdotool mousedown 1
    sleep "$duration"
    xdotool mouseup 1
}

check_case() {
    local arch=$1 scenario=$2 expected=$3 label=$4
    local log="$work/$arch-$scenario.log" app window i actual
    "$wine" "$work/popup-$arch.exe" "$scenario" >"$log" 2>&1 &
    app=$!
    for ((i = 0; i < 160; i++)); do
        window=$(sed -n 's/^READY //p' "$log" | tr -d '\r')
        [[ -z "$window" ]] || break
        kill -0 "$app" 2>/dev/null || break
        sleep .1
    done
    if [[ -z "$window" ]]; then
        echo "$arch $label: fixture failed to paint the popup" >&2
        tail -10 "$log" >&2
        return 1
    fi
    click_popup 250 .04 "$window"
    case "$scenario" in
        stacked|opaque) click_popup 355 .24 "$window" ;;
    esac
    wait "$app"
    actual=$(sed -n 's/^CLICK //p' "$log" | tr -d '\r')
    if [[ "$actual" != "$expected" ]]; then
        printf '%s %s: expected [%s], received [%s]\n' "$arch" "$label" "$expected" "$actual" >&2
        return 1
    fi
    printf '%s %s: pass\n' "$arch" "$label"
}

button=$'button down\nbutton up'
lower=$'lower down\nlower up'
for arch in x86_64 i686; do
    check_case "$arch" single "$button" 'Single transparent popup passes the click to the button'
    check_case "$arch" stacked "$button"$'\n'"$button" 'Stacked transparent popups pass both clicks to the button'
    check_case "$arch" opaque "$lower"$'\n'"$button" 'An opaque popup receives the click only where it overlaps'
    check_case "$arch" foreign '' 'Hit testing stops at a popup on another thread'
done
PROBE
