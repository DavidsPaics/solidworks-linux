#!/usr/bin/env bash
# Finish the prefix: put a copied SOLIDWORKS install into it (if one was copied with scripts/01)
# and apply the settings every install needs.
#
#  with a copy from Windows (default when $SWL_WINCOPY holds one; --no-copy to skip):
#  1. extracts SOLIDWORKS registry data from the copied Windows hives (scripts/extract_registry.py)
#  2. links/copies program files into drive_c (program folders as hard links: no extra space)
#  3. imports the registry data and service definitions
#  always:
#  - lets Wine update the prefix if the installed Wine has a changed wine.inf
#  - creates the FlexNet trusted storage folder, imports the Wine tweaks (config/wine-tweaks.reg)
#  - installs fonts copied from Windows, if any
#  - installs Wine Gecko, which shows HTML pages
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_use_wine
export WINEDEBUG=-all
C="$WINEPREFIX/drive_c"
W="$SWL_WINCOPY"
[[ -d "$C/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"
COPY=1
[[ "${1:-}" == --no-copy ]] && COPY=0
[[ -d "$W/Program Files/SOLIDWORKS Corp/SOLIDWORKS" ]] || COPY=0
if [[ $COPY == 0 && ! -f "$C/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe" ]]; then
    swl_die "SOLIDWORKS is neither installed in the prefix (scripts/03b) nor copied (scripts/01)"
fi
PU="$USER"   # Wine profile name

rm -f -- "$WINEPREFIX/.swl-settings"   # an interrupted run is repeated by the next update
if swl_prefix_outdated; then
    swl_log "updating the prefix for $(wine --version)"
    # Without these overrides Wine registers its own mscoree over the native .NET.
    WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}mscoree,mshtml=d" wine wineboot -u
    wineserver -k || true   # finishes pending file changes; waiting would never end (FlexNet service)
fi

import_reg() {
    local file="$1" win_path
    [[ -f "$file" && -r "$file" ]] || swl_die "cannot read registry file $file"
    win_path=$(winepath -w "$file") && [[ -n "$win_path" ]] ||
        swl_die "cannot convert registry path $file"
    swl_log "import: ${file##*/}"
    wine regedit /S "$win_path" || swl_die "could not import registry file $file"
}

if [[ $COPY == 1 ]]; then
H="$W/hives"
[[ -d "$H" ]] || swl_die "Windows registry hives missing (run scripts/01-copy-from-windows.sh)"
exec {copy_lock}<"$H"
flock "$copy_lock"
[[ ! -e "$H/.swl-copy-incomplete" ]] ||
    swl_die "Windows copy is incomplete (rerun scripts/01-copy-from-windows.sh)"

if [[ -f "$H/.swl-windows-user" ]]; then
    IFS= read -r WU < "$H/.swl-windows-user" ||
        swl_die "cannot read the saved Windows profile (rerun scripts/01-copy-from-windows.sh)"
    [[ -z "$SWL_WIN_USER" || "$SWL_WIN_USER" == "$WU" ]] ||
        swl_die "SWL_WIN_USER differs from the copied profile '$WU' (rerun scripts/01-copy-from-windows.sh to change it)"
elif [[ -n "$SWL_WIN_USER" ]]; then
    WU="$SWL_WIN_USER"
else
    # Older copies have no profile marker. Only infer the source if it is unambiguous.
    WU=""
    for path in "$W/Users"/*; do
        [[ -d "$path" ]] || continue
        [[ -z "$WU" ]] || swl_die "multiple Windows profiles in this older copy (set SWL_WIN_USER or run scripts/01-copy-from-windows.sh)"
        WU=${path##*/}
    done
    WU="${WU:-$USER}"
fi
swl_valid_windows_user "$WU" || swl_die "invalid Windows profile in $W"
for hive in "$H/"{SOFTWARE,SYSTEM,NTUSER.DAT}; do
    [[ -f "$hive" && -r "$hive" ]] || swl_die "cannot read copied registry hive $hive"
done

