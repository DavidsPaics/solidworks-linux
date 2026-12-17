#!/usr/bin/env bash
# Exercise focus handoffs and WinINet dialogs on a private X display.
set -euo pipefail
umask 077

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in xvfb-run Xvfb xauth openbox xdotool xprop {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing X11 smoke test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-x11-ui.XXXXXXXX")
export WINEPREFIX="$work/prefix"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 -- "$XDG_RUNTIME_DIR"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
export WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'
cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o "$work/focus.exe" \
    "$repo/tests/native/test_wm_take_focus.c" -luser32
for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/auth-$arch.exe" \
        "$repo/tests/native/test_wininet_auth_dialog.c" -lwininet -lws2_32 -luser32
done

timeout --kill-after=5s 90s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -s -- \
    "$wine_dir/bin/wine" "$work" <<'PROBE'
set -euo pipefail
wine=$1
work=$2
openbox >"$work/openbox.log" 2>&1 &
wm=$!
trap 'kill "$wm" 2>/dev/null || true' EXIT
for ((i = 0; i < 50; i++)); do
    if xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id #'; then break; fi
    kill -0 "$wm" 2>/dev/null || { cat "$work/openbox.log" >&2; exit 1; }
    sleep .1
done
if ((i == 50)); then echo 'Openbox did not become ready' >&2; exit 1; fi

"$wine" "$work/focus.exe" >"$work/focus-keys.log" 2>"$work/wine.log" &
focus=$!
window() {
    timeout 15s xdotool search --sync --onlyvisible --name "^SWL focus $1$"
}
owner=$(window owner)
popup=$(window popup)
borderless=$(window borderless)
passive=$(window passive)

key_count=0
expect_focus() {
    local id=$1 expected=$2 expected_name=$3 label=$4 received i
    xdotool windowactivate "$id"
    if [[ "$id" != "$expected" ]]; then sleep .4; fi
    for ((i = 0; i < 30; i++)); do
        if [[ $(xdotool getwindowfocus 2>/dev/null || true) == "$expected" ]]; then break; fi
        sleep .1
    done
    if ((i == 30)); then
        echo "$label: expected X focus on $expected" >&2
        return 1
    fi

    xdotool key F9
    key_count=$((key_count + 1))
    for ((i = 0; i < 30; i++)); do
        received=$(sed -n "${key_count}p" "$work/focus-keys.log")
        if [[ -n "$received" ]]; then break; fi
        sleep .1
    done
    if [[ ${received%$'\r'} != "SWL focus $expected_name" ]]; then
        echo "$label: expected a keypress in the Win32 foreground window $expected_name" >&2
        return 1
    fi
    echo "$label: pass"
}

expect_focus "$owner" "$owner" owner 'Captioned application accepts focus'
expect_focus "$popup" "$owner" owner 'Owned popup preserves focus'
expect_focus "$borderless" "$borderless" borderless 'Borderless application accepts focus'
expect_focus "$passive" "$borderless" borderless 'No-activate application preserves focus'
expect_focus "$owner" "$owner" owner 'Focus returns to the captioned application'

kill "$focus"
wait "$focus" || true
for arch in x86_64 i686; do
    printf '\nWinINet dialogs (%s)\n' "$arch"
    timeout --kill-after=2s 25s "$wine" "$work/auth-$arch.exe"
done
PROBE
