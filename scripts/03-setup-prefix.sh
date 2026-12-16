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
swl_ignore_root_drive_for_rg
wineserver -w || true

if [[ ! -f "$WINEPREFIX/drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll" ]]; then
    swl_log ".NET Framework 4.8"
    winetricks -q dotnet48
fi
# PresentationFramework.Aero2, the Windows 8+ WPF theme assembly, is not part of the .NET 4.8 that
# winetricks installs (it comes with Windows), and eDrawings needs it ("Could not load file or
# assembly 'PresentationFramework.Aero2'"). Take Microsoft's signed copy from the Windows 10 package
# inside the .NET 4.8 installer winetricks cached.
aero2_gac="$WINEPREFIX/drive_c/windows/Microsoft.NET/assembly/GAC_MSIL/PresentationFramework.Aero2/v4.0_4.0.0.0__31bf3856ad364e35"
ndp="${XDG_CACHE_HOME:-$HOME/.cache}/winetricks/dotnet48/ndp48-x86-x64-allos-enu.exe"
if [[ ! -f "$aero2_gac/PresentationFramework.Aero2.dll" && -f "$ndp" ]] && command -v 7z >/dev/null; then
    swl_log "WPF theme assembly PresentationFramework.Aero2"
    tmp=$(mktemp -d)
    7z e -y -bso0 -bsp0 -o"$tmp" "$ndp" 'x64-Windows10.0-KB4486153-x64.cab' >/dev/null
    7z e -y -bso0 -bsp0 -o"$tmp" "$tmp/x64-Windows10.0-KB4486153-x64.cab" \
        'msil_presentationframework.aero2_31bf3856ad364e35_4.0.15744.161_none_c2ca91021c095a55/presentationframework.aero2.dll' >/dev/null
    if [[ -s "$tmp/presentationframework.aero2.dll" ]]; then
        mkdir -p "$aero2_gac"
        cp "$tmp/presentationframework.aero2.dll" "$aero2_gac/PresentationFramework.Aero2.dll"
        for d in Framework Framework64; do
            cp "$tmp/presentationframework.aero2.dll" \
               "$WINEPREFIX/drive_c/windows/Microsoft.NET/$d/v4.0.30319/WPF/PresentationFramework.Aero2.dll"
        done
    else
        swl_warn "PresentationFramework.Aero2 not found in $ndp: eDrawings may not start"
    fi
    rm -rf "$tmp"
fi

swl_log "VC++ 2015-2022 runtime, MSXML 6, core fonts"
winetricks -q vcrun2022 msxml6 corefonts
winetricks -q win11
wineserver -w || true
swl_log "prefix ready"
