#!/usr/bin/env bash
# Copy an installed SOLIDWORKS (and the pieces it needs) from a Windows partition.
#
# Nothing is changed on the Windows side; mount it read-only, e.g.
#   udisksctl mount -b /dev/nvme0n1pX -o ro
# The copy mirrors Windows paths under $SWL_WINCOPY. Registry hives are copied too,
# so scripts/extract_registry.py can pull out the SOLIDWORKS keys.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
swl_find_windows
M="$SWL_WIN_MNT"
WU="${SWL_WIN_USER:-$USER}"
swl_valid_windows_user "$WU" || swl_die "SWL_WIN_USER must name one Windows profile directory"
U="$M/Users/$WU"
if [[ ! -d "$U" ]]; then
    profiles=$(find "$M/Users" -mindepth 1 -maxdepth 1 -type d ! -name Public ! -name 'Default*' ! -name 'All Users' \
        -printf "'%f' " 2>/dev/null) || true
    swl_die "there is no Windows user '$WU' on $M. Set SWL_WIN_USER to one of these: ${profiles:-(none found)}"
fi
[[ -f "$M/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe" ]] ||
    swl_die "SLDWORKS.exe not found on the Windows partition at $M"
H="$SWL_WINCOPY/hives"
for hive in "$M/Windows/System32/config/"{SOFTWARE,SYSTEM} "$U/NTUSER.DAT"; do
    [[ -f "$hive" && -r "$hive" ]] || swl_die "cannot read Windows registry hive $hive"
done
mkdir -p "$H"
exec {copy_lock}<"$H"
flock "$copy_lock"
# If interrupted, the app files, user data, and registry hives may be from different runs.
touch -- "$H/.swl-copy-incomplete"

progress=()
[[ ! -t 1 ]] || progress=(--info=progress2 --no-inc-recursive)

cp_tree() {
    local rel="$1"
    if [[ ! -e "$M/$rel" ]]; then swl_log "skip (not present): $rel"; return; fi
    mkdir -p "$SWL_WINCOPY/$(dirname "$rel")"
    swl_log "copy: $rel"
    rsync -a "${progress[@]}" "$M/$rel" "$SWL_WINCOPY/$(dirname "$rel")/"
}

cp_tree "Program Files/SOLIDWORKS Corp/SOLIDWORKS"
cp_tree "Program Files/SOLIDWORKS Corp/eDrawings"
cp_tree "Program Files/Common Files/eDrawings2026"
cp_tree "Program Files/Common Files/SOLIDWORKS Shared"
cp_tree "Program Files/Common Files/Macrovision Shared"
cp_tree "Program Files (x86)/Common Files/SOLIDWORKS Shared"
cp_tree "ProgramData/SOLIDWORKS"
cp_tree "ProgramData/regid.1995-09.com.solidworks"
cp_tree "SOLIDWORKS Data"
cp_tree "Users/$WU/AppData/Roaming/SOLIDWORKS"
cp_tree "Users/$WU/AppData/Local/SolidWorks"

# Microsoft Edge WebView2 runtime (newest version present)
WV="$M/Program Files (x86)/Microsoft/EdgeWebView/Application"
versions=()
for path in "$WV"/*; do
    ver=${path##*/}
    if [[ -d "$path" && "$ver" =~ ^[0-9]+(\.[0-9]+)+$ ]]; then
        versions+=("$ver")
    fi
done
if ((${#versions[@]})); then
    ver=$(printf '%s\n' "${versions[@]}" | sort -V | tail -n 1)
    cp_tree "Program Files (x86)/Microsoft/EdgeWebView/Application/$ver"
fi

# Fonts from the user's own Windows: Segoe UI etc. for the UI, and fonts documents use
# (Century Gothic is SOLIDWORKS' default annotation font; it ships with Office, not Windows).
mkdir -p "$SWL_WINCOPY/fonts"
swl_log "copy: Windows fonts"
rsync -a --include='*.[tT][tT][fF]' --include='*.[tT][tT][cC]' --include='*.[oO][tT][fF]' --exclude='*' \
    "$M/Windows/Fonts/" "$SWL_WINCOPY/fonts/"

# Registry hives (read-only copies)
install -m 600 -- "$M/Windows/System32/config/"{SOFTWARE,SYSTEM} "$U/NTUSER.DAT" "$H/"
printf '%s\n' "$WU" > "$H/.swl-windows-user"
rm -- "$H/.swl-copy-incomplete"
swl_log "done: $(du -sh "$SWL_WINCOPY" | cut -f1) in $SWL_WINCOPY"
