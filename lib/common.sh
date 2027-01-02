# shellcheck shell=bash
# Common configuration for solidworks-linux scripts. Source this file.
#
# Everything bulky or machine-specific (the copied Windows install, the Wine build,
# the Wine prefix, extracted registry data) lives in SWL_DATA, never in the repository.

SWL_REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SWL_DATA="${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}"

# Windows side (read-only source of the installed SOLIDWORKS)
SWL_WIN_MNT="${SWL_WIN_MNT:-}"            # e.g. /run/media/$USER/Windows; auto-detected if empty
SWL_WIN_USER="${SWL_WIN_USER:-}"          # Windows profile name; defaults to the Linux user name

SWL_SW_YEAR=2026                          # the SOLIDWORKS version this project installs

# Wine
SWL_WINE_TAG="${SWL_WINE_TAG:-wine-11.23}"
SWL_WINE_SRC="${SWL_WINE_SRC:-$SWL_DATA/wine-src}"
SWL_WINE_BUILD="${SWL_WINE_BUILD:-$SWL_DATA/wine-build}"
SWL_WINE_DIR="${SWL_WINE_DIR:-$SWL_DATA/wine-install}"

# Identify the Wine tag and patch set used for an installed build.
swl_wine_build_id() {
    local patch_hash="${1:-}"
    if [[ -z "$patch_hash" ]]; then
        patch_hash=$(cat "$SWL_REPO"/wine/patches/*.patch | sha256sum | cut -d' ' -f1)
    fi
    printf '%s\n%s\n' "$SWL_WINE_TAG" "$patch_hash"
}

# Prefix and copied data
export WINEPREFIX="${WINEPREFIX:-$SWL_DATA/prefix}"
SWL_WINCOPY="${SWL_WINCOPY:-$SWL_DATA/wincopy}"
SWL_REGOUT="${SWL_REGOUT:-$SWL_DATA/reg}"
SWL_LOGS="${SWL_LOGS:-$SWL_DATA/logs}"

export WINEARCH=win64
# Wine's menu builder would turn every installer shortcut into a desktop-menu entry that starts
# the program with the system Wine (no fixes, wrong environment). bin/solidworks --install-desktop
# adds one correct entry instead.
case ",${WINEDLLOVERRIDES:-}," in *winemenubuilder*) ;; *) export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}winemenubuilder.exe=d" ;; esac

# GPU selection on hybrid laptops. Wine's explorer.exe loads every Vulkan ICD and EGL vendor
# library, and the NVIDIA ones open /dev/nvidia0, which keeps a runtime-suspended dGPU awake for
# as long as the prefix runs. Default ("auto"): on a hybrid system (NVIDIA plus an integrated
# Intel/AMD GPU) hide the NVIDIA libraries so only the integrated GPU is used.
# SWL_GPU=nvidia renders on the NVIDIA GPU (PRIME render offload); SWL_GPU=all changes nothing.
swl_select_gpu() {
    local mode="${SWL_GPU:-auto}" icd
    [[ "$mode" == all ]] && return 0
    if [[ "$mode" == nvidia ]]; then
        export __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only
        return 0
    fi
    # only on hybrid systems: an NVIDIA GPU and at least one other GPU (on an NVIDIA-only
    # machine the NVIDIA libraries are the GPU)
    local v nv=0 other=0
    for v in /sys/class/drm/renderD*/device/vendor; do
        [[ -r "$v" ]] || continue
        if [[ "$(cat "$v")" == 0x10de ]]; then nv=1; else other=1; fi
    done
    [[ $nv == 1 && $other == 1 ]] || return 0
    export __GLX_VENDOR_LIBRARY_NAME=mesa
    [[ -f /usr/share/glvnd/egl_vendor.d/50_mesa.json ]] && \
        export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
    # Vulkan: every installed Mesa ICD except NVIDIA's (nouveau included: it would also wake it)
    local files=()
    for icd in /usr/share/vulkan/icd.d/*.json; do
        case "$(basename "$icd")" in nvidia*|nouveau*) ;; *) files+=("$icd") ;; esac
    done
    if ((${#files[@]})); then
        export VK_DRIVER_FILES="$(IFS=:; echo "${files[*]}")"
        export VK_ICD_FILENAMES="$VK_DRIVER_FILES"
    fi
    # CUDA: GStreamer's nvcodec plugin (loaded by winegstreamer, see below) opens /dev/nvidia0
    # through libcuda and keeps it open. No Windows program here can use CUDA (Wine has no
    # nvcuda.dll); this only keeps host libraries inside Wine processes off the dGPU.
    export CUDA_VISIBLE_DEVICES=
}
swl_select_gpu

# SOLIDWORKS' shader for Draft Analysis mixes whole and decimal numbers in a way that its old version of
# the shader language doesn't allow. The Windows drivers accept it, Mesa only with this option. Mesa would
# print "ATTENTION" about it for every program.
export allow_glsl_120_subset_in_110="${allow_glsl_120_subset_in_110:-true}" MESA_DEBUG="${MESA_DEBUG:-silent}"

# GStreamer plugin cache. winegstreamer starts GStreamer inside the Wine process with the
# registry fork disabled, so when the cache is out of date every plugin is loaded into that
# process to rescan it. With CUDA visible, nvcodec then keeps the NVIDIA GPU awake until
# SOLIDWORKS exits. Wine gets a cache of its own: what Wine records (CUDA hidden, its own Vulkan
# drivers) must not end up in the desktop's cache, and the two environments would otherwise
# keep invalidating each other's entries. bin/solidworks brings it up to date before starting
# Wine, through GStreamer's plugin-scanner helper process (swl_gst_registry).
export GST_REGISTRY_1_0="${SWL_GST_REGISTRY:-$SWL_DATA/gstreamer-registry.x86_64.bin}"
swl_gst_registry() {
    command -v gst-inspect-1.0 >/dev/null || return 0
    timeout 120 gst-inspect-1.0 coreelements >/dev/null 2>&1 ||
        swl_warn "could not update the GStreamer plugin cache $GST_REGISTRY_1_0"
}

swl_log()  { printf '\033[1;34m[swl]\033[0m %s\n' "$*" >&2; }
swl_warn() { printf '\033[1;33m[swl] warning:\033[0m %s\n' "$*" >&2; }
swl_die()  { printf '\033[1;31m[swl] error:\033[0m %s\n' "$*" >&2; exit 1; }

# Arch removes the modules of the running kernel when it updates that kernel. Programs keep running, but
# drivers that are not loaded yet (a new USB device, uinput) can't be loaded until the next restart.
swl_note_restart() {  # [modules directory]
    local modules="${1:-/usr/lib/modules}"
    [[ -d "$modules" && ! -d "$modules/$(uname -r)" ]] || return 0
    swl_warn "the system update replaced the running Linux kernel. Restart the computer when it suits you: until then, newly connected devices may not work"
}

# Run a long command that shows nothing itself. Its output goes to a log; the terminal shows the
# elapsed time and how much was written to the disk, so that a slow step does not look hung.
swl_busy() {  # <what it does> <log> <command...>
    local what="$1" log="$2" rc=0 ticker start=$SECONDS; shift 2
    mkdir -p -- "$(dirname -- "$log")"
    swl_log "$what"
    swl_ticker "$what" & ticker=$!
    "$@" >>"$log" 2>&1 || rc=$?
    kill "$ticker" 2>/dev/null || true
    wait "$ticker" 2>/dev/null || true
    [[ ! -t 2 ]] || printf '\r\033[K' >&2
    if [[ $rc == 0 && $((SECONDS - start)) -ge 5 ]]; then
        swl_log "$what: done in $(swl_minutes $((SECONDS - start)))"
    fi
    return "$rc"
}
swl_minutes() { printf '%d:%02d min' $(($1 / 60)) $(($1 % 60)); }
swl_used_kb() { df -k --output=used -- "$SWL_DATA" 2>/dev/null | tail -n 1 | tr -d ' '; }
swl_ticker() {
    local what="$1" start=$SECONDS main=$$ before used written pause=60
    # End the sleep too: it would keep this script's lock files and output open.
    trap 'kill $(jobs -p) 2>/dev/null; exit 0' TERM
    before=$(swl_used_kb)
    [[ ! -t 2 ]] || pause=2                 # one line that is updated; otherwise a line every minute
    while true; do
        sleep "$pause" &
        wait $!
        kill -0 "$main" 2>/dev/null || return 0
        used=$(swl_used_kb) written=""
        if [[ -n "$before" && -n "$used" ]] && ((used - before > 50000)); then
            written=$(LC_ALL=C awk -v k=$((used - before)) 'BEGIN { printf ", %.1f GB written", k / 1048576 }')
        fi
        if [[ -t 2 ]]; then
            printf '\r\033[K\033[1;34m[swl]\033[0m   still working: %s%s' "$(swl_minutes $((SECONDS - start)))" "$written" >&2
        else
            swl_log "  $what: still working, $(swl_minutes $((SECONDS - start)))$written"
        fi
    done
}

# Ask for the serial number until it can be right, and write it to file $1. It is shown while typing,
# as in the Windows installer, because a mistake is only found after Wine and .NET are installed.
swl_ask_serial() {
    local file="$1" typed serial
    while true; do
        read -rp "SOLIDWORKS serial number (24 letters or digits, spaces are fine): " typed || return 1
        serial=$(LC_ALL=C tr -cd 'A-Za-z0-9' <<< "$typed")
        if [[ ${#serial} == 24 ]]; then
            printf '%s\n' "$serial" > "$file"
            return 0
        elif [[ -z "$serial" ]]; then
            swl_warn "nothing was entered"
        elif [[ ${#serial} == 48 && "${serial:0:24}" == "${serial:24}" ]]; then
            swl_warn "that is the serial number twice, please enter it once"
        else
            swl_warn "the serial number must contain 24 letters or digits, not ${#serial}"
        fi
    done
}

# Store the serial number from file $1 where SOLIDWORKS' own package writes it, for 64-bit and 32-bit
# programs. It travels in private files: a command line is visible to every user of the computer.
swl_store_serial() {
    local serial groups dir view status=0
    serial=$(LC_ALL=C tr -cd 'A-Za-z0-9' < "$1")
    groups=$(sed 's/..../& /g; s/ $//' <<< "$serial")
    dir=$(mktemp -d)                            # readable only by this user
    {
        printf 'Windows Registry Editor Version 5.00\r\n'
        for view in 'Software' 'Software\Wow6432Node'; do
            printf '\r\n[HKEY_LOCAL_MACHINE\\%s\\SolidWorks\\Licenses\\Serial Numbers]\r\n"SolidWorks"="%s"\r\n' "$view" "$groups"
            printf '\r\n[HKEY_LOCAL_MACHINE\\%s\\SolidWorks\\Security]\r\n"Serial Number"="%s"\r\n"Serial Number Extra"="%s"\r\n' \
                "$view" "${groups:0:19}" "${groups:20}"
        done
    } > "$dir/serial.reg"
    ( swl_use_wine
      export WINEDEBUG=-all
      wine regedit /S "$(winepath -w "$dir/serial.reg")" &&
          [[ "$(wine reg query 'HKLM\Software\SolidWorks\Licenses\Serial Numbers' /v SolidWorks)" == *"$groups"* ]]
    ) 2>/dev/null || status=1
    rm -rf -- "$dir"
    [[ $status == 0 ]] || swl_die "the serial number could not be saved in $WINEPREFIX"
}

# A path as people type or paste it: with quotes, spaces around it, or ~ for the home folder.
swl_typed_path() {
    local path="$1"
    path="${path#"${path%%[![:space:]]*}"}" path="${path%"${path##*[![:space:]]}"}"
    case "$path" in \"*\"|\'*\') path="${path:1:${#path}-2}" ;; esac
    case "$path" in "~"|"~/"*) path="$HOME${path:1}" ;; file://*) path="${path#file://}" ;; esac
    printf '%s\n' "$path"
}

# Print the version of a SOLIDWORKS setup file, for example "2026 SP05.4". Needs 7z.
swl_setup_version() {
    7z e -so -- "$1" 'sldim/sldim.xml' 'sldim\sldim.xml' 2>/dev/null | tr -d '\0' |
        LC_ALL=C grep -aoE '20[0-9]{2} SP[0-9]+(\.[0-9]+)?' | sort | uniq -c | sort -rn | awk 'NR == 1 { print $2, $3 }'
}

# Stop early if the disk that holds $SWL_DATA has less than $1 GB left.
swl_check_space() {
    local need="$1" dir="$SWL_DATA" free answer
    while [[ ! -d "$dir" ]]; do dir=$(dirname -- "$dir"); done
    free=$(($(df -k --output=avail -- "$dir" | tail -n 1) / 1048576))
    ((free < need)) || return 0
    [[ "${SWL_IGNORE_SPACE:-0}" != 1 ]] || return 0
    swl_warn "only $free GB are free for $SWL_DATA, and this needs about $need GB"
    if [[ -t 0 ]]; then
        read -rp "Continue anyway? [y/N] " answer || answer=""
        [[ "$answer" != [yY]* ]] || return 0
    fi
    swl_die "free some space, or set SWL_DATA to a folder on another disk (SWL_IGNORE_SPACE=1 skips this check)"
}

swl_valid_windows_user() {
    [[ -n "$1" && "$1" != . && "$1" != .. && "$1" != */* &&
       "$1" != *\\* && "$1" != *$'\n'* && "$1" != *$'\r'* ]]
}