# 1. registry extraction (output contains your serial number: it stays in $SWL_REGOUT, never in git)
HIVE_PATH=$(realpath -e -- "$H")
REG_SOURCE=$(printf '%s\n' "$HIVE_PATH" "$WU"
    stat -c '%d:%i:%s:%y:%z' -- "$H/"{SOFTWARE,SYSTEM,NTUSER.DAT})
REG_MARKER="$SWL_REGOUT/.swl-registry-source"
if [[ ! -f "$SWL_REGOUT/40-hklm-services.reg" || "${SWL_REEXTRACT:-0}" == 1 ||
      ! -f "$REG_MARKER" || "$(cat -- "$REG_MARKER")" != "$REG_SOURCE" ]]; then
    PY="${SWL_PYTHON:-$SWL_DATA/venv/bin/python}"
    if [[ ! -x "$PY" ]]; then
        swl_log "creating Python venv for the hive parser"
        python3 -m venv "$SWL_DATA/venv"
        "$SWL_DATA/venv/bin/pip" -q install regipy
        PY="$SWL_DATA/venv/bin/python"
    fi
    swl_log "extracting registry data (a few minutes)"
    rm -f -- "$REG_MARKER"
    (umask 077; "$PY" -I "$SWL_REPO/scripts/extract_registry.py" "$H" "$WU" "$SWL_REGOUT")
    [[ -f "$SWL_REGOUT/40-hklm-services.reg" ]] || swl_die "registry extraction did not complete"
    (umask 077; printf '%s\n' "$REG_SOURCE" > "$REG_MARKER")
fi

