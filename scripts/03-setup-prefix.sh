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
# PresentationFramework.Aero2, the Windows 8+ WPF theme assembly, is not part of the .NET 4.8 that
# winetricks installs (it comes with Windows), and eDrawings needs it ("Could not load file or
# assembly 'PresentationFramework.Aero2'"). Take Microsoft's signed copy from the Windows 10 package
# inside the .NET 4.8 installer winetricks cached.
net_dir="$WINEPREFIX/drive_c/windows/Microsoft.NET"
aero2="PresentationFramework.Aero2.dll"
aero2_wpf32="$net_dir/Framework/v4.0.30319/WPF"
aero2_wpf64="$net_dir/Framework64/v4.0.30319/WPF"
aero2_gac="$net_dir/assembly/GAC_MSIL/PresentationFramework.Aero2/v4.0_4.0.0.0__31bf3856ad364e35"
ndp="${XDG_CACHE_HOME:-$HOME/.cache}/winetricks/dotnet48/ndp48-x86-x64-allos-enu.exe"
# All destinations must agree because an interrupted copy can leave a nonempty partial DLL.
if [[ -f "$ndp" ]] && command -v 7z >/dev/null &&
   { [[ ! -s "$aero2_gac/$aero2" ]] ||
     ! cmp -s "$aero2_gac/$aero2" "$aero2_wpf32/$aero2" ||
     ! cmp -s "$aero2_gac/$aero2" "$aero2_wpf64/$aero2"; }; then
    swl_log "WPF theme assembly PresentationFramework.Aero2"
    tmp=$(mktemp -d)
    trap 'rm -rf -- "$tmp"' EXIT
    if ! 7z e -y -bso0 -bsp0 -o"$tmp" "$ndp" 'x64-Windows10.0-KB4486153-x64.cab' >/dev/null; then
        swl_die "could not extract the Windows 10 package from $ndp"
    fi
    if ! 7z e -y -bso0 -bsp0 -o"$tmp" "$tmp/x64-Windows10.0-KB4486153-x64.cab" \
        'msil_presentationframework.aero2_31bf3856ad364e35_4.0.15744.161_none_c2ca91021c095a55/presentationframework.aero2.dll' >/dev/null; then
        swl_die "could not extract PresentationFramework.Aero2 from the Windows 10 package in $ndp"
    fi
    if [[ -s "$tmp/presentationframework.aero2.dll" ]]; then
        for dir in "$aero2_wpf32" "$aero2_wpf64" "$aero2_gac"; do
            mkdir -p "$dir"
            cp "$tmp/presentationframework.aero2.dll" "$dir/$aero2"
        done
    else
        swl_warn "PresentationFramework.Aero2 not found in $ndp: eDrawings may not start"
    fi
    rm -rf "$tmp"
    trap - EXIT
fi

swl_busy "installing the VC++ 2015-2022 runtime, MSXML 6 and core fonts" "$SWL_LOGS/winetricks.log" \
    winetricks -q vcrun2022 msxml6 corefonts || swl_die "winetricks failed, see $SWL_LOGS/winetricks.log"
winetricks -q win11 >> "$SWL_LOGS/winetricks.log" 2>&1 || swl_die "winetricks failed, see $SWL_LOGS/winetricks.log"
wineserver -w || true
touch "$WINEPREFIX/.swl-prefix-ready"
swl_log "prefix ready"