# An offline/DVD image can put the installation media in a 64bit subfolder.
swl_media_root() {
    local dir="$1"
    [[ -d "$dir/64bit" ]] && dir="$dir/64bit"
    readlink -f -- "$dir"
}

# The downloaded and offline layouts use different paths for the core MSI.
swl_core_msi() {
    local dir="$1" rel
    for rel in swwi/data/solidworks.msi SOLIDWORKS/SolidWorks.Msi; do
        if [[ -f "$dir/$rel" ]]; then
            printf '%s\n' "$rel"
            return 0
        fi
    done
    return 1
}

# Some packages copy this archive in a custom action, outside the MSI Media table.
swl_check_spatial_media() {
    local msi="$1" archive="${1%/*}/spatialiop.zip" action
    [[ -f "$archive" && -r "$archive" && -s "$archive" ]] && return 0
    if ! action=$(msiinfo export "$msi" InstallExecuteSequence |
        awk -F'\t' 'NR > 3 && $1 == "CopySpatialIOP" && $2 !~ /^[[:space:]]*0[[:space:]]*$/ { print $1 }'); then
        swl_warn "Could not read the MSI InstallExecuteSequence table: $msi"
        return 1
    fi
    [[ -z "$action" ]] && return 0
    swl_warn "Missing, empty or unreadable Spatial interoperability archive: $archive"
    return 1
}

