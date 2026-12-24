#!/usr/bin/env bash
# Install SOLIDWORKS from the Installation Manager or existing installation media.
set -euo pipefail
REPO="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
source "$REPO/lib/common.sh"

usage() {
    cat <<'EOF'
Usage
  ./install.sh SETUP.exe [--accept-eula] [--no-addins] [--[no-]3dexperience] [--no-deps]
  ./install.sh --media DIR [SETUP.exe] [--no-addins] [--[no-]3dexperience] [--no-deps]
  ./install.sh --3dexperience
  ./install.sh --serial

  --media DIR    Install from existing media. Pass SETUP.exe as well to
                 remember the media folder for retries with that executable.
  --accept-eula  Accept the SOLIDWORKS licence agreement for the download.
  --no-addins    Leave out Flow Simulation, Plastics, CAM (6.6 GB) and the
                 3DEXPERIENCE Marketplace.
  --3dexperience, --no-3dexperience
                 Answer the question whether you also want to use a
                 3DEXPERIENCE platform (PDM). Without other options, add it to
                 an installed SOLIDWORKS.
  --no-deps      Skip installing the required system packages with sudo.
  --serial       Enter the serial number again for an installed SOLIDWORKS,
                 for example after a typing mistake. Changes nothing else.

Set SW_SERIAL_FILE to a private file with your serial number for a
noninteractive install from existing media.
EOF
}

SETUP="" MEDIA="" EULA=() DEPS=1 NEW_SERIAL=0 USE_3DX=""
while (($#)); do
    case "$1" in
        --accept-eula) EULA=(--accept-eula) ;;
        --no-addins) export SWL_ADDINS=0 ;;
        --no-deps) DEPS=0 ;;
        --3dexperience) USE_3DX=1 ;;
        --no-3dexperience) USE_3DX=0 ;;
        --serial) NEW_SERIAL=1 ;;
        --media)
            [[ $# -ge 2 && -n "$2" ]] || swl_die "--media requires a directory"
            MEDIA="$2"; shift ;;
        -h|--help) usage; exit 0 ;;
        -*) swl_die "unknown option: $1" ;;
        *) [[ -z "$SETUP" ]] || swl_die "only one setup executable can be specified"; SETUP="$1" ;;
    esac
    shift
done
SW_EXE="$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
install_pending="$WINEPREFIX/.swl-media-install-pending"
tmp_serial=""
cleanup() { if [[ -n "$tmp_serial" ]]; then rm -f "$tmp_serial"; fi; }
trap cleanup EXIT
check_serial_length() {
    local length
    length=$(LC_ALL=C tr -cd 'A-Za-z0-9' < "$SW_SERIAL_FILE" | wc -c)
    [[ $length -eq 24 ]] ||
        swl_die "the serial number must contain 24 letters or digits, not $length (in $SW_SERIAL_FILE)"
}
if [[ $NEW_SERIAL == 1 ]]; then
    [[ -z "$SETUP$MEDIA" ]] || swl_die "--serial cannot be combined with an installation"
    [[ $EUID != 0 ]] || swl_die "run as your normal user, not root"
    [[ -f "$SW_EXE" && ! -f "$install_pending" ]] ||
        swl_die "SOLIDWORKS is not installed yet. The installation asks for the serial number."
    swl_require_closed
    if [[ -z "${SW_SERIAL_FILE:-}" ]]; then
        tmp_serial=$(mktemp)                    # readable only by this user
        swl_ask_serial "$tmp_serial" || swl_die "no serial number was entered"
        SW_SERIAL_FILE="$tmp_serial"
    fi
    [[ -f "$SW_SERIAL_FILE" && -r "$SW_SERIAL_FILE" ]] || swl_die "SW_SERIAL_FILE must point to a readable file"
    check_serial_length
    swl_store_serial "$SW_SERIAL_FILE"
    swl_log "the serial number is saved. SOLIDWORKS checks it at the next start"
    exit 0
