#!/usr/bin/env bash
# Check structured WinINet cookies in disposable Wine prefixes without networking.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in unshare timeout {x86_64,i686}-w64-mingw32-gcc; do
    command -v "$tool" >/dev/null || { echo "Missing structured cookie test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-structured-cookie.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -Werror -o "$work/cookies-$arch.exe" \
        "$repo/tests/native/test_wininet_structured_cookie.c"
done

timeout --kill-after=5s 110s unshare --user --map-current-user --net bash -s -- \
    "$wine_dir" "$work" <<'PROBE'
set -euo pipefail
wine_dir=$1 work=$2
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -p -m 700 -- "$XDG_RUNTIME_DIR"

stop_wine() {
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
}
trap stop_wine EXIT
trap 'exit 143' TERM
for arch in x86_64 i686; do
    export WINEPREFIX="$work/prefix-$arch"
    printf '\n%s structured cookie checks\n' "$arch"
    timeout --kill-after=3s 30s "$wine_dir/bin/wine" "$work/cookies-$arch.exe" exercise
    stop_wine
    timeout --kill-after=3s 15s "$wine_dir/bin/wine" "$work/cookies-$arch.exe" restart
    stop_wine
done
PROBE