swl_ignore_root_drive_for_rg() {
    local devices="$WINEPREFIX/dosdevices" ignore="$WINEPREFIX/dosdevices/.ignore"
    local mapping rule
    [[ -d "$devices" && ! -L "$devices" && ! -L "$ignore" ]] || return 0
    [[ ! -e "$ignore" || -f "$ignore" ]] || return 0
    # Z: is Wine's default host mapping. Protect any other drive mapped to / as well.
    for mapping in "$devices"/z: "$devices"/[a-zA-Z]:; do
        [[ ${mapping##*/} == z: || ( -L "$mapping" && "$mapping" -ef / ) ]] || continue
        rule="/${mapping##*/}"
        if [[ ! -f "$ignore" ]] || ! grep -Fxq -- "$rule" "$ignore"; then
            printf '\n%s\n' "$rule" >> "$ignore" || {
                swl_warn "could not add ripgrep protection to $ignore"
                return 0
            }
        fi
    done
}

# Wine shows HTML pages (SOLIDWORKS Resources, help, some add-ins) with Gecko, which is not part of Wine.
# Version and checksums are those in Wine's dlls/appwiz.cpl/addons.c. Wine looks for the files in the same
# places: the distribution's package and ~/.cache/wine.
SWL_GECKO_VERSION=2.47.4
SWL_GECKO_SHA256_x86=26cecc47706b091908f7f814bddb074c61beb8063318e9efc5a7f789857793d6
SWL_GECKO_SHA256_x86_64=e590b7d988a32d6aa4cf1d8aa3aa3d33766fdd4cf4c89c2dcc2095ecb28d066f

swl_has_gecko() {
    local dir
    for dir in system32 syswow64; do
        [[ -s "$WINEPREFIX/drive_c/windows/$dir/gecko/$SWL_GECKO_VERSION/wine_gecko/xul.dll" ]] || return 1
    done
}

swl_gecko_file() {  # <x86|x86_64>: prints the path of a verified installer, downloads it if necessary
    local name="wine-gecko-$SWL_GECKO_VERSION-$1.msi" want="SWL_GECKO_SHA256_$1" dir file partial
    local cache="${XDG_CACHE_HOME:-$HOME/.cache}/wine"
    want="${!want}"
    for dir in /usr/share/wine/gecko "$cache"; do
        file="$dir/$name"
        [[ -f "$file" && "$(sha256sum < "$file")" == "$want "* ]] && { printf '%s\n' "$file"; return 0; }
    done
    mkdir -p -- "$cache" && partial=$(mktemp -- "$cache/$name.XXXXXXXX") || return 1
    if curl -fsSL --retry 3 --connect-timeout 20 -o "$partial" \
            "https://dl.winehq.org/wine/wine-gecko/$SWL_GECKO_VERSION/$name" &&
       [[ "$(sha256sum < "$partial")" == "$want "* ]]; then
        mv -fT -- "$partial" "$cache/$name" && printf '%s\n' "$cache/$name"
    else
        rm -f -- "$partial"
        return 1
    fi
}

# Without Gecko SOLIDWORKS still works, so a failed download is no reason to stop. update.sh tries again.
swl_install_gecko() {
    local arch file
    swl_has_gecko && return 0
    swl_log "installing Wine Gecko $SWL_GECKO_VERSION (shows HTML pages)"
    for arch in x86 x86_64; do
        if ! file=$(swl_gecko_file "$arch"); then
            swl_warn "could not download Wine Gecko: SOLIDWORKS Resources and other HTML pages stay empty until ./update.sh can get it"
            return 0
        fi
        wine msiexec /i "$(winepath -w "$file")" /qn || true
    done
    swl_has_gecko || swl_warn "Wine Gecko was not installed: SOLIDWORKS Resources and other HTML pages stay empty"
}

# .NET 4.0 through 4.8 share the same CLR path. Check Microsoft's minimum
# Release DWORD for 4.8 without starting Wine just to read the registry.
swl_has_dotnet48() {
    local release
    [[ -f "$WINEPREFIX/drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll" ]] || return 1
    release=$(awk '
        /^\[/ { full = index(tolower($0), "[software\\\\microsoft\\\\net framework setup\\\\ndp\\\\v4\\\\full]") == 1 }
        full && /^"Release"=dword:/ { sub(/^"Release"=dword:/, ""); print; exit }
    ' "$WINEPREFIX/system.reg" 2>/dev/null) || return 1
    [[ "$release" =~ ^[0-9a-fA-F]{1,8}$ ]] && (( 16#$release >= 528040 ))
}

# PresentationFramework.Aero2, the WPF theme of Windows 8 and later, is not part of the .NET 4.8 that winetricks
# installs (it comes with Windows). eDrawings and File > Share don't open without it. Take Microsoft's signed
# copy from the Windows 10 package inside the .NET installer that winetricks has cached.
swl_install_aero2() {
    local net="$WINEPREFIX/drive_c/windows/Microsoft.NET" dll=PresentationFramework.Aero2.dll dir tmp
    local gac="$net/assembly/GAC_MSIL/PresentationFramework.Aero2/v4.0_4.0.0.0__31bf3856ad364e35"
    local wpf32="$net/Framework/v4.0.30319/WPF" wpf64="$net/Framework64/v4.0.30319/WPF"
    local ndp="${XDG_CACHE_HOME:-$HOME/.cache}/winetricks/dotnet48/ndp48-x86-x64-allos-enu.exe"
    local cab='x64-Windows10.0-KB4486153-x64.cab'
    local entry='msil_presentationframework.aero2_31bf3856ad364e35_4.0.15744.161_none_c2ca91021c095a55/presentationframework.aero2.dll'
    # All copies must agree, because an interrupted copy can leave a part of the file.
    ! { [[ -s "$gac/$dll" ]] && cmp -s "$gac/$dll" "$wpf32/$dll" && cmp -s "$gac/$dll" "$wpf64/$dll"; } || return 0

    swl_log "WPF theme assembly PresentationFramework.Aero2"
    tmp=$(mktemp -d)
    if [[ -f "$ndp" ]] && 7z e -y -bso0 -bsp0 -o"$tmp" "$ndp" "$cab" >/dev/null &&
       7z e -y -bso0 -bsp0 -o"$tmp" "$tmp/$cab" "$entry" >/dev/null && [[ -s "$tmp/${dll,,}" ]]; then
        for dir in "$wpf32" "$wpf64" "$gac"; do
            mkdir -p "$dir"
            cp "$tmp/${dll,,}" "$dir/$dll"
        done
    else
        swl_warn "PresentationFramework.Aero2 could not be taken from $ndp. eDrawings and File > Share will not open."
    fi
    rm -rf -- "$tmp"
}

# Use the patched Wine if it has been built, else fail loudly (system Wine lacks the fixes).
swl_use_wine() {
    if [[ -x "$SWL_WINE_DIR/bin/wine" ]]; then
        export PATH="$SWL_WINE_DIR/bin:$PATH"
        export WINE="$SWL_WINE_DIR/bin/wine" WINESERVER="$SWL_WINE_DIR/bin/wineserver"
        export WINE_NO_ADDON_PROMPTS="${WINE_NO_ADDON_PROMPTS:-1}"
    elif [[ "${SWL_ALLOW_SYSTEM_WINE:-0}" == 1 ]]; then
        swl_warn "patched Wine not built; using system Wine (UI bugs expected)"
        export WINE="$(command -v wine)" WINESERVER="$(command -v wineserver)"
    else
        swl_die "patched Wine not found in $SWL_WINE_DIR (run scripts/02-build-wine.sh)"
    fi
    swl_ignore_root_drive_for_rg
}

# Find the Windows partition mount containing SOLIDWORKS.
swl_find_windows() {
    if [[ -n "$SWL_WIN_MNT" ]]; then return; fi
    local m
    for m in /run/media/"$USER"/* /mnt/* /media/"$USER"/*; do
        if [[ -d "$m/Program Files/SOLIDWORKS Corp/SOLIDWORKS" ]]; then SWL_WIN_MNT="$m"; return; fi
    done
    swl_die "Windows partition with SOLIDWORKS not found; mount it (read-only is fine) and/or set SWL_WIN_MNT"
}

# Match Wine's DPI to the desktop's X11 DPI (Xft.dpi; e.g. 168 for 175% scaling in KDE), so the
# SOLIDWORKS UI has the same physical size as other apps. SWL_DPI overrides.
#
# Wine caches each display's DPI when its display devices are enumerated (wineserver/explorer
# start-up). Changing LogPixels while a wineserver runs therefore leaves monitor DPI (old) and
# system DPI (new) inconsistent, which shows up as a strip of Wine's own caption under the window
# manager's title bar. So the value is read from user.reg without starting Wine, and after a
# change the wineserver is restarted when only background services are running.
swl_wineserver_running() {
    local identity device inode dir
    identity=$(stat -Lc '%d %i' -- "$WINEPREFIX" 2>/dev/null) || return 1
    read -r device inode <<< "$identity"
    dir="/tmp/.wine-$(id -u)/server-$(printf '%x-%x' "$device" "$inode")"
    [[ -S "$dir/socket" ]] && fuser -s "$dir/lock" 2>/dev/null
}

# Windows programs running in this prefix, one "<pid> <name>" per line.
swl_prefix_processes() {
    local pid prefix exe part
    for pid in $(pgrep -u "$(id -u)" -if '\.exe|^ ' 2>/dev/null); do
        # Wine sets argv[0] to the Windows program. Shell commands may pass .exe arguments. A path that was
        # started without quotes is split at its spaces: "C:\Program", "Files\...". The 3DEXPERIENCE connector
        # also starts programs with an empty name: those show only in the files that they have loaded.
        exe=''
        while IFS= read -r -d '' part; do
            exe+="${exe:+ }$part"
            [[ "${exe,,}" != *.exe && "$exe" == [A-Za-z]:\\* ]] || break
        done 2>/dev/null < "/proc/$pid/cmdline" || continue
        [[ -n "$exe" ]] || exe=$(grep -aiom1 '[^/]*\.exe$' "/proc/$pid/maps" 2>/dev/null) || continue
        [[ "${exe,,}" == *.exe ]] || continue
        IFS= read -r -d '' prefix < <(grep -zm1 '^WINEPREFIX=' "/proc/$pid/environ" 2>/dev/null) || continue
        # Wine keys the server by the prefix directory's device and inode.
        [[ "${prefix#WINEPREFIX=}" -ef "$WINEPREFIX" ]] || continue
        exe=${exe##*/}
        printf '%s %s\n' "$pid" "${exe##*\\}"
    done
}

# What kind of program is this? "service": runs in the background and keeps the wineserver alive after
# SOLIDWORKS closes (Wine's services, licensing, Flow Simulation dispatcher, Edge updater, .NET's optimizer
# mscorsvw). "helper": belongs to SOLIDWORKS and normally ends a few seconds after it. "connector": the same for
# the 3DEXPERIENCE connector, but it may still be transferring something.
swl_program_kind() {
    case "${1,,}" in
        services.exe|winedevice.exe|svchost.exe|plugplay.exe|rpcss.exe|\
        lsass.exe|conhost.exe|explorer.exe|fnplicensingservice*.exe|\
        remotesolverdispatcherservice.exe|dispatcher.exe|microsoftedgeupdate.exe|mscorsvw.exe|\
        3dexperiencelauncher*.exe|edmserverv6.exe) echo service ;;
        sldprocmon.exe|sldsurfacing.exe|swcefsubproc.exe|msedgewebview2.exe|\
        sldworks_fs.exe|sldbgdwld.exe|document-windows.exe|dsysysirmanager.exe) echo helper ;;
        enoplmcsaclient.exe|swconnectortasksagent.exe) echo connector ;;
        *) echo program ;;
    esac
}

# The first program running in this prefix that is not one of the background services.
swl_prefix_program() {
    local pid exe
    while read -r pid exe; do
        [[ $(swl_program_kind "$exe") == service ]] || { printf '%s\n' "$exe"; return 0; }
    done < <(swl_prefix_processes)
    return 1
}
swl_prefix_busy() { swl_prefix_program >/dev/null; }

# File managers can signal just the launcher. Wait in the shell so the child
# cannot hold pipes open or submit files after cancellation. The caller sets
# local cancelled=0 and exits with that signal status after its own cleanup.
swl_run_cancellable() {
    local job status=0
    trap 'cancelled=143' TERM
    trap 'cancelled=129' HUP
    trap 'cancelled=130' INT
    "$@" &
    job=$!
    if (( ! cancelled )); then wait "$job" || status=$?; fi
    if (( cancelled )); then
        kill "$job" 2>/dev/null || true
        wait "$job" || true
        status=$cancelled
    fi
    trap - TERM HUP INT
    return "$status"
}

# Wine ends by itself when the last program closes, but SOLIDWORKS leaves two behind that never do: the
# service for Flow Simulation's remote solver and the Edge updater. The 3DEXPERIENCE Launcher and the
# server for PDM vaults (EdmServerV6) don't end either. They kept Wine, the licence service
# and their memory in use until the next restart of the computer. So the launcher starts a watcher
# (swl_end_background_when_closed), which ends them once no program is open in the prefix.
#
# Whoever is about to use the prefix claims it first, so that the watcher does not end Wine meanwhile:
# this waits until a cleanup in progress is done, and then records this process. `exec` keeps the
# process ID and start time, so the launcher's claim holds until SOLIDWORKS itself has ended.
# There can be only one SOLIDWORKS: the claim for it fails while another one is open or starting.
swl_claim_prefix() {  # <solidworks|edrawings|3dexperience|update|drawcompare> [--no-wait]
    local lock stat status=0 exclusive=0 cancelled=0
    # Never authorize a second SOLIDWORKS on the strength of a failed lock.
    # Setup commands can run before the prefix exists.
    [[ "$1" == solidworks || -d "$WINEPREFIX" ]] || return 0
    case "$1" in solidworks|drawcompare) exclusive=1 ;; esac
    exec {lock}>"$WINEPREFIX/.swl-closing" || {
        (( ! exclusive )) || swl_die "could not lock $WINEPREFIX"
        return 0
    }
    if ! flock -n "$lock"; then
        # A second launcher already has a deadline and will retry on its own.
        if [[ "${2:-}" == --no-wait ]]; then
            exec {lock}>&-
            return 1
        fi
        swl_log "waiting for the previous session to finish closing"
        swl_run_cancellable flock -w 60 "$lock" || {
            (( ! cancelled )) || exit "$cancelled"
            (( ! exclusive )) || swl_die "the previous session is still closing"
            swl_warn "the previous session is still closing"
        }
    fi
    # Winetricks can replace shared DLLs. Check both directions under the same
    # lock so a launcher cannot slip in between checking and claiming the prefix.
    swl_claimed drawcompare && swl_die "DrawCompare setup is still running. Wait for it to finish."
    if [[ "$1" == drawcompare ]] && swl_prefix_claimed; then
        swl_die "the prefix is in use. Close the applications and wait for any update to finish."
    fi
    if [[ "$1" == solidworks ]] && { swl_claimed "$1" || swl_solidworks_runs; }; then
        status=1
    else
        read -r stat < "/proc/$$/stat"
        stat=${stat##*) }
        set -- "$1" $stat
        printf '%s %s\n' "$$" "${21}" > "$WINEPREFIX/.swl-in-use.$1" ||
            swl_die "could not record the $1 session in $WINEPREFIX"
    fi
    exec {lock}>&-   # Wine's programs must not inherit the lock
    return $status
}
# Match the whole executable name, just like the Windows process snapshot in
# open-in-running.c. "Copy of SLDWORKS.exe" is a different program.
swl_solidworks_runs() {
    local processes
    processes=$(swl_prefix_processes)
    [[ ${processes,,} =~ (^|$'\n')[0-9]+\ sldworks\.exe($|$'\n') ]]
}

# Is the process with this claim still running? Starts no process, so it can be polled.
swl_claimed() {  # <solidworks|edrawings|3dexperience|update|drawcompare>
    local pid start stat
    read -r pid start 2>/dev/null < "$WINEPREFIX/.swl-in-use.$1" || return 1
    read -r stat 2>/dev/null < "/proc/$pid/stat" || return 1
    set -- ${stat##*) }
    [[ "$1" != Z && "${20}" == "$start" ]]
}
swl_prefix_claimed() {
    swl_claimed solidworks || swl_claimed edrawings || swl_claimed 3dexperience ||
        swl_claimed update || swl_claimed drawcompare
}

# End the programs that SOLIDWORKS left running, then wait until Wine and the licence service have shut
# down in their normal way.
swl_end_background() {
    local pid exe i
    WINEDEBUG=-all timeout 30 wine net stop RemoteSolverDispatcher >/dev/null 2>&1 || true
    [[ "$(swl_prefix_processes)" != *" 3DEXPERIENCELauncher.exe"* ]] ||
        WINEDEBUG=-all timeout 30 wine net stop 3DEXPERIENCELauncher >/dev/null 2>&1 || true
    while read -r pid exe; do
        case "${exe,,}" in
            microsoftedgeupdate.exe|3dexperiencelauncher*.exe|edmserverv6.exe) kill -TERM "$pid" 2>/dev/null || true ;;
        esac
    done < <(swl_prefix_processes)
    for ((i = 0; i < 40; i++)); do
        swl_wineserver_running || return 0
        sleep 0.5
    done
    swl_warn "still running in $WINEPREFIX: $(swl_prefix_processes | cut -d' ' -f2- | sort -u | paste -sd' ')"
}

# Wait until SOLIDWORKS and all other programs in the prefix are closed, then end what is left.
# There is one watcher for each prefix, no matter how often the launcher is started.
swl_end_background_when_closed() {
    local watch closing pid exe program='' helpers stuck waited=0 patience
    exec {watch}>"$WINEPREFIX/.swl-watcher" {closing}>"$WINEPREFIX/.swl-closing" || return 0
    flock -w 2 "$watch" || return 0
    while :; do
        while swl_prefix_claimed || [[ -n "$program" && -e "/proc/$program" ]]; do waited=0; sleep 2; done
        flock "$closing"
        program='' helpers=() patience=10
        while read -r pid exe; do
            case $(swl_program_kind "$exe") in
                program) program=$pid ;;
                helper) helpers+=("$pid") ;;
                connector) helpers+=("$pid"); patience=120 ;;
            esac
        done < <(swl_prefix_processes)
        if [[ -z "$program" ]] && ! swl_prefix_claimed; then
            mapfile -t stuck < <(swl_stuck_processes SLDWORKS.exe eDrawings.exe)
            if (( ${#helpers[@]} + ${#stuck[@]} == 0 )); then
                swl_wineserver_running || return 0
                swl_log "all programs are closed: ending the background services"
                ( exec {watch}>&- {closing}>&-; swl_end_background )   # Wine must not inherit the locks
                return 0
            elif (( waited >= patience )); then   # SOLIDWORKS crashed or hung while it was closing
                swl_log "ending what SOLIDWORKS left running (processes ${helpers[*]} ${stuck[*]})"
                kill -KILL "${helpers[@]}" "${stuck[@]}" 2>/dev/null || true
            fi
        fi
        flock -u "$closing"
        sleep 2
        waited=$((waited + 2))
    done
}

# Stop with an error while SOLIDWORKS or another program is open in the prefix. Helper programs need
# a few seconds to exit after SOLIDWORKS has closed, so wait for those.
swl_require_closed() {
    local program i
    swl_claim_prefix "${1:-update}"
    for ((i = 0; i < 20; i++)); do
        program=$(swl_prefix_program) || return 0
        [[ "${program,,}" != sldworks.exe ]] || swl_die "SOLIDWORKS is open. Close it and run this again."
        ((i)) || swl_log "waiting for $program to close"
        sleep 1
    done
    swl_die "$program is still running in $WINEPREFIX. Close it and run this again."
}

# The wine.inf time this prefix was set up with. Wine writes the file with a Windows line ending.
swl_prefix_stamp() { tr -d '\r' 2>/dev/null < "$WINEPREFIX/.update-timestamp"; }

# Replace the installed Wine with the complete one in directory $1. The old one is kept in
# $SWL_WINE_DIR.previous if it is a different build, so ./update.sh --rollback can bring it back.
swl_swap_wine() {
    local new="$1" dir previous old inf stamp program
    dir=$(realpath -m -- "$SWL_WINE_DIR")
    previous="$dir.previous" old="$dir.old" inf=share/wine/wine.inf
    if program=$(swl_prefix_program); then
        swl_die "$program is open, so Wine was not replaced. Close it and run this again."
    fi
    if [[ -d "$dir" ]]; then
        # Wine's services outlive SOLIDWORKS, and a new Wine cannot use the old wineserver.
        if swl_wineserver_running && [[ -x "$dir/bin/wineserver" ]]; then
            "$dir/bin/wineserver" -k || true
        fi
        rm -rf -- "$old"
        mv -T -- "$dir" "$old"
    fi
    if ! mv -T -- "$new" "$dir"; then
        [[ ! -d "$old" ]] || mv -T -- "$old" "$dir"
        swl_die "could not put the new Wine in place, the installed one was not changed"
    fi
    [[ -d "$old" ]] || return 0
    # Only a changed wine.inf calls for an update of the prefix (scripts/04 does it).
    if [[ -f "$WINEPREFIX/.update-timestamp" ]] && stamp=$(swl_prefix_stamp) &&
       [[ "$stamp" == "$(stat -c %Y "$old/$inf")" ]] && cmp -s "$old/$inf" "$dir/$inf"; then
        stat -c %Y "$dir/$inf" > "$WINEPREFIX/.update-timestamp"
    fi
    if [[ -f "$old/.swl-build" ]] && ! cmp -s "$old/.swl-build" "$dir/.swl-build"; then
        rm -rf -- "$previous"
        mv -T -- "$old" "$previous"
    else
        rm -rf -- "$old"
    fi
}

# True if the installed Wine has another wine.inf than the one this prefix was set up with.
swl_prefix_outdated() {
    local stamp
    [[ -f "$WINEPREFIX/.update-timestamp" ]] || return 1
    stamp=$(swl_prefix_stamp)
    [[ "$stamp" != disable && "$stamp" != "$(stat -c %Y "$SWL_WINE_DIR/share/wine/wine.inf" 2>/dev/null)" ]]
}

# Identify the prefix settings that scripts/04 applies.
swl_settings_id() {
    cat "$SWL_REPO/config/wine-tweaks.reg" "$SWL_REPO/scripts/04-populate-prefix.sh" | sha256sum | cut -d' ' -f1
}

# Desktop notification. Without a notification service, notify-send would wait a minute for one.
swl_notify() {  # <title> <text>
    timeout 3 notify-send -a SOLIDWORKS "$1" "$2" 2>/dev/null || true
}

# Tell the user when Wine is older than this checkout: always in the terminal, and once for each
# version on the desktop, because the menu entry has no terminal.
swl_check_wine_build() {
    local want seen="$SWL_DATA/.swl-update-notice"
    [[ -f "$SWL_WINE_DIR/.swl-build" ]] || return 0
    want=$(swl_wine_build_id)
    [[ "$(cat "$SWL_WINE_DIR/.swl-build")" != "$want" ]] || return 0
    swl_warn "Wine does not match this version of the project. Close SOLIDWORKS and run $SWL_REPO/update.sh"
    [[ "$(cat "$seen" 2>/dev/null)" != "$want" ]] || return 0
    printf '%s\n' "$want" > "$seen" || return 0
    swl_notify "SOLIDWORKS: finish the update" \
        "Newer Wine fixes are ready to install. Close SOLIDWORKS and run $SWL_REPO/update.sh"
}

# Windows programs in this prefix whose main thread has ended while other threads keep running,
# from the given executable names. SOLIDWORKS crashed once like this while exiting (a stack overflow
# in its main thread, then Gecko threads faulting): its windows and UI thread were gone for good,
# but 140 threads kept its memory and the wineserver alive. Linux then shows the process as a zombie
# with threads; its own cmdline and environ are empty, so read them through one of the live threads.
swl_stuck_processes() {
    local pid task exe prefix name want
    for pid in $(ps -u "$(id -u)" -o pid=,stat= 2>/dev/null | awk '$2 ~ /^Z/ {print $1}'); do
        for task in "/proc/$pid/task/"*; do
            [[ "${task##*/}" != "$pid" ]] || continue
            IFS= read -r -d '' exe 2>/dev/null < "$task/cmdline" || continue
            IFS= read -r -d '' prefix < <(grep -zm1 '^WINEPREFIX=' "$task/environ" 2>/dev/null) || continue
            if [[ "${prefix#WINEPREFIX=}" -ef "$WINEPREFIX" ]]; then
                name=${exe##*/}
                name=${name##*\\}
                for want in "$@"; do
                    [[ "${name,,}" == "${want,,}" ]] && printf '%s\n' "$pid"
                done
            fi
            break
        done
    done
}

# X11 queries can block while the compositor or XWayland is starting or restarting.
swl_display_probe() {
    timeout --kill-after=1s 5s "$@" 2>/dev/null
}

# The wineserver keeps the screen layout it saw when it started, and the background services keep it
# running after SOLIDWORKS closes. After a monitor change, or a suspend that changed XWayland's screen
# size, SOLIDWORKS would start with the old layout: half off screen, partly black, clicks landing in
# the wrong place. Record the layout separately for each prefix, and restart its wineserver
# when the layout has changed, unless a program is running in the prefix.
swl_check_screen_layout() {
    command -v xrandr >/dev/null || return 0
    local monitors now status=0 saved="$WINEPREFIX/.swl-screen-layout"
    monitors=$(swl_display_probe xrandr --listmonitors) || status=$?
    case $status in
        0) ;;
        124|137) swl_die "xrandr did not complete within 5 seconds while querying the X display" ;;
        *) return 0 ;;
    esac
    now=$(awk 'NR > 1 {print $3, $4}' <<< "$monitors")
    [[ -n "$now" ]] || return 0
    if swl_wineserver_running && [[ -f "$saved" && "$(cat "$saved")" != "$now" ]]; then
        if swl_prefix_busy; then
            swl_warn "the screen layout changed since Wine started; if SOLIDWORKS' windows are misplaced, close everything in the prefix and start it again"
            return 0
        fi
        swl_log "screen layout changed: restarting the wineserver"
        wineserver -k 2>/dev/null || true
        sleep 1
    fi
    if ! swl_wineserver_running || [[ ! -f "$saved" ]]; then printf '%s\n' "$now" > "$saved"; fi
}

swl_sync_dpi() {
    local dpi="${SWL_DPI:-}" cur resources
    if [[ -z "$dpi" ]]; then
        resources=$(swl_display_probe xrdb -query) || return 0
        dpi=$(awk '/^Xft.dpi:/{printf "%d", $2}' <<< "$resources")
    fi
    [[ "$dpi" =~ ^[0-9]+$ ]] || return 0
    cur=$(awk '/^\[Control Panel\\\\Desktop\]/{s=1;next} /^\[/{s=0} s && /^"LogPixels"=dword:/{sub(/.*dword:/,""); print; exit}' \
          "$WINEPREFIX/user.reg" 2>/dev/null || true)
    if [[ "$cur" =~ ^[0-9a-fA-F]{1,8}$ ]]; then cur=$((16#$cur)); fi
    [[ "$cur" == "$dpi" ]] && return 0
    if swl_wineserver_running && swl_prefix_busy; then
        swl_warn "desktop DPI is $dpi but Wine uses ${cur:-96}; close all Wine programs in this prefix to apply it"
        return 0
    fi
    swl_log "setting Wine DPI to $dpi"
    WINEDEBUG=-all wine reg add 'HKCU\Control Panel\Desktop' /v LogPixels /t REG_DWORD /d "$dpi" /f >/dev/null 2>&1 || true
    WINEDEBUG=-all wine reg add 'HKLM\System\CurrentControlSet\Hardware Profiles\Current\Software\Fonts' /v LogPixels /t REG_DWORD /d "$dpi" /f >/dev/null 2>&1 || true
    # Wait for the registry to be saved and the old display configuration to be discarded.
    if wineserver -k 2>/dev/null; then wineserver -w; fi
}

# Let the Open and Save dialogs follow the desktop's light or dark setting (patch 0060), as on Windows.
# SWL_THEME=light or SWL_THEME=dark overrides the desktop.
swl_sync_theme() {
    local theme="${SWL_THEME:-}" dark cur
    if [[ -z "$theme" ]]; then
        # The desktop portal answers 1 for dark, 2 for light and 0 for no preference.
        case "$(timeout 3 busctl --user call org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop \
                org.freedesktop.portal.Settings Read ss org.freedesktop.appearance color-scheme 2>/dev/null)" in
            *"u 1") theme=dark ;;
            *"u 0"|*"u 2") theme=light ;;
            *) return 0 ;;
        esac
    fi
    case "$theme" in
        dark) dark=1 ;;
        light) dark=0 ;;
        *) swl_warn "SWL_THEME must be light or dark, not '$theme'"; return 0 ;;
    esac
    cur=$(awk '/^\[Software\\\\Wine\\\\File Dialogs\]/{s=1;next} /^\[/{s=0}
               s && /^"DarkMode"=dword:/{sub(/.*dword:0*/,""); print $0 + 0; exit}' \
          "$WINEPREFIX/user.reg" 2>/dev/null || true)
    [[ "${cur:-0}" == "$dark" ]] && return 0
    swl_log "using $theme file dialogs"
    WINEDEBUG=-all wine reg add 'HKCU\Software\Wine\File Dialogs' /v DarkMode /t REG_DWORD /d "$dark" /f \
        >/dev/null 2>&1 || true
}

