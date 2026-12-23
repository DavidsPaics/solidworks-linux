#!/usr/bin/env bash
# Install SOLIDWORKS into the prefix from installation media, as an alternative to copying an
# existing Windows installation (scripts/01 + 04). Use this when there is no Windows install.
#
#   scripts/03b-install-from-media.sh <media> [product...]
#
# <media> is one of
#  - the folder the Installation Manager downloads to ("Download only", scripts/03a does this):
#    swwi/data/solidworks.msi, eDrawings/, cam/, PreReqs/VBA/, ...
#  - an administrative image or an older extracted installation set: SOLIDWORKS/SolidWorks.Msi,
#    directly or under 64bit/.
# Products (default: cef loginmgr vba core edrawings flow plastics cam marketplace, as far as the media
# has them; SWL_ADDINS=0 leaves out flow, plastics, cam and marketplace; name others to add them:
# exchange and visualize are untested):
#   core cef loginmgr vba edrawings flow plastics cam exchange marketplace visualize
# The serial number is read from the file $SW_SERIAL_FILE, from $SW_SERIAL, or prompted for. It is
# passed to msiexec only and never written to a file by this script (MSI logs contain
# properties, so they are deleted after a summary is extracted; SWL_KEEP_MSI_LOG=1 keeps them,
# mode 600, for debugging).
#
# Under Wine the SOLIDWORKS MSI needs a few table changes (msitools' msibuild applies them to a
# copy): the Spatial interoperability payload is unpacked with 7z instead of the Windows shell's
# zip-folder API, and SOLIDWORKS' own deferred custom actions continue on error (some regsvr32
# registrations fail under Wine; licensing setup is completed by scripts/04 anyway).
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
[[ -d "$WINEPREFIX/drive_c/windows" ]] || swl_die "no prefix at $WINEPREFIX (run scripts/03-setup-prefix.sh)"

# Share the prefix lock with the media downloader and API sweep. Let flock hold it
# so long-lived Wine services never inherit the lock descriptor.
if [[ "${SWL_MEDIA_INSTALL_LOCKED:-0}" != 1 ]]; then
    status=0
    SWL_MEDIA_INSTALL_LOCKED=1 flock -n -E 42 --close "$WINEPREFIX" "$0" "$@" || status=$?
    [[ $status != 42 ]] || swl_die "another operation is using $WINEPREFIX"
    exit "$status"
fi
unset SWL_MEDIA_INSTALL_LOCKED

swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"
command -v msibuild >/dev/null || swl_die "msitools (msibuild) is required"
command -v 7z >/dev/null || swl_die "7z (p7zip/7zip) is required"

MEDIA="${1:?usage: $0 <media folder> [product...]}"
shift
[[ -d "$MEDIA" ]] || swl_die "media folder not found: $MEDIA"
MEDIA="$(swl_media_root "$MEDIA")"
CORE_MSI=$(swl_core_msi "$MEDIA") ||
    swl_die "no SOLIDWORKS MSI under $MEDIA (swwi/data/solidworks.msi or SOLIDWORKS/SolidWorks.Msi)"

# product -> candidate MSI paths relative to the media folder (first one found is used)
declare -A MSIS=(
    [core]="$CORE_MSI"
    [cef]="swcef/CEF for SOLIDWORKS Applications.msi|SWCef/CEF for SOLIDWORKS Applications.msi"
    [loginmgr]="swloginmgr/SOLIDWORKS Login Manager.msi|SWLoginMgr/SOLIDWORKS Login Manager.msi"
    [vba]="PreReqs/VBA/vba71.msi"
    [edrawings]="eDrawings/eDrawings.msi"
    [flow]="Flow Simulation/SOLIDWORKS Flow Simulation.msi"
    [plastics]="plastics/SOLIDWORKS Plastics.msi"
    [cam]="cam/SOLIDWORKS CAM.msi"
    [exchange]="SW3DXExchange/3DEXPERIENCE Exchange for SOLIDWORKS.msi"
    [marketplace]="marketplace/3dexperience marketplace.msi"
    [visualize]="visualize/SOLIDWORKS Visualize.msi"
)
# what the terminal calls them
declare -A LABELS=(
    [core]="SOLIDWORKS" [cef]="CEF (web pages)" [loginmgr]="Login Manager" [vba]="VBA" [VBA-1033]="VBA (English)" [edrawings]="eDrawings"
    [flow]="Flow Simulation" [plastics]="SOLIDWORKS Plastics" [cam]="SOLIDWORKS CAM" [exchange]="3DEXPERIENCE Exchange"
    [marketplace]="3DEXPERIENCE Marketplace" [visualize]="SOLIDWORKS Visualize"
)
ORDER=(cef loginmgr vba core edrawings flow plastics cam exchange marketplace visualize)
# tested under Wine; the others (exchange visualize) are installed only when named on the command line
DEFAULT_PRODUCTS=(cef loginmgr vba core edrawings)
[[ "${SWL_ADDINS:-1}" == 0 ]] || DEFAULT_PRODUCTS+=(flow plastics cam marketplace)

