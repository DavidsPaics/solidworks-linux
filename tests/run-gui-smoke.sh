#!/usr/bin/env bash
# Run native GUI regressions with a disposable prefix and a private display.
set -euo pipefail
ulimit -c 0

usage() {
    echo "Usage: $0 [--x11|--xwayland|--caption]"
    echo "Set SWL_WINE_DIR to the patched Wine installation and TMPDIR for scratch space."
}

case "${1:---x11}" in
    --x11) tools=(xvfb-run Xvfb xauth) ;;
    --xwayland) tools=(weston Xwayland) ;;
    --caption) tools=(xvfb-run Xvfb xauth openbox xprop) ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || { usage >&2; exit 2; }

for tool in "${tools[@]}" x86_64-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing required command: $tool" >&2; exit 1; }
done

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir. Set SWL_WINE_DIR or run scripts/02-build-wine.sh." >&2; exit 1; }
wine_dir=$(cd -- "$wine_dir" && pwd -P)
wine=$wine_dir/bin/wine
work=$(mktemp -d "${TMPDIR:-/tmp}/swl-gui.XXXXXXXX")
work=$(cd -- "$work" && pwd -P)
export WINEPREFIX="$work/prefix"
weston_pid=
cleanup() {
    if [[ -n "$weston_pid" ]]; then
        kill "$weston_pid" 2>/dev/null || true
        wait "$weston_pid" 2>/dev/null || true
    fi
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

export HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data"
export XDG_CACHE_HOME="$work/cache" XDG_STATE_HOME="$work/state" XDG_RUNTIME_DIR="$work/runtime"
export TMPDIR="$work/tmp"
mkdir -m 700 -- "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" \
    "$XDG_RUNTIME_DIR" "$TMPDIR"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH WINEFSYNC WINEESYNC
export WINEARCH=win64 WINEDEBUG=${WINEDEBUG:--all}
export WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

cd -- "$work"
if [[ "${1:---x11}" == --caption ]]; then
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_caption_drag.exe \
        "$repo/tests/native/test_caption_drag.c" -luser32
    timeout --kill-after=5s 180s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -c '
        set -euo pipefail
        openbox > openbox.log 2>&1 &
        wm=$!
        trap '\''kill "$wm" 2>/dev/null || true; wait "$wm" 2>/dev/null || true'\'' EXIT
        ready=
        for ((i = 0; i < 50; i++)); do
            if [[ $(xprop -root _NET_SUPPORTING_WM_CHECK) == *"window id #"* ]]; then
                ready=1
                break
            fi
            kill -0 "$wm" 2>/dev/null || break
            sleep 0.1
        done
        if [[ -z "$ready" ]]; then
            cat openbox.log >&2
            echo "Openbox did not start on the private display." >&2
            exit 1
        fi
        "$1" wineboot -u
        for scenario in drag click jitter double escape veto cancel cancel-move; do
            timeout --kill-after=3s 15s "$1" ./test_caption_drag.exe "$scenario"
        done
    ' bash "$wine"
elif [[ "${1:---x11}" == --x11 ]]; then
    x86_64-w64-mingw32-gcc -O2 -o winrecover.exe "$repo/tests/native/winrecover.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -o test_winrecover.exe "$repo/tests/native/test_winrecover.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o cliphold.exe "$repo/tests/native/cliphold.c" -luser32
    timeout --kill-after=5s 180s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -c '
        set -e
        "$1" ./test_winrecover.exe
        "$1" ./cliphold.exe
    ' bash "$wine"
else
    x86_64-w64-mingw32-gcc -O2 -o test_xwayland_screen.exe \
        "$repo/tests/native/test_xwayland_screen.c" -luser32 -lgdi32
    # Initialize without a display so Wine's first-run windows never reach the kiosk shell.
    timeout --kill-after=5s 120s "$wine" reg add \
        'HKCU\Software\Wine\AppDefaults\test_xwayland_screen.exe\X11 Driver' /v Managed /t REG_SZ /d N /f
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w
    timeout --kill-after=5s 180s weston --no-config --backend=headless --renderer=pixman \
        --shell=kiosk --socket=swl-gui --width=1280 --height=800 --xwayland --log="$work/weston.log" -- \
        bash -c '
            cd -- "$2" || exit 1
            status=0
            if [[ -z "${DISPLAY:-}" ]]; then
                echo "Weston did not provide an XWayland display." >&2
                status=1
            else
                "$1" ./test_xwayland_screen.exe || status=$?
            fi
            printf "%s\n" "$status" > status.tmp
            mv status.tmp status
        ' bash "$wine" "$work" > "$work/fixture.log" 2>&1 &
    weston_pid=$!
    while [[ ! -f status ]] && kill -0 "$weston_pid" 2>/dev/null; do sleep 0.1; done
    cat fixture.log
    if [[ ! -f status || $(cat status) != 0 ]]; then
        [[ ! -f weston.log ]] || tail -30 weston.log >&2
        echo "XWayland capture regression failed." >&2
        exit 1
    fi
fi