# Present the GPU to SOLIDWORKS with the vendor/renderer strings the vendor's Windows driver uses
# (Mesa: "AMD" / "AMD Radeon RX 9060 XT (radeonsi, gfx1200, ...)"; Windows: "ATI Technologies Inc." /
# "AMD Radeon RX 9060 XT"). SOLIDWORKS keys its graphics allow-list and RealView on these strings.
# Needs patch 0010 (WINE_GL_VENDOR/WINE_GL_RENDERER). SWL_GL_IDENTITY=0 disables automatic overrides.
swl_gl_identity() {
    local auto=${SWL_GL_IDENTITY:-1} stamp="$WINEPREFIX/.swl-gl-identity"
    local info renderer='' vendor='' version='' ident
    local overrides="${WINE_GL_RENDERER:-}${WINE_GL_VENDOR:-}${WINE_GL_VERSION:-}"
    [[ "$auto" == 1 || -f "$stamp" || -n "$overrides" ]] || return 0

    if [[ -z "${WINE_GL_RENDERER:-}" || -z "${WINE_GL_VENDOR:-}" || -z "${WINE_GL_VERSION:-}" ]]; then
        if command -v glxinfo >/dev/null && info=$(swl_display_probe glxinfo -B); then
            renderer=$(sed -n 's/^OpenGL renderer string: //p' <<<"$info")
            vendor=$(sed -n 's/^OpenGL vendor string: //p' <<<"$info")
            version=$(sed -n 's/^OpenGL version string: //p' <<<"$info")
        elif [[ "$auto" == 1 && -z "${WINE_GL_RENDERER:-}" ]] && ! command -v glxinfo >/dev/null; then
            swl_warn "glxinfo (mesa-utils) not found: GPU identity not set"
        fi
    fi
    if [[ "$auto" == 1 && -z "${WINE_GL_RENDERER:-}" ]]; then
        case "$renderer" in
            *radeonsi*|*Radeon*|AMD*)
                # SOLIDWORKS matches the "4.6.<build>" part of AMD's Windows version against
                # its allow-list. The default matches Adrenalin 26.10.1.
                export WINE_GL_VENDOR="ATI Technologies Inc." WINE_GL_RENDERER="${renderer%% (*}" SWL_RV_FAMILY=R420
                export WINE_GL_VERSION="${SWL_AMD_GL_VERSION:-4.6.261008 Compatibility Profile Context 26.10.1.261008}" ;;
            *Intel*)
                local intel_renderer=${renderer#Mesa }
                export WINE_GL_VENDOR="Intel" WINE_GL_RENDERER="${intel_renderer%% (*}" SWL_RV_FAMILY=Other ;;
        esac
    fi
    overrides="${WINE_GL_RENDERER:-}${WINE_GL_VENDOR:-}${WINE_GL_VERSION:-}"
    # A prefix using the native GPU for the first time has no override to invalidate.
    [[ -f "$stamp" || -n "$overrides" ]] || return 0
    renderer=${WINE_GL_RENDERER:-$renderer}
    [[ -n "$renderer" ]] || return 0
    vendor=${WINE_GL_VENDOR:-$vendor}
    version=${WINE_GL_VERSION:-$version}
    if [[ -n "$overrides" ]]; then
        swl_log "GPU identity for SOLIDWORKS: $vendor / $renderer${version:+ / $version}"
    fi
    ident="$vendor|$renderer|$version"

    # SOLIDWORKS caches its graphics validation in AllowList\Current and only redoes it when the
    # vendor or renderer change: clear it whenever the identity we present changes.
    if [[ "$(cat "$stamp" 2>/dev/null)" != "$ident" ]]; then
        local key='HKCU\Software\SolidWorks\AllowList\Current'
        # Ensure the key exists first. `reg delete` uses the same exit status for a
        # missing key as for a failed deletion.
        if WINEDEBUG=-all wine reg add "$key" /f >/dev/null 2>&1 &&
           WINEDEBUG=-all wine reg delete "$key" /f >/dev/null 2>&1; then
            printf '%s\n' "$ident" > "$stamp" || swl_warn "could not record the GPU identity in $stamp"
        else
            swl_warn "could not clear the SOLIDWORKS graphics cache, will retry next launch"
        fi
    fi
}