fi
marker_3dx="$WINEPREFIX/.swl-3dexperience"
note_3dx() {
    command -v firefox >/dev/null || swl_warn "3DEXPERIENCE needs Firefox. Install it before the first start."
    cat >&2 <<EOF

Start "3DEXPERIENCE for SOLIDWORKS" from the application menu, or
    $REPO/bin/solidworks --3dexperience ADDRESS_OF_YOUR_PLATFORM
Sign in and start "Design with SOLIDWORKS" there. The first time, the platform offers the 3DEXPERIENCE
Launcher: download it, and it is installed by itself. It then installs the connector for SOLIDWORKS.
After that, SOLIDWORKS connects by itself when you start it as usual.
EOF
}
if [[ -z "$SETUP" && -z "$MEDIA" ]]; then
    if [[ "$USE_3DX" == 1 && -f "$SW_EXE" && ! -f "$install_pending" ]]; then
        [[ $EUID != 0 ]] || swl_die "run as your normal user, not root"
        touch -- "$marker_3dx"
        "$REPO/bin/solidworks" --install-desktop
        note_3dx
        exit 0
    fi
    if [[ -f "$SW_EXE" && ! -f "$install_pending" ]]; then
        swl_die "SOLIDWORKS is already installed. To update this project and its Wine, run ./update.sh"
    fi
    usage >&2
    exit 1
fi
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

media_complete() {  # check the core MSI's external cabinets and Spatial archive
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
    swl_check_spatial_media "$dir/$msi"
}

if [[ $DEPS == 1 ]]; then
    step "1/7 system packages"
    ! command -v pacman >/dev/null || swl_log "on Arch this updates the whole system too"
    "$REPO/scripts/00-install-deps.sh"
    swl_note_restart
fi

needs_install=0
if [[ ! -f "$SW_EXE" || -f "$install_pending" ]]; then
    needs_install=1
    command -v msiinfo >/dev/null || swl_die "msitools (msiinfo) is required to check the SOLIDWORKS installation media"
    if [[ -n "$MEDIA" ]]; then
        media_complete "$MEDIA" || swl_die "SOLIDWORKS media is incomplete or unreadable: $MEDIA"
    fi
fi

# Find what would stop the installation later on, before the long steps.
if [[ -n "$SETUP" && $needs_install == 1 ]] && command -v 7z >/dev/null; then
    version=$(swl_setup_version "$SETUP") || version=""
    case "$version" in
        "$SWL_SW_YEAR "*) swl_log "setup file: SOLIDWORKS $version" ;;
        "") swl_die "this is not a SOLIDWORKS setup file, or the download is incomplete: $SETUP" ;;
        *) swl_die "this is the setup file for SOLIDWORKS $version, but this project needs $SWL_SW_YEAR: $SETUP" ;;
    esac
fi
if [[ $needs_install == 1 ]]; then
    # About 50 GB in all (see README), less what an earlier, unfinished run has already written.
    space=50
    [[ -z "$MEDIA" ]] || space=$((space - 12))
    [[ ! -d "$SWL_DATA" ]] || space=$((space - $(du -sk -- "$SWL_DATA" 2>/dev/null | cut -f1) / 1048576))
    swl_check_space $((space > 5 ? space : 5))
fi

# Collect the serial before the Wine build, and share it with steps 4 and 5.
if [[ $needs_install == 1 ]]; then
    if [[ -n "${SW_SERIAL_FILE:-}" ]]; then
        [[ -f "$SW_SERIAL_FILE" && -r "$SW_SERIAL_FILE" ]] || swl_die "SW_SERIAL_FILE must point to a readable file"
    else
        tmp_serial=$(mktemp)
        chmod 600 "$tmp_serial"
        swl_ask_serial "$tmp_serial" ||
            swl_die "Could not read the serial number. Set SW_SERIAL_FILE for a noninteractive install."
        # Step 4 may ask again if the Installation Manager refuses it, and step 5 uses the same file.
        export SW_SERIAL_FILE="$tmp_serial" SWL_SERIAL_ASKED=1
    fi
    check_serial_length
