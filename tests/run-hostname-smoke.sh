#!/usr/bin/env bash
# Check Wine's local hostname lookup without editing the host's network settings.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in unshare hostname ip mount {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing hostname test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-hostname.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/resolve-$arch.exe" \
        "$repo/tests/native/test_local_hostname.c" -lws2_32 -ladvapi32
done

printf '127.0.0.1 localhost\n127.0.0.42 swl-long-test-hostname\n::1 localhost\n' > "$work/hosts"
cp -- "$work/hosts" "$work/hosts-collision"
printf '127.0.0.77 swl-long-test-h\n' >> "$work/hosts-collision"
printf 'hosts: files\n' > "$work/nsswitch.conf"

timeout --kill-after=5s 90s unshare --user --map-root-user --uts --net --mount bash -s -- \
    "$wine_dir" "$work" <<'PROBE'
set -euo pipefail
wine_dir=$1 work=$2
export WINEPREFIX="$work/prefix" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 -- "$XDG_RUNTIME_DIR"

cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT
trap 'exit 143' TERM

hostname swl-long-test-hostname
ip link set lo up
mount --bind "$work/nsswitch.conf" /etc/nsswitch.conf
mount --bind "$work/hosts" /etc/hosts
for arch in x86_64 i686; do
    printf '\n%s without a configured alias\n' "$arch"
    "$wine_dir/bin/wine" "$work/resolve-$arch.exe" fallback
done
mount --bind "$work/hosts-collision" /etc/hosts
for arch in x86_64 i686; do
    printf '\n%s with a configured alias\n' "$arch"
    "$wine_dir/bin/wine" "$work/resolve-$arch.exe" collision
done
PROBE