# Enable RealView for the detected GPU (SWL_REALVIEW=0 to skip): the usual allow-list entry
# Gl2Shaders\<family>\<renderer>, as people do on Windows for non-certified cards.
swl_realview() {
    [[ "${SWL_REALVIEW:-1}" == 1 && -n "${WINE_GL_RENDERER:-}" && -n "${SWL_RV_FAMILY:-}" ]] || return 0
    local key="HKCU\\Software\\SolidWorks\\AllowList\\Gl2Shaders\\$SWL_RV_FAMILY\\$WINE_GL_RENDERER"
    grep -qF "Gl2Shaders\\\\$SWL_RV_FAMILY\\\\$WINE_GL_RENDERER]" "$WINEPREFIX/user.reg" 2>/dev/null && return 0
    swl_log "enabling RealView for $WINE_GL_RENDERER"
    WINEDEBUG=-all wine reg add "$key" /v Workarounds /t REG_DWORD /d 0x30408 /f >/dev/null 2>&1 || true
}

# "Use Performance Pipeline 2020" (Tools > Options > Performance > Enhanced graphics performance):
# SOLIDWORKS' OpenGL 4 renderer. It draws nothing if Wine lacks patch 0062, so it stays off there.
# With the patch it is turned on once; after that the option in SOLIDWORKS decides.
# SWL_PERF_PIPELINE=0 or 1 sets it for this and later starts.
swl_sw_settings() {
    local value="${SWL_PERF_PIPELINE:-}" marker="$WINEPREFIX/.swl-performance-pipeline"
    if [[ -z "$value" ]]; then
        if ! grep -qs 'searching without one' "$SWL_WINE_DIR/lib/wine/x86_64-windows/opengl32.dll"; then
            value=0
            rm -f "$marker"
        elif [[ ! -e "$marker" ]]; then
            value=1
        else
            return 0
        fi
    fi
    [[ "$value" == [01] ]] || { swl_warn "SWL_PERF_PIPELINE must be 0 or 1, not '$value'"; return 0; }
    WINEDEBUG=-all wine reg add 'HKCU\Software\SolidWorks\SOLIDWORKS 2026\Performance' \
        /v 'Use Performance Pipeline 2020' /t REG_DWORD /d "$value" /f >/dev/null 2>&1 || return 0
    [[ "$value" == 0 && -z "${SWL_PERF_PIPELINE:-}" ]] || touch "$marker"
}

