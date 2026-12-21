#!/usr/bin/env bash
# Observe Gecko and Mono download prompts in a disposable Wine prefix.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in xvfb-run Xvfb xauth xdotool unshare mount timeout; do
    command -v "$tool" >/dev/null || { echo "Missing add-on prompt test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-addon-prompt.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH WINE_NO_ADDON_PROMPTS
export LC_ALL=C WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

timeout --kill-after=5s 95s unshare --user --map-root-user --net --mount \
    xvfb-run -a -s '-screen 0 1024x768x24 -nolisten tcp' bash -s -- \
    "$repo" "$wine_dir" "$work" <<'PROBE'
set -euo pipefail
repo=$1 wine_dir=$2 work=$3
export SWL_WINE_DIR="$wine_dir" SWL_DATA="$work/data" SWL_GPU=all WINEPREFIX="$work/prefix"
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/xdg-data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -p -m 700 -- "$XDG_RUNTIME_DIR" "$work/no-packages"
mount --make-rprivate /
for dir in "$wine_dir/share/wine" /usr/share/wine /opt/wine; do
    for package in "$dir"/{gecko,mono}; do
        # Exercise the download path even when the host packages these add-ons.
        if [[ -d "$package" ]]; then mount --bind "$work/no-packages" "$package"; fi
    done
done

stop_wine() {
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
}
trap stop_wine EXIT
trap 'exit 143' TERM
runner="$repo/bin/sw-wine"
timeout --kill-after=3s 30s "$runner" wine wineboot -i >"$work/bootstrap.log" 2>&1 ||
    { tail -10 "$work/bootstrap.log" >&2; exit 1; }

check_prompt() {
    local control=$1 addon=$2 title=$3 allow=$4 app i window=''
    if [[ $allow == yes ]]; then
        WINE_NO_ADDON_PROMPTS=0 "$runner" wine "$control" appwiz.cpl "install_$addon" &
    else
        "$runner" wine "$control" appwiz.cpl "install_$addon" &
    fi
    app=$!
    for ((i = 0; i < 35; i++)); do
        window=$(xdotool search --onlyvisible --name "^$title$" 2>/dev/null | sed -n '1p') || true
        [[ -z "$window" ]] || break
        sleep .1
    done
    if [[ -n "$window" ]]; then
        # Close only the applet on this private X server. The Install action is never invoked.
        xdotool windowfocus --sync "$window" key Escape
    fi
    wait "$app"
    if [[ $allow == yes && -z "$window" || $allow == no && -n "$window" ]]; then
        printf '%s %s: unexpected dialog state (allow %s)\n' "$control" "$addon" "$allow" >&2
        return 1
    fi
    printf '%s %s: pass (allow %s)\n' "$control" "$addon" "$allow"
}

for control in 'C:\windows\system32\control.exe' 'C:\windows\syswow64\control.exe'; do
    for allow in no yes; do
        check_prompt "$control" gecko 'Wine Gecko Installer' "$allow"
        check_prompt "$control" mono 'Wine Mono Installer' "$allow"
    done
done
PROBE
