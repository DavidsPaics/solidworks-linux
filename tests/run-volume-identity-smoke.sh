#!/usr/bin/env bash
# Check Wine drive identity propagation using a private UDisks service.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in dbus-run-session python3 {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing volume identity test dependency: $tool" >&2; exit 1; }
done
python3 -c 'from gi.repository import Gio' ||
    { echo "Volume identity tests need Python’s PyGObject bindings." >&2; exit 1; }
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-volume-identity.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/disk-$arch.exe" \
        "$repo/tests/native/test_disk_identity.c"
done

work_dev=$(stat -c %d -- "$work")
other_mount=/dev/shm
if [[ ! -d "$other_mount" || $(stat -c %d -- "$other_mount") == "$work_dev" ]]; then
    other_mount=/proc
fi

check_case() {
    local system_mount=$1 expected=$2 label=$3
    timeout --kill-after=5s 65s dbus-run-session -- bash -s -- \
        "$repo" "$wine_dir" "$work" "$system_mount" "$other_mount" "$expected" "$label" <<'PROBE'
set -euo pipefail
repo=$1 wine_dir=$2 work=$3 system_mount=$4 other_mount=$5 expected=$6 label=$7
run=$(mktemp -d -- "$work/case.XXXXXXXX")
runtime=
export WINEPREFIX="$run/prefix" DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
export XDG_CONFIG_HOME="$run/config" XDG_DATA_HOME="$run/data" XDG_CACHE_HOME="$run/cache"

service=
cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    if [[ -n "$service" ]]; then kill "$service" 2>/dev/null || true; fi
    rm -rf -- "$run"
    if [[ -n "$runtime" ]]; then rm -rf -- "$runtime"; fi
}
trap cleanup EXIT
trap 'exit 143' TERM
# The Wayland driver tries its default socket even without a compositor.
runtime=$(mktemp -d /tmp/swl-volume.XXXXXXXX)
export XDG_RUNTIME_DIR="$runtime"

fixture=()
if [[ -n "$system_mount" ]]; then fixture=(--system-mount "$system_mount"); fi
python3 "$repo/tests/udisks_fixture.py" "$run" --other-mount "$other_mount" "${fixture[@]}" \
    > "$run/service.log" 2>&1 &
service=$!
for ((i = 0; i < 50; i++)); do
    [[ ! -f "$run/ready" ]] || break
    kill -0 "$service" 2>/dev/null || break
    sleep .1
done
if [[ ! -f "$run/ready" ]]; then
    echo "The private UDisks fixture did not start." >&2
    tail -10 "$run/service.log" >&2
    exit 1
fi

boot_status=0
timeout --kill-after=3s 45s "$wine_dir/bin/wine" wineboot -u > "$run/boot.log" 2>&1 || boot_status=$?
if ((boot_status)); then
    printf '%s: Wine initialization exited %s\n' "$label" "$boot_status" >&2
    tail -10 "$run/boot.log" >&2
    exit 1
fi
for ((i = 0; i < 50; i++)); do
    [[ ! -f "$run/queried" ]] || break
    sleep .1
done
[[ -f "$run/queried" ]] || { echo "Wine did not query the private UDisks service." >&2; exit 1; }

for arch in x86_64 i686; do
    if ! timeout --kill-after=3s 12s "$wine_dir/bin/wine" "$work/disk-$arch.exe" "$expected" > "$run/disk.log" 2>&1; then
        printf '%s %s: expected %s\n' "$arch" "$label" "$expected" >&2
        tail -10 "$run/disk.log" >&2
        exit 1
    fi
    printf '%s %s: pass\n' "$arch" "$label"
done
PROBE
}

check_case "$work" system 'The system filesystem supplies the identity for C: and PhysicalDrive0'
check_case '' none 'An unrelated filesystem supplies neither identity'
if [[ -n ${SWL_BTRFS_TEST_MOUNT:-} ]]; then
    if [[ $(stat -f -c %T -- "$work") != btrfs ||
          $(stat -f -c %T -- "$SWL_BTRFS_TEST_MOUNT") != btrfs ||
          $(stat -c %d -- "$SWL_BTRFS_TEST_MOUNT") == "$work_dev" ]]; then
        echo "Choose a different subvolume on the same single-disk Btrfs filesystem as TMPDIR." >&2
        exit 1
    fi
    check_case "$SWL_BTRFS_TEST_MOUNT" system 'Different subvolumes on the same Btrfs disk share the identity'
fi
