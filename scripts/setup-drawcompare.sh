#!/usr/bin/env bash
# Register the 32-bit DrawCompare COM server in an existing SOLIDWORKS prefix.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"

usage() {
    cat <<'EOF'
Usage: scripts/setup-drawcompare.sh [--install-vb6]

Close SOLIDWORKS and eDrawings first. By default this uses the installed Visual Basic 6 runtime.
--install-vb6  If missing, install Microsoft's runtime with winetricks -q vb6run.
               Use this option only if you agree to Microsoft's licence terms.
EOF
}

install_vb6=0
if (( $# )); then
    (( $# == 1 )) || { usage >&2; exit 2; }
    case "$1" in
        --install-vb6) install_vb6=1 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
fi

C="$WINEPREFIX/drive_c"
sw="$C/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
[[ -d "$C/windows" && -f "$sw/SLDWORKS.exe" && ! -e "$WINEPREFIX/.swl-media-install-pending" ]] ||
    swl_die "finish installing SOLIDWORKS with ./install.sh first"

# Share the prefix lock with the media installer. Don't pass the lock to Wine or its services.
if [[ ${SWL_DRAWCOMPARE_LOCKED:-0} != 1 ]]; then
    status=0
    SWL_DRAWCOMPARE_LOCKED=1 flock -n -E 42 --close "$WINEPREFIX" "$0" "$@" || status=$?
    [[ $status != 42 ]] || swl_die "another operation is using $WINEPREFIX"
    exit "$status"
fi
unset SWL_DRAWCOMPARE_LOCKED

shopt -s nullglob nocaseglob
servers=("$sw"/[s]wVBAServer/[d]rawcompare.exe)
(( ${#servers[@]} == 1 )) && [[ -f "${servers[0]}" ]] ||
    swl_die "expected one swVBAServer/drawcompare.exe under $sw"
exe=${servers[0]}

has_vb6() {
    local dir
    local -a dlls
    # An empty file beside the server hides a working system DLL. Winetricks can
    # also skip an empty system DLL if it has already recorded a vb6run install.
    for dir in "${exe%/*}" "$C/windows/syswow64"; do
        dlls=("$dir"/[m]svbvm60.dll)
        (( ${#dlls[@]} )) || continue
        (( ${#dlls[@]} == 1 )) || swl_die "multiple copies of MSVBVM60.DLL in $dir"
        [[ -f "${dlls[0]}" && -r "${dlls[0]}" && -s "${dlls[0]}" ]] ||
            swl_die "empty or unreadable runtime at ${dlls[0]}. Move it aside and try again."
        return 0
    done
    return 1
}

if ! has_vb6; then
    (( install_vb6 )) ||
        swl_die "MSVBVM60.DLL is missing. If you agree to Microsoft's licence terms, run $0 --install-vb6"
    command -v winetricks >/dev/null || swl_die "winetricks is required to install vb6run"
else
    install_vb6=0
fi
swl_require_closed drawcompare
swl_use_wine
# A missing or damaged dependency otherwise leaves only an exit code from /RegServer.
export WINEDEBUG="${WINEDEBUG:--all,err+module}"
# Let the launcher's watcher stop services after registration, including on failure.
( trap '' HUP; swl_end_background_when_closed </dev/null >/dev/null 2>&1 & )

if (( install_vb6 )); then
    swl_log "installing the Visual Basic 6 runtime"
    winetricks -q vb6run || swl_die "winetricks could not install vb6run"
    has_vb6 || swl_die "vb6run finished but the 32-bit MSVBVM60.DLL is still missing"
fi

swl_log "registering DrawCompare in $WINEPREFIX"
cd -- "${exe%/*}"
timeout -k 5s 60s wine "$exe" /RegServer || {
    status=$?
    case $status in
        124|137) swl_die "DrawCompare /RegServer timed out" ;;
        *) swl_die "DrawCompare /RegServer failed (exit $status)" ;;
    esac
}

# The default value's label is localised. VB6 may use a quoted or short (8.3) path.
points_to_drawcompare() {
    local value path_re command_re registered
    # Wine accepts a literal path stored as REG_EXPAND_SZ but does not expand %variables% here.
    value=$(sed -nE 's/^.*[[:space:]]REG_(EXPAND_)?SZ[[:space:]]+//p' <<< "$1" | tr -d '\r')
    path_re='[Cc]:\\[^"]+\.[Ee][Xx][Ee]'
    command_re="^(\"$path_re\"|$path_re)([[:space:]]|$)"
    [[ $value =~ $command_re ]] || return 1
    registered=$(timeout -k 5s 15s winepath -u "${BASH_REMATCH[1]//\"/}") ||
        swl_die "winepath could not resolve the $view-bit DrawCompare path"
    [[ "$registered" -ef "$exe" ]]
}

# A 64-bit COM client tries its own view first, then the 32-bit one. A stale
# LocalServer32 in the first view can hide a correct registration in the second.
key='HKCR\CLSID\{e8b4a7f7-f2cf-413b-aba0-22648eafc93a}\LocalServer32'
for view in 64 32; do
    if entry=$(timeout -k 5s 15s wine reg query "$key" /ve "/reg:$view" 2>/dev/null); then
        points_to_drawcompare "$entry" ||
            swl_die "unexpected $view-bit DrawCompare registration. Inspect it with bin/sw-wine wine reg query '$key' /ve /reg:$view"
        swl_log "DrawCompare is registered. Start SOLIDWORKS and choose Tools > Compare > DrawCompare."
        exit 0
    else
        [[ $? == 1 ]] || swl_die "could not query the $view-bit DrawCompare registration"
    fi
done
swl_die "DrawCompare /RegServer finished but did not register $key"