# 2. files
link_tree() (  # hard-link program folders (read-only in use); falls back to copy across filesystems
    local rel="$1" parent dst tmp
    [[ -e "$W/$rel" ]] || return 0
    parent="$C/$(dirname "$rel")"; dst="$C/$rel"
    mkdir -p "$parent"
    [[ ! -e "$dst" && ! -L "$dst" ]] || return 0
    tmp=$(mktemp -d "$parent/.swl-copy.XXXXXXXX") || return 1
    trap 'rm -rf -- "$tmp"' EXIT
    trap 'exit 1' HUP INT TERM
    swl_log "link: $rel"
    if ! cp -al -- "$W/$rel" "$tmp/tree" 2>/dev/null; then
        rm -rf -- "$tmp/tree" || return 1
        cp -a -- "$W/$rel" "$tmp/tree" || return 1
    fi
    # Never replace a destination created by another process during the copy.
    mv -T -n -- "$tmp/tree" "$dst" || return 1
    [[ ! -e "$tmp/tree" && ! -L "$tmp/tree" ]] || {
        swl_warn "destination appeared while copying: $dst"
        return 1
    }
)
copy_tree() {  # real copies for data SOLIDWORKS writes to
    local src="$1" dst="$2"
    [[ -e "$W/$src" ]] || return 0
    mkdir -p "$C/$dst"
    swl_log "copy: $src"
    rsync -a --ignore-existing "$W/$src/" "$C/$dst/"
}
link_tree "Program Files/SOLIDWORKS Corp/SOLIDWORKS"
link_tree "Program Files/SOLIDWORKS Corp/eDrawings"
link_tree "Program Files/Common Files/eDrawings2026"
link_tree "Program Files/Common Files/SOLIDWORKS Shared"
link_tree "Program Files/Common Files/Macrovision Shared"
link_tree "Program Files (x86)/Common Files/SOLIDWORKS Shared"
for v in "$W/Program Files (x86)/Microsoft/EdgeWebView/Application"/*; do
    [[ -d "$v" ]] && link_tree "Program Files (x86)/Microsoft/EdgeWebView/Application/$(basename "$v")"
done
copy_tree "ProgramData/SOLIDWORKS" "ProgramData/SOLIDWORKS"
copy_tree "ProgramData/regid.1995-09.com.solidworks" "ProgramData/regid.1995-09.com.solidworks"
copy_tree "SOLIDWORKS Data" "SOLIDWORKS Data"
copy_tree "Users/$WU/AppData/Roaming/SOLIDWORKS" "users/$PU/AppData/Roaming/SOLIDWORKS"
copy_tree "Users/$WU/AppData/Local/SolidWorks" "users/$PU/AppData/Local/SolidWorks"

# 3. registry
for r in "$SWL_REGOUT"/*.reg; do
    import_reg "$r"
done
# Windows paths under the old profile name -> this prefix's profile
if [[ "$WU" != "$PU" ]]; then
    swl_warn "your Windows user name '$WU' is not '$PU': SOLIDWORKS may still look for files in C:\\Users\\$WU. If something is not found, check Tools > Options > File Locations."
fi
fi  # COPY

# FlexNet trusted storage folder. Dassault's installer (FNP_Act_Installer) creates it; the FlexNet
# client refuses to compute a computer identifier ("Failed to obtain a computer identifier") without it.
mkdir -p "$C/ProgramData/FLEXnet"
import_reg "$SWL_REPO/config/wine-tweaks.reg"

# 4. fonts: Wine loads every font in C:\windows\Fonts at start-up; Windows' own versions replace
#    the older winetricks corefonts copies
if compgen -G "$W/fonts/*" >/dev/null; then
    swl_log "fonts ($(ls "$W/fonts" | wc -l))"
    cp -f "$W"/fonts/* "$C/windows/Fonts/"
fi
# Without Windows' own Segoe UI (installer route) parts of the UI fall back to a serif font:
# substitute Tahoma, which Wine ships and uses for its own UI
if ! compgen -G "$C/windows/Fonts/segoeui*.ttf" >/dev/null; then
    swl_log "no Segoe UI font: substituting Tahoma"
    for f in "Segoe UI" "Segoe UI Semibold" "Segoe UI Light" "Segoe UI Semilight"; do
        wine reg add 'HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes' /v "$f" /t REG_SZ /d Tahoma /f >/dev/null
        # .NET windows (WPF) and web pages use DirectWrite, which has a list of its own (patch 0080). Without
        # an entry WPF draws a box instead of "-". Arial, because Wine's bold Tahoma has a thin "fi".
        wine reg add 'HKCU\Software\Wine\DirectWrite\Replacements' /v "$f" /t REG_MULTI_SZ /d 'Arial\0Tahoma' /f >/dev/null
    done
fi
# The same for Microsoft Sans Serif, the font of older dialogs. Wine would take Arial, which is wider and
# taller, and labels that just fit on Windows are cut off. Tahoma gives dialogs the size they have on Windows.
if [[ -z "$(find "$C/windows/Fonts" -iname 'micross.ttf' -print -quit)" ]]; then
    swl_log "no Microsoft Sans Serif font: substituting Tahoma"
    wine reg add 'HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes' /v "Microsoft Sans Serif" /t REG_SZ /d Tahoma /f >/dev/null
fi

# 5. File > Share remembers where it was closed. Before patch 0094 that was the corner of the screen;
#    without a stored position it opens like on Windows.
dialogs='HKCU\Software\SolidWorks\SOLIDWORKS 2026\User Interface\Dialogs'
if wine reg query "$dialogs" /v WFShareDialog 2>/dev/null | grep -qE 'REG_SZ[[:space:]]+0,0,'; then
    swl_log "File > Share: forgetting the position in the corner"
    wine reg delete "$dialogs" /v WFShareDialog /f >/dev/null
fi
# 6. Proxies for the WMI interfaces (patch 0133). A new prefix has them; an older one doesn't get them by itself.
for r in regsvr32 'C:\windows\syswow64\regsvr32.exe'; do
    wine "$r" /s actxprxy.dll >/dev/null || swl_warn "could not register actxprxy.dll with $r"
done
swl_install_aero2   # missing in installations from before 10 December 2026
swl_install_gecko
wineserver -k 2>/dev/null || true   # services (FlexNet) keep running, so -w would never return
swl_settings_id > "$WINEPREFIX/.swl-settings"
swl_log "prefix populated"
