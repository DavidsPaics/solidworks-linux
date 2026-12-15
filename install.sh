#!/usr/bin/env bash
# Install SOLIDWORKS on Linux from Dassault's installer, start to finish:
#
#   ./install.sh ~/Downloads/SolidWorksSetup2026.exe [--accept-eula] [--no-deps]
#
# 1. system packages (sudo)                     scripts/00-install-deps.sh   (skip: --no-deps)
# 2. patched Wine, built from source            scripts/02-build-wine.sh     (~20 min)
# 3. Wine prefix with .NET 4.8 and runtimes     scripts/03-setup-prefix.sh   (~20 min)
# 4. download with the Installation Manager     scripts/03a-download-media.sh (~10 GB)
# 5. install from the downloaded files          scripts/03b-install-from-media.sh
# 6. licensing folder, Wine settings, fonts     scripts/04-populate-prefix.sh --no-copy
# 7. menu entry and file associations           bin/solidworks --install-desktop
#
# Every step is skipped when its result already exists, so after a failure just run it again.
# The serial number is asked for once (or read from the file in $SW_SERIAL_FILE). The licence
# agreement: without --accept-eula the Installation Manager window waits for you to tick it and
# press "Download Now"; --accept-eula means you accept the SOLIDWORKS licence agreement.
set -euo pipefail
REPO="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
source "$REPO/lib/common.sh"

SETUP="" EULA=() DEPS=1
for a in "$@"; do
    case "$a" in
        --accept-eula) EULA=(--accept-eula) ;;
        --no-deps) DEPS=0 ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) SETUP="$a" ;;
    esac
done
[[ -n "$SETUP" && -f "$SETUP" ]] || swl_die "usage: $0 <SolidWorksSetupYYYY.exe> [--accept-eula] [--no-deps]  (the installer from solidworks.com / your reseller)"
SETUP="$(readlink -f "$SETUP")"
[[ $EUID != 0 ]] || swl_die "run as your normal user, not root (sudo is used only for packages)"

step() { printf '\n\033[1;32m==> %s\033[0m\n' "$*" >&2; }

if [[ $DEPS == 1 ]]; then
    step "1/7 system packages"
    "$REPO/scripts/00-install-deps.sh"
fi

step "2/7 patched Wine"
if [[ -x "$SWL_WINE_DIR/bin/wine" && "$(cat "$SWL_WINE_DIR/.swl-build" 2>/dev/null)" == "$(swl_wine_build_id)" ]]; then
    swl_log "already built: $("$SWL_WINE_DIR/bin/wine" --version)"
else
    "$REPO/scripts/02-build-wine.sh"
fi

step "3/7 Wine prefix"
if [[ -f "$WINEPREFIX/drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll" && -f "$WINEPREFIX/.swl-prefix-ready" ]]; then
    swl_log "already set up: $WINEPREFIX"
else
    "$REPO/scripts/03-setup-prefix.sh"
    touch "$WINEPREFIX/.swl-prefix-ready"
fi

# serial number: once, into a private temporary file shared by steps 4 and 5
tmp_serial=""
cleanup() { if [[ -n "$tmp_serial" ]]; then rm -f "$tmp_serial"; fi; }
trap cleanup EXIT
SW_EXE="$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
find_media() {  # newest download folder that holds the SOLIDWORKS MSI
    local d
    while IFS= read -r d; do
        [[ -f "$d/swwi/data/solidworks.msi" ]] && { echo "${d%/}"; return 0; }
    done < <(ls -td "$WINEPREFIX/drive_c/users/$USER/Downloads/SOLIDWORKS Downloads/"*/ 2>/dev/null)
    return 0
}
if [[ ! -f "$SW_EXE" ]]; then
    command -v msiinfo >/dev/null || swl_die "msitools (msiinfo) is required to check the SOLIDWORKS installation media"
    if [[ -z "${SW_SERIAL_FILE:-}" ]]; then
        tmp_serial=$(mktemp); chmod 600 "$tmp_serial"
        read -rsp "SOLIDWORKS serial number (24 characters, spaces allowed): " s; echo
        printf '%s\n' "$s" > "$tmp_serial"; unset s
        export SW_SERIAL_FILE="$tmp_serial"
    fi
fi

media_complete() {  # every external cabinet listed in the SOLIDWORKS MSI is present
    local d="$1/swwi/data" cabinets cab
    cabinets=$(
        msiinfo export "$d/solidworks.msi" Media 2>/dev/null |
            awk -F'\t' 'NR > 3 { print $4 } END { if (NR <= 3) exit 1 }'
    ) || return 1
    while IFS= read -r cab; do
        [[ -n "$cab" && "$cab" != \#* ]] || continue
        [[ -n "$(find "$d" -maxdepth 1 -xtype f -iname "$cab" -print -quit)" ]] || return 1
    done <<< "$cabinets"
    return 0
}

step "4/7 download with the SOLIDWORKS Installation Manager"
MEDIA="$(find_media)"
if [[ -f "$SW_EXE" ]]; then
    swl_log "SOLIDWORKS is already installed, no download needed"
elif [[ -n "$MEDIA" ]] && media_complete "$MEDIA"; then
    swl_log "already downloaded: $MEDIA"
else
    "$REPO/scripts/03a-download-media.sh" "$SETUP" "${EULA[@]}"
    MEDIA="$(find_media)"
    [[ -n "$MEDIA" ]] || swl_die "the download folder was not found under $WINEPREFIX/drive_c/users/$USER/Downloads/SOLIDWORKS Downloads"
    media_complete "$MEDIA" || swl_die "downloaded SOLIDWORKS media is incomplete or unreadable: $MEDIA"
fi

step "5/7 install"
if [[ -f "$SW_EXE" ]]; then
    swl_log "already installed"
else
    "$REPO/scripts/03b-install-from-media.sh" "$MEDIA"
fi

step "6/7 finish the prefix"
"$REPO/scripts/04-populate-prefix.sh" --no-copy

if [[ -n "$MEDIA" ]]; then MEDIA="$(readlink -f "$MEDIA")"; fi

step "7/7 menu entry"
"$REPO/bin/solidworks" --install-desktop

cat >&2 <<EOF

SOLIDWORKS is installed. Start it from the application menu ("SOLIDWORKS") or with
    $REPO/bin/solidworks
On the first start SOLIDWORKS asks you to activate the licence (the Wine prefix counts as a new
computer; deactivate it with Help > Licenses > Deactivate before deleting the prefix) and to
choose the units and dimension standard for the default templates.
The downloaded installation files (~10 GB) are in
    ${MEDIA:-~/Downloads/SOLIDWORKS Downloads}
and can be deleted once you no longer need to reinstall.
EOF
