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
U="$M/Users/$WU"
[[ -d "$U" ]] || swl_die "Windows profile $U not found (set SWL_WIN_USER)"
mkdir -p "$SWL_WINCOPY/hives"

cp_tree() {
    local rel="$1"
    if [[ ! -e "$M/$rel" ]]; then swl_log "skip (not present): $rel"; return; fi
    mkdir -p "$SWL_WINCOPY/$(dirname "$rel")"
    swl_log "copy: $rel"
    rsync -a "$M/$rel" "$SWL_WINCOPY/$(dirname "$rel")/"
}

cp_tree "Program Files/SOLIDWORKS Corp/SOLIDWORKS"
cp_tree "Program Files/SOLIDWORKS Corp/eDrawings"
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
if [[ -d "$WV" ]]; then
    ver=$(ls "$WV" | grep -E '^[0-9]+\.' | sort -V | tail -1)
    [[ -n "$ver" ]] && cp_tree "Program Files (x86)/Microsoft/EdgeWebView/Application/$ver"
fi

# Windows UI fonts (Segoe UI etc.) from the user's own Windows, for correct UI metrics
mkdir -p "$SWL_WINCOPY/fonts"
for f in segoeui.ttf segoeuib.ttf segoeuii.ttf segoeuil.ttf segoeuisl.ttf segoeuiz.ttf seguibl.ttf seguibli.ttf \
         seguili.ttf seguisb.ttf seguisbi.ttf seguisli.ttf seguisym.ttf seguiemj.ttf seguihis.ttf segmdl2.ttf \
         SegoeIcons.ttf tahoma.ttf tahomabd.ttf micross.ttf consola.ttf consolab.ttf consolai.ttf consolaz.ttf; do
    [[ -f "$M/Windows/Fonts/$f" ]] && cp -u "$M/Windows/Fonts/$f" "$SWL_WINCOPY/fonts/"
done

# Registry hives (read-only copies)
cp "$M/Windows/System32/config/SOFTWARE" "$SWL_WINCOPY/hives/SOFTWARE"
cp "$M/Windows/System32/config/SYSTEM"   "$SWL_WINCOPY/hives/SYSTEM"
cp "$U/NTUSER.DAT"                       "$SWL_WINCOPY/hives/NTUSER.DAT"
swl_log "done: $(du -sh "$SWL_WINCOPY" | cut -f1) in $SWL_WINCOPY"
