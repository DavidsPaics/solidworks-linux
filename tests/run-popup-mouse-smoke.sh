#!/usr/bin/env bash
# Send real pointer events to owned Win32 popups on a disposable display.
set -euo pipefail
umask 077
ulimit -c 0

mode=${1:---x11}
case "$mode" in
    --x11) tools=(xvfb-run Xvfb xauth) ;;
    --kwin) tools=(kwin_wayland Xwayland dbus-run-session pkg-config cc) ;;
    *) printf 'Usage: %s [--x11|--kwin]\n' "$0" >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || exit 2

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in "${tools[@]}" xdotool {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing popup mouse test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-popup-mouse.XXXXXXXX")
runtime="$work/runtime"
if [[ $mode == --kwin ]]; then
    # KWin appends its own name to the XWayland EIS socket path.
    runtime=$(mktemp -d /tmp/swl-popup.XXXXXXXX)
else
    mkdir -m 700 -- "$runtime"
fi
export WINEPREFIX="$work/prefix"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$runtime" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export SWL_POPUP_TEST_RUNTIME="$runtime" SWL_POPUP_TEST_WORK="$work"
export SWL_POPUP_TEST_WINE="$wine_dir/bin/wine" SWL_POPUP_TEST_MODE="$mode"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
    if [[ $mode == --kwin ]]; then rm -rf -- "$runtime"; fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/popup-$arch.exe" \
        "$repo/tests/native/test_owned_popup_mouse.c" -luser32
done

if [[ $mode == --kwin ]]; then
    pkg-config --exists libei-1.0 gio-unix-2.0 x11 ||
        { echo 'The KWin test needs development packages for libei, GLib/GIO, and Xlib.' >&2; exit 1; }
    read -r -a cflags <<< "$(pkg-config --cflags libei-1.0 gio-unix-2.0 x11)"
    read -r -a libs <<< "$(pkg-config --libs libei-1.0 gio-unix-2.0 x11)"
    cc -O2 -Wall -Wextra "${cflags[@]}" -o "$work/kwin-click" \
        "$repo/tests/native/send_kwin_fixture_click.c" "${libs[@]}"
fi

cat > "$runtime/run-popup-session" <<'PROBE'
#!/usr/bin/env bash
set -euo pipefail
wine=$SWL_POPUP_TEST_WINE work=$SWL_POPUP_TEST_WORK mode=$SWL_POPUP_TEST_MODE
if [[ $mode == --kwin ]]; then
    [[ "$XDG_RUNTIME_DIR" == "$SWL_POPUP_TEST_RUNTIME" && -n ${DISPLAY:-} &&
       -n ${WAYLAND_DISPLAY:-} && -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]
fi

click_popup() {
    local x=$1 duration=$2 window=$3 actual
    if [[ $mode == --kwin ]]; then
        xdotool windowraise "$window"
        "$work/kwin-click" "$x" 170 "$duration" "$window"
        return
    fi
    xdotool mousemove --sync "$x" 170
    actual=$(xdotool getmouselocation --shell | sed -n 's/^WINDOW=//p')
    if [[ "$actual" != "$window" ]]; then
        echo "Pointer at $x,170 is on X window $actual instead of popup $window" >&2
        return 1
    fi
    xdotool mousedown 1
    sleep "$(printf '0.%03d' "$duration")"
    xdotool mouseup 1
}

check_case() {
    local arch=$1 scenario=$2 expected=$3 label=$4
    local log="$work/$arch-$scenario.log" app window i actual
    : > "$log"
    "$wine" "$work/popup-$arch.exe" "$scenario" >>"$log" 2>&1 &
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
    click_popup 250 40 "$window"
    case "$scenario" in
        stacked|nested|opaque) click_popup 355 240 "$window" ;;
    esac
    wait "$app"
    actual=$(sed -n 's/^CLICK //p' "$log" | tr -d '\r')
    if [[ "$actual" != "$expected" ]]; then
        printf '%s %s: expected [%s], received [%s]\n' "$arch" "$label" "$expected" "$actual" >&2
        tail -20 "$log" >&2
        return 1
    fi
    printf '%s %s: pass\n' "$arch" "$label"
}

button=$'button down\nbutton up'
lower=$'lower down\nlower up'
for arch in x86_64 i686; do
    if [[ $mode == --kwin ]]; then
        "$wine" reg add "HKCU\Software\Wine\AppDefaults\popup-$arch.exe\X11 Driver" \
            /v Managed /t REG_SZ /d N /f >/dev/null
    fi
    check_case "$arch" single "$button" 'Single transparent popup passes the click to the button'
    check_case "$arch" stacked "$button"$'\n'"$button" 'Stacked transparent popups pass both clicks to the button'
    check_case "$arch" nested "$button"$'\n'"$button" 'Nested popup owners pass both clicks to the button'
    check_case "$arch" opaque "$lower"$'\n'"$button" 'An opaque popup receives the click only where it overlaps'
    check_case "$arch" foreign '' 'Hit testing stops at a popup on another thread'
done
touch "$work/popup-tests-passed"
PROBE
chmod +x -- "$runtime/run-popup-session"

if [[ $mode == --kwin ]]; then
    unset QT_PLUGIN_PATH QT_QPA_PLATFORMTHEME
    export QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion XDG_SESSION_TYPE=wayland
    export LIBGL_ALWAYS_SOFTWARE=1
    status=0
    timeout --kill-after=5s 90s dbus-run-session -- kwin_wayland --virtual --xwayland --width 1280 --height 800 \
        --no-lockscreen --no-kactivities --no-global-shortcuts --exit-with-session "$runtime/run-popup-session" \
        >"$work/kwin.log" 2>&1 || status=$?
    tail -30 "$work/kwin.log"
    [[ $status == 0 && -f "$work/popup-tests-passed" ]]
else
    timeout --kill-after=5s 90s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' "$runtime/run-popup-session"
fi
