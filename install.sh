#!/usr/bin/env bash
# Install SOLIDWORKS on Linux from Dassault's installer, start to finish:
#
#   ./install.sh ~/Downloads/SolidWorksSetup2026.exe [--accept-eula] [--no-deps]
#   ./install.sh --media "/path/to/SOLIDWORKS download" [--no-deps]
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

SETUP="" MEDIA="" EULA=() DEPS=1
while (($#)); do
    case "$1" in
        --accept-eula) EULA=(--accept-eula) ;;
        --no-deps) DEPS=0 ;;
        --media)
            [[ $# -ge 2 && -n "$2" ]] || swl_die "--media requires a directory"
            MEDIA="$2"; shift ;;
        -h|--help) sed -n '2,21p' "$0"; exit 0 ;;
        -*) swl_die "unknown option: $1" ;;
        *) [[ -z "$SETUP" ]] || swl_die "only one setup executable can be specified"; SETUP="$1" ;;
    esac
    shift
done
[[ -n "$SETUP" || -n "$MEDIA" ]] || swl_die "usage: $0 <SolidWorksSetupYYYY.exe> [--accept-eula] [--no-deps], or $0 --media DIR [--no-deps]"
if [[ -n "$SETUP" ]]; then
    [[ -f "$SETUP" ]] || swl_die "no such setup executable: $SETUP"
    SETUP="$(readlink -f -- "$SETUP")"
fi
if [[ -n "$MEDIA" ]]; then
    dir=$(swl_media_root "$MEDIA") && swl_core_msi "$dir" >/dev/null ||
        swl_die "SOLIDWORKS MSI not found in media directory: $MEDIA"
    MEDIA=$(readlink -f -- "$MEDIA")
fi
[[ $EUID != 0 ]] || swl_die "run as your normal user, not root (sudo is used only for packages)"

step() { printf '\n\033[1;32m==> %s\033[0m\n' "$*" >&2; }