fi

if [[ -z "$USE_3DX" && $needs_install == 1 && -t 0 ]]; then
    read -rp "Do you also want to use 3DEXPERIENCE with its PDM connector? You need an account for a platform. [y/N] " answer || answer=""
    [[ "$answer" != [yY]* ]] || USE_3DX=1
fi

# The last steps end every program in the prefix.
check_closed() { [[ $needs_install == 1 ]] || swl_require_closed; }
check_closed

step "2/7 patched Wine"
if [[ -x "$SWL_WINE_DIR/bin/wine" && "$(cat "$SWL_WINE_DIR/.swl-build" 2>/dev/null)" == "$(swl_wine_build_id)" ]]; then
    swl_log "already built: $("$SWL_WINE_DIR/bin/wine" --version)"
else
    "$REPO/scripts/02-build-wine.sh"
fi

step "3/7 Wine prefix"
if [[ -f "$WINEPREFIX/.swl-prefix-ready" ]] && swl_has_dotnet48; then
    swl_log "already set up: $WINEPREFIX"
else
    "$REPO/scripts/03-setup-prefix.sh"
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
        if ! SWL_FROM_INSTALL=1 "$REPO/scripts/03a-download-media.sh" "$SETUP" "${EULA[@]}"; then
            swl_die "The download step did not finish, see above. Run the same command again to continue: finished steps are skipped and downloaded files are kept. If you already have all installation files, use --media DIR."
        fi
        # The manager does not expose a verified destination; list possible folders but
        # never infer which version it downloaded from timestamps or unrelated changes.
        declare -A listed=()
        complete=()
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
                    swl_log "complete installation files (check the version): $d"
                    complete+=("$d")
                fi
            done
        done
        if [[ -t 0 ]]; then
            default=""
            [[ ${#complete[@]} != 1 ]] || default="${complete[0]}"
            while true; do
                [[ -z "$default" ]] || swl_log "press Enter to use $default"
                read -r -p "Folder with the downloaded SOLIDWORKS files: " MEDIA || swl_die "no folder was entered"
                MEDIA=$(swl_typed_path "${MEDIA:-$default}")
                if [[ -d "$MEDIA" ]] && dir=$(swl_media_root "$MEDIA") && swl_core_msi "$dir" >/dev/null; then break; fi
                swl_warn "no SOLIDWORKS installation files found in: ${MEDIA:-(nothing entered)}"
            done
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
    if [[ -n "${SWL_WEBVIEW2_DIR:-}" ]]; then
        swl_use_wine
        swl_prepare_webview2_runtime 1
    fi
    swl_log "already installed"
else
    [[ ! -f "$install_pending" ]] || swl_log "retrying unfinished installation"
    touch -- "$install_pending"
    SWL_FROM_INSTALL=1 "$REPO/scripts/03b-install-from-media.sh" "$MEDIA"
    rm -f -- "$install_pending"
fi

step "6/7 finish the prefix"
check_closed
"$REPO/scripts/04-populate-prefix.sh" --no-copy

step "7/7 menu entry"
[[ "$USE_3DX" != 1 ]] || touch -- "$marker_3dx"
"$REPO/bin/solidworks" --install-desktop

cat >&2 <<EOF

SOLIDWORKS is installed. Start it from the application menu ("SOLIDWORKS") or with
    $REPO/bin/solidworks
On the first start SOLIDWORKS asks you to activate the licence (the Wine prefix counts as a new
computer; deactivate it with Help > Licenses > Deactivate before deleting the prefix) and to
choose the units and dimension standard for the default templates.
If it says that the serial number is incorrect, enter it again with
    $REPO/install.sh --serial
The selected installation files can be deleted once you no longer need to reinstall.
Media directory: ${MEDIA:-not selected in this run}
EOF
[[ "$USE_3DX" != 1 ]] || note_3dx
[[ $DEPS == 0 ]] || swl_note_restart   # the first note is far above by now
