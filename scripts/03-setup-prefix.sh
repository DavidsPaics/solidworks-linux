#!/usr/bin/env bash
# Create the Wine prefix and install the runtimes SOLIDWORKS needs.
# Takes 3 to 30 minutes depending on the computer, mostly .NET Framework 4.8.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG=-all
command -v winetricks >/dev/null || swl_die "winetricks is required"

# A forced rerun must not leave a success marker if setup stops midway.
rm -f "$WINEPREFIX/.swl-prefix-ready"
swl_log "prefix: $WINEPREFIX"
# Bootstrap must not wait on Wine's optional Mono or Gecko dialogs.
# Winetricks installs the native .NET runtime after wineboot finishes.
WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}mscoree,mshtml=d" \
    swl_busy "creating the Wine prefix" "$SWL_LOGS/wineboot.log" wine wineboot -i ||
    swl_die "the Wine prefix could not be created, see $SWL_LOGS/wineboot.log"
swl_ignore_root_drive_for_rg
wineserver -w || true

if ! swl_has_dotnet48; then
    # Winetricks uses this marker to skip a previous installation.
    rm -f -- "$WINEPREFIX/drive_c/windows/dotnet48.installed.workaround"
    swl_busy "installing .NET Framework 4.8 (2 to 30 minutes)" "$SWL_LOGS/winetricks.log" winetricks -q dotnet48 ||
        swl_die ".NET Framework 4.8 could not be installed, see $SWL_LOGS/winetricks.log"
    wineserver -w
    swl_has_dotnet48 || swl_die ".NET Framework 4.8 was not detected after installation"
fi
swl_install_aero2

swl_busy "installing the VC++ 2015-2022 runtime, MSXML 6 and core fonts" "$SWL_LOGS/winetricks.log" \
    winetricks -q vcrun2022 msxml6 corefonts || swl_die "winetricks failed, see $SWL_LOGS/winetricks.log"
winetricks -q win11 >> "$SWL_LOGS/winetricks.log" 2>&1 || swl_die "winetricks failed, see $SWL_LOGS/winetricks.log"
wineserver -w || true
touch "$WINEPREFIX/.swl-prefix-ready"
swl_log "prefix ready"