media_complete() {  # every external cabinet listed in the SOLIDWORKS MSI is readable
    local dir msi d cabinets cab file
    local -A available=()
    dir=$(swl_media_root "$1") || return 1
    msi=$(swl_core_msi "$dir") || return 1
    d="$dir/${msi%/*}"
    if ! cabinets=$(
        msiinfo export "$dir/$msi" Media |
            awk -F'\t' 'NR > 3 { print $4 } END { if (NR <= 3) exit 1 }'
    ); then
        swl_warn "Could not read the MSI Media table: $dir/$msi"
        return 1
    fi
    while IFS= read -r -d '' file; do
        available["${file,,}"]=1
    done < <(find "$d" -maxdepth 1 -xtype f -readable -printf '%f\0')
    while IFS= read -r cab; do
        [[ -n "$cab" && "$cab" != \#* ]] || continue
        if [[ -z "${available[${cab,,}]:-}" ]]; then
            swl_warn "Missing or unreadable cabinet: $d/$cab"
            return 1
        fi
    done <<< "$cabinets"
    return 0
}

if [[ $DEPS == 1 ]]; then
    step "1/7 system packages"
    "$REPO/scripts/00-install-deps.sh"
fi

SW_EXE="$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
install_pending="$WINEPREFIX/.swl-media-install-pending"
needs_install=0
if [[ ! -f "$SW_EXE" || -f "$install_pending" ]]; then
    needs_install=1
    command -v msiinfo >/dev/null || swl_die "msitools (msiinfo) is required to check the SOLIDWORKS installation media"
    if [[ -n "$MEDIA" ]]; then
        media_complete "$MEDIA" || swl_die "SOLIDWORKS media is incomplete or unreadable: $MEDIA"
    fi
fi

# Collect the serial before the Wine build, and share it with steps 4 and 5.
tmp_serial=""
cleanup() { if [[ -n "$tmp_serial" ]]; then rm -f "$tmp_serial"; fi; }
trap cleanup EXIT
if [[ $needs_install == 1 ]]; then
    if [[ -n "${SW_SERIAL_FILE:-}" ]]; then
        [[ -f "$SW_SERIAL_FILE" && -r "$SW_SERIAL_FILE" ]] || swl_die "SW_SERIAL_FILE must point to a readable file"
    else
        read -rsp "SOLIDWORKS serial number (24 characters, spaces allowed): " serial ||
            swl_die "Could not read the serial number. Set SW_SERIAL_FILE for a noninteractive install."
        echo
        tmp_serial=$(mktemp)
        chmod 600 "$tmp_serial"
        printf '%s\n' "$serial" > "$tmp_serial"
        unset serial
        export SW_SERIAL_FILE="$tmp_serial"
    fi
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

# Bind selections to the setup, core MSI content, and metadata for the media tree.
media_snapshot() {
    local dir msi core_digest
    dir=$(swl_media_root "$1") || return 1
    msi=$(swl_core_msi "$dir") || return 1
    core_digest=$(sha256sum < "$dir/$msi") || return 1
    {
        printf '%s\0%s\0' "$dir" "$core_digest"
        find "$dir" -printf '%P\t%s\t%T@\t%y\0' | LC_ALL=C sort -z
    } | sha256sum | cut -d' ' -f1
}
media_cache="$SWL_DATA/media-selections-explicit"
selection=""
if [[ -n "$SETUP" ]]; then
    selection="$media_cache/$(sha256sum < "$SETUP" | cut -d' ' -f1)"
fi

step "4/7 download with the SOLIDWORKS Installation Manager"
if [[ $needs_install == 0 ]]; then
    swl_log "SOLIDWORKS is already installed, no download needed"
else
    if [[ -z "$MEDIA" && -n "$selection" && -f "$selection" ]]; then
        mapfile -d '' -t saved < "$selection"
        if [[ ${#saved[@]} == 2 && -d "${saved[0]}" ]] &&
           [[ "$(media_snapshot "${saved[0]}")" == "${saved[1]}" ]] && media_complete "${saved[0]}" 2>/dev/null; then
            MEDIA="${saved[0]}"
        fi
    fi
    if [[ -z "$MEDIA" ]]; then
        if ! "$REPO/scripts/03a-download-media.sh" "$SETUP" "${EULA[@]}"; then
            swl_die "Download did not finish. If complete media is already available, rerun with --media DIR."
        fi
        # The manager does not expose a verified destination; list possible folders but
        # never infer which version it downloaded from timestamps or unrelated changes.
        declare -A listed=()
        wine_user="$WINEPREFIX/drive_c/users/${USER:-$(id -un)}"
        roots=("$wine_user/Downloads/SOLIDWORKS Downloads" "$wine_user/Documents/SOLIDWORKS Downloads")
        if [[ -n "${HOME:-}" ]]; then
            roots+=("$HOME/Downloads/SOLIDWORKS Downloads" "$HOME/Documents/SOLIDWORKS Downloads")
        fi
        for root in "${roots[@]}"; do
            for d in "$root"/*/; do
                [[ -d "$d" ]] || continue
                d="$(readlink -f -- "$d")" || continue
                [[ -z "${listed[$d]:-}" ]] || continue
                listed["$d"]=1
                if media_complete "$d" 2>/dev/null; then
                    swl_log "possible media directory (confirm version): $d"
                fi
            done
        done
        if [[ -t 0 ]]; then
            read -r -p "Enter the downloaded SOLIDWORKS media directory: " MEDIA
        else
            swl_die "Choose the downloaded version and rerun with --media DIR (and the same setup executable to remember the selection)."
        fi
    fi
    [[ -n "$MEDIA" ]] && dir=$(swl_media_root "$MEDIA") && swl_core_msi "$dir" >/dev/null ||
        swl_die "SOLIDWORKS MSI not found. Rerun with --media DIR pointing to the downloaded media."
    MEDIA=$(readlink -f -- "$MEDIA")
    media_complete "$MEDIA" || swl_die "SOLIDWORKS media is incomplete or unreadable: $MEDIA"
    swl_log "using selected media: $MEDIA"
    if [[ -n "$selection" ]]; then
        fingerprint=$(media_snapshot "$MEDIA") || swl_die "Could not read the selected media: $MEDIA"
        mkdir -p "$media_cache"
        tmp_selection=$(mktemp "$selection.XXXXXXXX")
        printf '%s\0%s\0' "$MEDIA" "$fingerprint" > "$tmp_selection"
        mv -f -- "$tmp_selection" "$selection"
    fi
fi

step "5/7 install"
if [[ $needs_install == 0 ]]; then
    swl_log "already installed"
else
    [[ ! -f "$install_pending" ]] || swl_log "retrying unfinished installation"
    touch -- "$install_pending"
    "$REPO/scripts/03b-install-from-media.sh" "$MEDIA"
    rm -f -- "$install_pending"
fi

step "6/7 finish the prefix"
"$REPO/scripts/04-populate-prefix.sh" --no-copy

step "7/7 menu entry"
"$REPO/bin/solidworks" --install-desktop

cat >&2 <<EOF

SOLIDWORKS is installed. Start it from the application menu ("SOLIDWORKS") or with
    $REPO/bin/solidworks
On the first start SOLIDWORKS asks you to activate the licence (the Wine prefix counts as a new
computer; deactivate it with Help > Licenses > Deactivate before deleting the prefix) and to
choose the units and dimension standard for the default templates.
The selected installation files can be deleted once you no longer need to reinstall.
Media directory: ${MEDIA:-not selected in this run}
EOF