# SOLIDWORKS unpacks about 800 toolbar icons into the Temp folder in each session and deletes them when it
# exits. A session that crashed leaves them behind. Wine compares each new file name with all files of the
# folder, so thousands of old icons slow down every temporary file. No program is running when this is called;
# still, keep those of the last hour.
swl_remove_old_icons() {
    local temp uuid='[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}'
    swl_prefix_busy && return 0
    for temp in "$WINEPREFIX/drive_c/users/"*/AppData/Local/Temp; do
        [[ -d "$temp" ]] || continue
        find "$temp/" -maxdepth 1 -type f -mmin +60 -regextype posix-extended \
            -iregex ".*/(swt[0-9a-f]{1,4}|swpt_$uuid)\.tmp" -print0 2>/dev/null |
            LC_ALL=C xargs -0r grep -lZaP '^\x89PNG\r$' 2>/dev/null | xargs -0r rm -f -- || true
    done
}

# Wine keeps page-aligned copies of large libraries (patch 0125). A new version of a library replaces its copy.
# Those of libraries that are gone, such as an installer's, stay behind.
swl_remove_old_image_copies() {
    find "$WINEPREFIX/aligned-images/" -maxdepth 1 -type f -atime +30 -mtime +30 -delete 2>/dev/null || true
}

