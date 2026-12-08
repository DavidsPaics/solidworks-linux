#!/usr/bin/env bash
# Install SOLIDWORKS into the prefix from installation media, as an alternative to copying an
# existing Windows installation (scripts/01 + 04). Use this when there is no Windows install.
#
#   scripts/03b-install-from-media.sh <media>
#
# <media> is an administrative image (made with the SOLIDWORKS Installation Manager, "Create
# an administrative image") or a downloaded/extracted installation set: a folder that contains
# "SOLIDWORKS/SolidWorks.Msi" (directly or under "64bit/").
# The serial number is read from $SW_SERIAL, or prompted for. It is passed to msiexec only and
# never written to a file by this script (the MSI log contains properties: it is deleted).
#
# Under Wine the SOLIDWORKS MSI needs a few table changes (msitools' msibuild applies them to a
# copy): the Spatial interoperability payload is unpacked with 7z instead of the Windows shell's
# zip-folder API, and SOLIDWORKS' own deferred custom actions continue on error (some regsvr32
# registrations fail under Wine; licensing setup is completed by scripts/04 anyway).
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"
command -v msibuild >/dev/null || swl_die "msitools (msibuild) is required"
command -v 7z >/dev/null || swl_die "7z (p7zip/7zip) is required"

MEDIA="${1:?usage: $0 <media folder>}"
[[ -d "$MEDIA/64bit" ]] && MEDIA="$MEDIA/64bit"
[[ -f "$MEDIA/SOLIDWORKS/SolidWorks.Msi" ]] || swl_die "no SOLIDWORKS/SolidWorks.Msi under $MEDIA"
[[ -d "$WINEPREFIX/drive_c/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"

if [[ -z "${SW_SERIAL:-}" ]]; then
    read -rsp "SOLIDWORKS serial number (24 characters, spaces allowed): " SW_SERIAL; echo
fi
SW_SERIAL="${SW_SERIAL// /}"
[[ ${#SW_SERIAL} -eq 24 ]] || swl_die "serial number must be 24 characters"

WORK="$SWL_DATA/msiwork"
mkdir -p "$WORK"
C="$WINEPREFIX/drive_c"

# A media folder for msiexec: the original product folders (symlinked, read-only is fine) plus
# a patched copy of the MSI.
stage() {  # stage <product folder name> <msi file name>  -> prints the staged MSI's Windows path
    local prod="$1" msi="$2" dst="$WORK/media/$1"
    rm -rf "$dst"; mkdir -p "$dst"
    local f
    for f in "$MEDIA/$prod"/*; do
        [[ "$(basename "$f")" == "$msi" ]] && continue
        ln -s "$f" "$dst/$(basename "$f")"
    done
    cp "$MEDIA/$prod/$msi" "$dst/$msi"
    chmod u+w "$dst/$msi"
    winepath -w "$dst/$msi"
}

run_msi() {  # run_msi <msi windows path> <name> [properties...]
    local msi="$1" name="$2"; shift 2
    local log="$SWL_LOGS/msi-$name.log"
    swl_log "installing $name"
    local rc=0
    wine msiexec /i "$msi" /qn /norestart /l*v "$(winepath -w "$log")" "$@" || rc=$?
    # MSI logs record properties (including the serial number): keep only the outcome
    grep -aE "Product: |Installation (success|failed)|return value 3|CustomAction .* returned actual error" \
        <(iconv -f utf-16 -t utf-8 "$log" 2>/dev/null || cat "$log") > "$log.summary" 2>/dev/null || true
    rm -f "$log"
    swl_log "$name: msiexec exit $rc (summary: $log.summary)"
    return 0
}

# Runtimes the installation manager would install
if [[ -f "$MEDIA/Microsoft_C++_2022_Redistributable_(x64)/vc_redist.x64.exe" ]]; then
    swl_log "Visual C++ 2022 runtime (x64)"
    wine "$(winepath -w "$MEDIA/Microsoft_C++_2022_Redistributable_(x64)/vc_redist.x64.exe")" /install /quiet /norestart || true
fi

# Small companion products (no table changes needed)
for p in "SWCef/CEF for SOLIDWORKS Applications.msi" "SWLoginMgr/SOLIDWORKS Login Manager.msi"; do
    [[ -f "$MEDIA/$p" ]] || continue
    m=$(stage "$(dirname "$p")" "$(basename "$p")")
    run_msi "$m" "$(dirname "$p")"
done

# SOLIDWORKS itself
SWMSI=$(stage SOLIDWORKS SolidWorks.Msi)
P="$WORK/media/SOLIDWORKS/SolidWorks.Msi"
swl_log "patching SolidWorks.Msi"
msibuild "$P" -q "UPDATE InstallExecuteSequence SET Condition='0' WHERE Action='InstallSpatialIOP'"
# deferred custom actions from SOLIDWORKS' own DLL: continue on error (+64)
for a in SWRegistration SWRegistrationCleanup SldToolboxUpdater WriteToolboxStandardsXML UpdateBrowserData \
         run_ActivationHooksInsert Run_SwLicServInstOEM; do
    t=$(msiinfo export "$P" CustomAction | awk -F'\t' -v a="$a" '$1==a{print $2}')
    [[ -n "$t" ]] || continue
    (( (t & 64) == 0 )) && msibuild "$P" -q "UPDATE CustomAction SET Type=$((t + 64)) WHERE Action='$a'"
done
run_msi "$SWMSI" SOLIDWORKS ADDLOCAL=ALL SOLIDWORKSSERIALNUMBER="$SW_SERIAL" OFFICEOPTION=3

SWDIR="$C/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
[[ -f "$SWDIR/SLDWORKS.exe" ]] || swl_die "SOLIDWORKS was not installed (see $SWL_LOGS/msi-SOLIDWORKS.log.summary)"
if [[ -f "$MEDIA/SOLIDWORKS/spatialiop.zip" && ! -d "$SWDIR/spiop/files/code" ]]; then
    swl_log "unpacking Spatial interoperability libraries"
    mkdir -p "$SWDIR/spiop/files"
    7z x -y -o"$SWDIR/spiop/files" "$MEDIA/SOLIDWORKS/spatialiop.zip" >/dev/null
fi

# eDrawings
if [[ -f "$MEDIA/eDrawings/eDrawings.msi" ]]; then
    m=$(stage eDrawings eDrawings.msi)
    run_msi "$m" eDrawings ADDLOCAL=ALL
fi

unset SW_SERIAL
swl_log "installed. Next: scripts/04-populate-prefix.sh --no-copy (licensing folder, fonts, Wine settings)"
