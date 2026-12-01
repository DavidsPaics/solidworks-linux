#!/usr/bin/env bash
# Put the copied SOLIDWORKS install into the prefix and register it.
#
#  1. extracts SOLIDWORKS registry data from the copied Windows hives (scripts/extract_registry.py)
#  2. links/copies program files into drive_c (program folders as hard links: no extra space)
#  3. imports the registry data, service definitions and Wine tweaks (config/wine-tweaks.reg)
#  4. installs the Windows UI fonts copied from the Windows partition
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG=-all
C="$WINEPREFIX/drive_c"
W="$SWL_WINCOPY"
[[ -d "$C/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"
[[ -d "$W/Program Files/SOLIDWORKS Corp/SOLIDWORKS" ]] || swl_die "no copied install in $W (run scripts/01-copy-from-windows.sh)"
WU="$(ls "$W/Users" 2>/dev/null | head -1)"
PU="$USER"   # Wine profile name

# 1. registry extraction (output contains your serial number: it stays in $SWL_REGOUT, never in git)
PY="${SWL_PYTHON:-$SWL_DATA/venv/bin/python}"
if [[ ! -x "$PY" ]]; then
    swl_log "creating Python venv for the hive parser"
    python3 -m venv "$SWL_DATA/venv" && "$SWL_DATA/venv/bin/pip" -q install regipy
    PY="$SWL_DATA/venv/bin/python"
fi
if [[ ! -f "$SWL_REGOUT/40-hklm-services.reg" || "${SWL_REEXTRACT:-0}" == 1 ]]; then
    swl_log "extracting registry data (a few minutes)"
    "$PY" -I "$SWL_REPO/scripts/extract_registry.py" "$W/hives" "$WU" "$SWL_REGOUT"
fi

# 2. files
link_tree() {  # hard-link program folders (read-only in use); falls back to copy across filesystems
    local rel="$1"
    [[ -e "$W/$rel" ]] || return 0
    mkdir -p "$C/$(dirname "$rel")"
    if [[ ! -e "$C/$rel" ]]; then
        swl_log "link: $rel"
        cp -al "$W/$rel" "$C/$rel" 2>/dev/null || cp -a "$W/$rel" "$C/$rel"
    fi
}
copy_tree() {  # real copies for data SOLIDWORKS writes to
    local src="$1" dst="$2"
    [[ -e "$W/$src" ]] || return 0
    mkdir -p "$C/$dst"
    swl_log "copy: $src"
    rsync -a --ignore-existing "$W/$src/" "$C/$dst/"
}
link_tree "Program Files/SOLIDWORKS Corp/SOLIDWORKS"
link_tree "Program Files/SOLIDWORKS Corp/eDrawings"
link_tree "Program Files/Common Files/SOLIDWORKS Shared"
link_tree "Program Files/Common Files/Macrovision Shared"
link_tree "Program Files (x86)/Common Files/SOLIDWORKS Shared"
for v in "$W/Program Files (x86)/Microsoft/EdgeWebView/Application"/*; do
    [[ -d "$v" ]] && link_tree "Program Files (x86)/Microsoft/EdgeWebView/Application/$(basename "$v")"
done
# FlexNet trusted storage folder. Dassault's installer (FNP_Act_Installer) creates it; the FlexNet
# client refuses to compute a computer identifier ("Failed to obtain a computer identifier") without it.
mkdir -p "$C/ProgramData/FLEXnet"
copy_tree "ProgramData/SOLIDWORKS" "ProgramData/SOLIDWORKS"
copy_tree "ProgramData/regid.1995-09.com.solidworks" "ProgramData/regid.1995-09.com.solidworks"
copy_tree "SOLIDWORKS Data" "SOLIDWORKS Data"
copy_tree "Users/$WU/AppData/Roaming/SOLIDWORKS" "users/$PU/AppData/Roaming/SOLIDWORKS"
copy_tree "Users/$WU/AppData/Local/SolidWorks" "users/$PU/AppData/Local/SolidWorks"

# 3. registry
for r in "$SWL_REGOUT"/*.reg "$SWL_REPO/config/wine-tweaks.reg"; do
    swl_log "import: $(basename "$r")"
    wine regedit /S "$(winepath -w "$r")"
done
# Windows paths under the old profile name -> this prefix's profile
if [[ "$WU" != "$PU" ]]; then
    swl_warn "Windows profile '$WU' differs from '$PU': user paths in settings may need fixing"
fi

# 4. fonts
if compgen -G "$W/fonts/*.ttf" >/dev/null; then
    swl_log "fonts"
    cp -u "$W"/fonts/*.ttf "$C/windows/Fonts/"
    {
        echo "Windows Registry Editor Version 5.00"; echo
        echo '[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Fonts]'
        for f in "$W"/fonts/*.ttf; do
            n=$(basename "$f")
            name=$(fc-scan --format '%{fullname[0]}' "$f" 2>/dev/null || echo "${n%.ttf}")
            printf '"%s (TrueType)"="%s"\n' "$name" "$n"
        done
    } > "$SWL_DATA/fonts.reg"
    wine regedit /S "$(winepath -w "$SWL_DATA/fonts.reg")"
fi
wineserver -w || true
swl_log "prefix populated"