# A fixed runtime bypasses the Evergreen updater. Remember an explicitly supplied Linux directory
# during setup so later launches through the desktop entry can find it too.
swl_prepare_webview2_runtime() {
    local remember="${1:-0}" selected="${SWL_WEBVIEW2_DIR:-}" path converted record
    local selection="$WINEPREFIX/.swl-webview2-directory"
    swl_fixed_webview2=
    if [[ -z "$selected" && -f "$selection" ]]; then
        IFS= read -r -d '' selected < "$selection" || selected=
    fi
    [[ -n "$selected" ]] || return 0

    if ! path=$(realpath -e -- "$selected" 2>/dev/null) || [[ ! -f "$path/msedgewebview2.exe" ||
        ! -r "$path/msedgewebview2.exe" || ! -s "$path/msedgewebview2.exe" ]]; then
        if [[ -n "${SWL_WEBVIEW2_DIR:-}" ]]; then
            swl_die "WebView2 runtime executable not found in SWL_WEBVIEW2_DIR: $selected"
        fi
        swl_warn "saved WebView2 runtime directory is unavailable: $selected"
        return 0
    fi
    converted=$(winepath -w "$path") && [[ -n "$converted" ]] ||
        swl_die "could not convert the WebView2 runtime directory for Wine: $path"
    export WEBVIEW2_BROWSER_EXECUTABLE_FOLDER="$converted"
    swl_fixed_webview2="$path"

    if [[ "$remember" == 1 && -n "${SWL_WEBVIEW2_DIR:-}" ]]; then
        record=$(mktemp -- "$selection.XXXXXXXX") || swl_die "could not save the WebView2 runtime directory"
        if ! { printf '%s\0' "$path" > "$record" && mv -fT -- "$record" "$selection"; }; then
            rm -f -- "$record"
            swl_die "could not save the WebView2 runtime directory"
        fi
    fi
}