find_msi() {  # find_msi <product> -> relative path of its MSI, or nothing
    local c IFS='|'
    for c in ${MSIS[$1]}; do [[ -f "$MEDIA/$c" ]] && { echo "$c"; return; }; done
    return 0
}

explicit_products=0
if (($#)); then
    explicit_products=1
    PRODUCTS=("$@")
    for p in "${PRODUCTS[@]}"; do
        [[ -n "$p" && -n "${MSIS[$p]:-}" ]] || swl_die "unknown product: $p"
    done
    for p in "${PRODUCTS[@]}"; do
        [[ -n "$(find_msi "$p")" ]] || swl_die "$p: MSI not found in media: $MEDIA"
    done
else
    PRODUCTS=()
    for p in "${DEFAULT_PRODUCTS[@]}"; do [[ -n "$(find_msi "$p")" ]] && PRODUCTS+=("$p"); done
fi
products=""
for p in "${PRODUCTS[@]}"; do products+="${products:+, }${LABELS[$p]}"; done
swl_log "products: $products"
swl_prepare_webview2_runtime 1

want_serial=0
for p in "${PRODUCTS[@]}"; do [[ $p == core ]] && want_serial=1; done
if [[ $want_serial == 1 ]]; then
    swl_check_spatial_media "$MEDIA/$CORE_MSI" || swl_die "SOLIDWORKS media is incomplete: $MEDIA"
    if [[ -n "${SW_SERIAL_FILE:-}" ]]; then SW_SERIAL=$(tr -cd 'A-Za-z0-9' < "$SW_SERIAL_FILE")
    elif [[ -z "${SW_SERIAL:-}" ]]; then
        serial_file=$(mktemp)
        chmod 600 "$serial_file"
        swl_ask_serial "$serial_file" || { rm -f -- "$serial_file"; swl_die "could not read the serial number"; }
        SW_SERIAL=$(cat "$serial_file")
        rm -f -- "$serial_file"
    fi
    SW_SERIAL="${SW_SERIAL//[ -]/}"
    [[ ${#SW_SERIAL} -eq 24 ]] || swl_die "the serial number must contain 24 letters or digits, not ${#SW_SERIAL}"
fi

WORK="$SWL_DATA/msiwork"
mkdir -p "$WORK" "$SWL_LOGS"
C="$WINEPREFIX/drive_c"
# Keep each media set's staged MSI copies available for Windows Installer repair and later retries.
# Include the core MSI content because a media directory may be replaced in place.
core_key=$(sha256sum < "$MEDIA/$(find_msi core)" | cut -d' ' -f1)
media_key=$(printf '%s\0%s' "$MEDIA" "$core_key" | sha256sum | cut -d' ' -f1)
STAGED_MEDIA="$WORK/media/$media_key"

# A media folder for msiexec: the product folder's files symlinked (read-only media is fine)
# plus a writable copy of the MSI, so table changes never touch the media.
stage() (  # stage <relative msi path> -> prints the staged MSI's Windows path
    local rel="$1" src dst name f target copy windows_path
    src="$MEDIA/$(dirname "$rel")"; name="$(basename "$rel")"
    dst="$STAGED_MEDIA/$(dirname "$rel")"
    # a sibling symlink made while staging another product must not be written through (media is read-only input)
    local top="$STAGED_MEDIA/${rel%%/*}"
    if [[ -L "$top" ]]; then rm -f "$top" || return 1; fi
    mkdir -p "$dst" || return 1
    for f in "$src"/*; do
        [[ -e "$f" || -L "$f" ]] || continue
        [[ "$(basename "$f")" == "$name" ]] && continue
        target="$dst/$(basename "$f")"
        if [[ -L "$target" ]]; then ln -sfn "$f" "$target" || return 1
        elif [[ ! -e "$target" ]]; then ln -s "$f" "$target" || return 1; fi
    done
    # the rest of the media next to it (symlinks): custom actions look for sibling folders, e.g. the
    # Toolbox updater finds the standards' zips in Toolbox/ beside swwi/
    for f in "$MEDIA"/*; do
        [[ -e "$f" || -L "$f" ]] || continue
        target="$STAGED_MEDIA/$(basename "$f")"
        if [[ -L "$target" ]]; then ln -sfn "$f" "$target" || return 1
        elif [[ ! -e "$target" ]]; then ln -s "$f" "$target" || return 1; fi
    done
    if ! windows_path=$(winepath -w "$dst/$name") || [[ -z "$windows_path" ]]; then
        swl_die "$rel: could not convert the MSI path for Wine"
    fi
    # Keep the previous repair source available until the new copy is complete.
    copy=$(mktemp -- "$dst/.swl-stage.XXXXXXXX") || swl_die "$rel: could not create an MSI staging file"
    trap 'rm -f -- "$copy"' EXIT
    cp -- "$src/$name" "$copy" || swl_die "$rel: could not copy the MSI into $dst"
    mv -fT -- "$copy" "$dst/$name" || swl_die "$rel: could not replace the staged MSI"
    printf '%s\n' "$windows_path"
)

run_msi() (  # run_msi <msi windows path> <name> [properties...]
    local msi="$1" name="$2" label="${LABELS[$2]:-$2}"; shift 2
    local log="$SWL_LOGS/msi-$name.log" log_dir raw_log log_path
    # Wine creates the log itself, so keep its parent private while it runs.
    umask 077
    log_dir=$(mktemp -d -- "$SWL_LOGS/.msi-$name.XXXXXXXX")
    trap 'rm -rf -- "$log_dir"' EXIT
    raw_log="$log_dir/$(basename "$log")"
    if ! log_path=$(winepath -w "$raw_log") || [[ -z "$log_path" ]]; then
        swl_die "$label: could not convert the MSI log path for Wine"
    fi
    local rc=0 line
    # msiexec's own output stays in the private folder too: it can quote the command line.
    swl_busy "installing $label" "$log_dir/output" \
        wine msiexec /i "$msi" /qn /norestart /l*v "$log_path" "$@" || rc=$?
    # MSI logs record properties (including the serial number): keep only the outcome.
    # Wine writes ASCII logs, Windows' msiexec UTF-16 ones.
    local text=cat
    [[ "$(head -c2 "$raw_log" 2>/dev/null | od -An -tx1 | tr -d ' ')" == fffe ]] && text="iconv -f utf-16 -t utf-8"
    $text "$raw_log" 2>/dev/null | grep -aiE 'Product: |Installation (success|failed)|return value 3|returned actual error|_FAILED|^Action ended [0-9:]+: ([a-z0-9_.-]+\. Return value 0\.|INSTALL\. Return value [0-9]+\.)' \
        > "$log_dir/summary" || true
    mv -f -- "$log_dir/summary" "$log.summary"
    if [[ "${SWL_KEEP_MSI_LOG:-0}" == 1 && -f "$raw_log" ]]; then
        chmod 600 "$raw_log"
        mv -f -- "$raw_log" "$log"
    else
        rm -f -- "$log"
    fi
    case $rc in
        # POSIX exposes the low byte. Windows 1641 and 3010 also mean success.
        0|105|194) ;;
        *)
            while IFS= read -r line; do
                printf '%s\n' "${line//"${SW_SERIAL:-(none)}"/(serial number)}" >&2
            done < <(tail -n 5 -- "$log_dir/output" 2>/dev/null)
            if [[ "$name" == SOLIDWORKS || $explicit_products == 1 ]]; then
                swl_die "$label MSI failed with exit $rc (see $log.summary)"
            fi
            swl_warn "$label MSI failed with exit $rc (see $log.summary)"
            ;;
    esac
)

# Runtimes the Installation Manager would install
if [[ -f "$MEDIA/Microsoft_C++_2022_Redistributable_(x64)/vc_redist.x64.exe" ]]; then
    swl_busy "Visual C++ 2022 runtime (x64)" "$SWL_LOGS/vcredist.log" \
        wine "$(winepath -w "$MEDIA/Microsoft_C++_2022_Redistributable_(x64)/vc_redist.x64.exe")" /install /quiet /norestart || true
fi
# WebView2 runtime (welcome dialog, sign-in, 3DEXPERIENCE pages), bundled with the Installation Manager
if ! swl_has_webview2_runtime; then
    runtime_installer="$MEDIA/sldim/MicrosoftEdgeWebView2RuntimeInstallerX64.exe"
    if [[ -f "$runtime_installer" ]]; then
        swl_install_webview2_runtime "$runtime_installer" || true
    elif [[ $want_serial == 1 ]]; then
        swl_warn "WebView2 is unavailable. The welcome window and sign-in need a runtime (see docs/TROUBLESHOOTING.md)."
    fi
fi

install_features() {  # install_features <msi windows path> <staged msi> <name> [properties...]
    local msi="$1" staged="$2" name="$3" label="${LABELS[$3]:-$3}" features; shift 3
    if ! features=$(msiinfo export "$staged" Feature | awk -F'\t' 'NR>3 && $1 != "" {print $1}' | paste -sd,) ||
       [[ -z "$features" ]]; then
        local reason="$label: could not read the MSI feature list from $staged"
        if [[ "$name" == SOLIDWORKS || $explicit_products == 1 ]]; then
            swl_die "$reason"
        fi
        swl_warn "$reason"
        return 0
    fi
    run_msi "$msi" "$name" ADDLOCAL="$features" "$@"
}

set_prop() {  # set_prop <msi> <property> <value>: insert or update a Property row
    if msiinfo export "$1" Property | awk -F'\t' -v p="$2" '$1==p{f=1} END{exit !f}'; then
        msibuild "$1" -q "UPDATE Property SET Value='$3' WHERE Property='$2'"
    else
        msibuild "$1" -q "INSERT INTO Property (Property, Value) VALUES ('$2', '$3')"
    fi
}

# Add-ins (Flow Simulation, Plastics, CAM, ...). The Installation Manager tells them that SOLIDWORKS
# is installed (SWFOUND; otherwise the SWNotFound action ends the install) and where to install:
# without INSTALLDIR, Flow Simulation's InstallShield action points it at the SOLIDWORKS folder and
# then refuses ("A SOLIDWORKS Simulation installation already exists in the selected folder").
install_addin() {  # install_addin <relative msi path> <name>
    local rel="$1" name="$2" m P dir edit_log
    [[ -f "$C/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe" ]] || swl_die "${LABELS[$name]} needs SOLIDWORKS installed first (product: core)"
    m=$(stage "$rel"); P="$STAGED_MEDIA/$rel"
    # msibuild (msitools 0.106) garbles the names in a package that holds a text longer than 64 KB, and
    # the install then fails (1627). The Marketplace is one: use the media's own copy, unedited.
    if ! edit_log=$(set_prop "$P" SWFOUND 1 2>&1) && [[ "$edit_log" != *"string table load failed"* ]]; then
        swl_die "${LABELS[$name]}: could not edit the MSI: $edit_log"
    fi
    if [[ "$edit_log$(msiinfo export "$P" Property 2>&1 >/dev/null)" == *"string table load failed"* ]]; then
        m=$(stage "$rel")
        install_features "$m" "$P" "$name" SWFOUND=1
        return
    fi
    # as for SOLIDWORKS itself: deferred actions from SOLIDWORKS' SwInst DLL and EXE registrations
    # (/RegServer) continue on error (+64), or one failing regsvr32/regasm under Wine rolls back all
    local a t
    while IFS=$'\t' read -r a t; do
        msibuild "$P" -q "UPDATE CustomAction SET Type=$((t + 64)) WHERE Action='$a'"
    done < <(msiinfo export "$P" CustomAction | awk -F'\t' 'NR>3 {t=$2+0; base=t%64;
        if (int(t/1024)%2==1 && int(t/64)%2==0 && int(t/256)%2==0 && ($3=="SwInst" || base==2 || base==18 || base==50 || base==34)) print $1"\t"t}')
    # the folder the MSI names for itself, e.g. SOLIDWORKS_FLOW_SIMULATION = "SOLIDW~1|SOLIDWORKS Flow Simulation"
    # (none for products that belong in Common Files, such as the 3DEXPERIENCE Exchange)
    dir=$(msiinfo export "$P" Directory | tr -d '\r' | awk -F'\t' '{up[$1]=$2; name[$1]=$3}
        END {d=up["INSTALLDIR"]; n=name[d]; sub(/.*\|/, "", n)
             for (i=0; d!="" && i<20; i++) {if (d=="CommonFiles64Folder") exit; d=up[d]}
             print n}')   # msiinfo writes CRLF
    if [[ -n "$dir" && "$dir" != "." ]]; then
        set_prop "$P" INSTALLDIR "C:\\Program Files\\SOLIDWORKS Corp\\$dir\\"
    fi
    install_features "$m" "$P" "$name"
}

install_core() {
    local rel m P a t
    rel=$(find_msi core)
    m=$(stage "$rel")
    P="$STAGED_MEDIA/$rel"
    swl_log "preparing the SOLIDWORKS package"
    msibuild "$P" -q "UPDATE InstallExecuteSequence SET Condition='0' WHERE Action='InstallSpatialIOP'"
    # the Toolbox updater never exits under Wine (its WPF progress window): run it ourselves below
    msibuild "$P" -q "UPDATE InstallExecuteSequence SET Condition='0' WHERE Action='SldToolboxUpdater'"
    # The Installation Manager's locations (the MSI's own default is C:\Program Files\SOLIDWORKS,
    # and TOOLBOXFOLDER came out relative). Set as Property rows, not on the command line: Wine
    # passes "PROP=value with spaces" to msiexec quoted as a whole, which msiexec rejects (1639).
    msibuild "$P" -q "INSERT INTO Property (Property, Value) VALUES ('INSTALLDIR', 'C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\')"
    msibuild "$P" -q "INSERT INTO Property (Property, Value) VALUES ('TOOLBOXFOLDER', 'C:\SOLIDWORKS Data')"
    # deferred custom actions from SOLIDWORKS' own DLL: continue on error (+64)
    for a in SWRegistration SWRegistrationCleanup SldToolboxUpdater WriteToolboxStandardsXML UpdateBrowserData \
             run_ActivationHooksInsert Run_SwLicServInstOEM; do
        t=$(msiinfo export "$P" CustomAction | awk -F'\t' -v a="$a" '$1==a{print $2}')
        [[ -n "$t" ]] || continue
        (( (t & 64) == 0 )) && msibuild "$P" -q "UPDATE CustomAction SET Type=$((t + 64)) WHERE Action='$a'"
    done
    # Every feature, by name. Not ADDLOCAL=ALL: the MSI's own set_InstallDesktopExtra action appends
    # ",i386_Treehouse" to ADDLOCAL, and Wine's msi honours ALL only when it is the whole value
    # ("ALL,i386_Treehouse" selects nothing and the install "succeeds" without copying a file).
    # The Installation Manager passes an explicit feature list too.
    install_features "$m" "$P" SOLIDWORKS SOLIDWORKSSERIALNUMBER="$SW_SERIAL" OFFICEOPTION=3

    local swdir="$C/Program Files/SOLIDWORKS Corp/SOLIDWORKS" zip
    [[ -f "$swdir/SLDWORKS.exe" ]] || swl_die "SOLIDWORKS was not installed (see $SWL_LOGS/msi-SOLIDWORKS.log.summary)"
    zip="$MEDIA/$(dirname "$rel")/spatialiop.zip"
    local spatial_dir="$swdir/spiop/files" spatial_pending="$swdir/spiop/files/.swl-extract-incomplete"
    if [[ -f "$zip" && ( ! -d "$spatial_dir/code" || -e "$spatial_pending" ) ]]; then
        mkdir -p "$spatial_dir"
        touch "$spatial_pending"
        swl_busy "unpacking Spatial interoperability libraries" "$SWL_LOGS/spatial.log" \
            7z x -y -o"$spatial_dir" "$zip" || swl_die "could not unpack $zip, see $SWL_LOGS/spatial.log"
        rm -f "$spatial_pending"
    fi
    toolbox_data
}

# Toolbox standards (ToolboxStandards.xml lists them; the zips are in the media's Toolbox folder).
# sldtoolboxupdater.exe unpacks them into C:\SOLIDWORKS Data\browser and writes ToolboxFiles.index,
# then spins forever in a WPF window that never appears: stop it once its output is complete and
# has stopped changing.
toolbox_data() {
    local tb="$C/SOLIDWORKS Data" zips="$MEDIA/Toolbox" exe="C:\\Program Files\\SOLIDWORKS Corp\\SOLIDWORKS\\sldtoolboxupdater.exe"
    [[ -d "$zips" && -f "$tb/ToolboxStandards.xml" ]] || { swl_warn "Toolbox: no standards to install"; return 0; }
    [[ -f "$tb/browser/ToolboxFiles.index" ]] && { swl_log "Toolbox standards already installed"; return 0; }
    swl_busy "installing Toolbox standards (about 400 MB)" "$SWL_LOGS/toolbox.log" run_toolbox_updater
    [[ -f "$tb/browser/ToolboxFiles.index" ]] && swl_log "Toolbox standards: $(ls "$tb/browser" | grep -vc '\.index$') installed" \
        || swl_warn "Toolbox standards were not installed (rerun scripts/03b ... core to retry)"
}
run_toolbox_updater() {  # uses the variables of toolbox_data
    WINEPATH="C:\\Program Files\\SOLIDWORKS Corp\\SOLIDWORKS" wine "$exe" 'C:\SOLIDWORKS Data' "$(winepath -w "$zips")" >/dev/null 2>&1 &
    local pid=$! last="" now i
    for ((i = 0; i < 360; i++)); do                   # at most 30 minutes
        sleep 5
        kill -0 "$pid" 2>/dev/null || break
        [[ -f "$tb/browser/ToolboxFiles.index" ]] || continue
        now=$(du -s "$tb" | cut -f1)
        [[ "$now" == "$last" ]] && break             # nothing written for 5 s after the index appeared
        last=$now; sleep 25                            # give it time to finish writing
    done
    kill "$pid" 2>/dev/null || true
}

for p in "${PRODUCTS[@]}"; do
    rel=$(find_msi "$p")
    [[ -n "$rel" ]] || { swl_warn "$p: not in the media, skipped"; continue; }
    case "$p" in
        core) install_core ;;
        vba)
            m=$(stage "$rel")
            run_msi "$m" VBA
            if [[ -f "$MEDIA/PreReqs/VBA/vba71_1033.msi" ]]; then
                m=$(stage PreReqs/VBA/vba71_1033.msi)
                run_msi "$m" VBA-1033
            fi ;;
        cef|loginmgr|edrawings) m=$(stage "$rel"); install_features "$m" "$STAGED_MEDIA/$rel" "$p" ;;
        *) install_addin "$rel" "$p" ;;
    esac
done

# SOLIDWORKS' own registration action (SWRegistration) fails part-way under Wine: redo its
# regsvr32/RegAsm list for every product installed from these media (registers the add-ins)
msis=()
for p in core flow plastics cam; do
    rel=$(find_msi "$p")
    [[ -n "$rel" && ! -L "$STAGED_MEDIA/${rel%%/*}" && -f "$STAGED_MEDIA/$rel" && ! -L "$STAGED_MEDIA/$rel" ]] || continue
    msis+=("$STAGED_MEDIA/$rel")
done
if ((${#msis[@]})); then
    rm -f -- "$SWL_LOGS/swregister.log"
    if ! swl_busy "registering components and add-ins" "$SWL_LOGS/swregister.log" \
         python3 -I "$SWL_REPO/scripts/swregister.py" "${msis[@]}"; then
        swl_warn "COM registration did not finish cleanly. See $SWL_LOGS/swregister.log."
    fi
    result=$(tail -n 1 -- "$SWL_LOGS/swregister.log" 2>/dev/null) || result=""
    [[ "$result" =~ ^registered\ [0-9]+,\ failed\ 0,.*failed\ packages\ 0,.*failed\ add-ins\ 0$ || -z "$result" ]] ||
        swl_warn "some components could not be registered ($result). See $SWL_LOGS/swregister.log."
fi

unset SW_SERIAL
[[ "${SWL_FROM_INSTALL:-0}" == 1 ]] ||
    swl_log "installed. Next: scripts/04-populate-prefix.sh --no-copy (licensing folder, fonts, Wine settings)"
