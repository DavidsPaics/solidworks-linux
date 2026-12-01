#!/usr/bin/env bash
# Create the Wine prefix and install the runtimes SOLIDWORKS needs.
# Takes 15-30 minutes, mostly .NET Framework 4.8.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG=-all
command -v winetricks >/dev/null || swl_die "winetricks is required"

swl_log "prefix: $WINEPREFIX"
wine wineboot -i
wineserver -w || true

if [[ ! -f "$WINEPREFIX/drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll" ]]; then
    swl_log ".NET Framework 4.8"
    winetricks -q dotnet48
fi
swl_log "VC++ 2015-2022 runtime, MSXML 6, core fonts"
winetricks -q vcrun2022 msxml6 corefonts
winetricks -q win11
wineserver -w || true
swl_log "prefix ready"