swl_has_evergreen_webview2_runtime() {
    local location executable
    for location in "$WINEPREFIX/drive_c/Program Files (x86)" "$WINEPREFIX/drive_c/Program Files" \
                    "$WINEPREFIX/drive_c/users/${USER:-$(id -un)}/AppData/Local"; do
        for executable in "$location/Microsoft/EdgeWebView/Application/"*/msedgewebview2.exe; do
            if [[ -f "$executable" && -r "$executable" && -s "$executable" ]]; then return 0; fi
        done
    done
    return 1
}

swl_has_webview2_runtime() {
    [[ -n "${swl_fixed_webview2:-}" ]] || swl_has_evergreen_webview2_runtime
}

swl_start_webview2_scheduler() {
    # The Evergreen updater registers a scheduled task. Start Wine's service first.
    WINEDEBUG=-all timeout --kill-after=3s 10s wine sc start Schedule >/dev/null 2>&1 || true
}

swl_install_webview2_runtime() {
    local installer="$1" status=0 i
    swl_start_webview2_scheduler
    swl_busy "installing the WebView2 runtime" "$SWL_LOGS/webview2.log" \
        timeout --kill-after=10s "${SWL_WEBVIEW2_INSTALL_TIMEOUT:-300s}" wine "$installer" /silent /install || status=$?
    if ((status == 0)); then
        # The updater may finish publishing the runtime after the launcher exits.
        for ((i = 0; i < 20; i++)); do
            swl_has_evergreen_webview2_runtime && return 0
            sleep .5
        done
    fi
    swl_has_evergreen_webview2_runtime && return 0
    swl_warn "WebView2 runtime was not found after the installer exited ($status)"
    return 1
}

# WebView2 browser arguments (machine policy; SOLIDWORKS' WebView2Loader ignores the environment
# variable). With SWL_WEBVIEW2_DEBUG_PORT set, WebView2 pages also get a Chrome DevTools port on
# 127.0.0.1 so scripts can drive them without the mouse (tests/cdp.py). Without it the default
# arguments from config/wine-tweaks.reg are restored.
#
# It also sets the Windows version of msedgewebview2.exe to 7 (as config/wine-tweaks.reg does), so
# the Installation Manager, which runs before 04-populate-prefix.sh imports that file, gets it too.
# Reporting Windows 10, Chromium composites into "Intermediate D3D Window" child windows
# (layered, WS_EX_NOREDIRECTIONBITMAP) that Wine never shows: the page renders (a DevTools
# screenshot shows it) but the window stays white, or black once something repaints. Reporting
# Windows 7, it draws into its own window with GDI, which works.
swl_webview2_args() {
    local args="--no-sandbox --disable-gpu --disable-gpu-compositing"
    [[ -n "${SWL_WEBVIEW2_DEBUG_PORT:-}" ]] && args+=" --remote-debugging-port=$SWL_WEBVIEW2_DEBUG_PORT"
    WINEDEBUG=-all wine reg add 'HKCU\Software\Wine\AppDefaults\msedgewebview2.exe' \
        /v Version /t REG_SZ /d win7 /f >/dev/null 2>&1 || return
    WINEDEBUG=-all wine reg add 'HKLM\Software\Policies\Microsoft\Edge\WebView2\AdditionalBrowserArguments' \
        /v '*' /t REG_SZ /d "$args" /f >/dev/null 2>&1
}
