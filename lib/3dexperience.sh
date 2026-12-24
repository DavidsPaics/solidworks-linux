# 3DEXPERIENCE: the Launcher in Wine, and the platform's web page in Firefox. Used by bin/solidworks and install.sh.
#
# The platform starts SOLIDWORKS through the 3DEXPERIENCE Launcher, a program on this computer that the web page talks
# to. The Launcher also installs the connector for SOLIDWORKS. Both come from the platform, after signing in.

SWL_3DX_LAUNCHER="$WINEPREFIX/drive_c/Program Files/Dassault Systemes/3DEXPERIENCE Launcher/3DEXPERIENCELauncherSysTray.exe"
SWL_3DX_BROWSER="$SWL_DATA/3dexperience-browser"

swl_is_3dx_launcher() {  # <msi>
    [[ "$(msiinfo export "$1" Property 2>/dev/null | tr -d '\r' | awk -F'\t' '$1 == "ProductName" { print $2 }')" == "3DEXPERIENCE Launcher" ]]
}

swl_install_3dx_launcher() {  # <msi>
    local msi rc=0
    msi=$(winepath -w "$1") || return 1
    swl_busy "installing the 3DEXPERIENCE Launcher" "$SWL_LOGS/3dexperience-launcher.log" \
        wine msiexec /i "$msi" /qn /norestart || rc=$?
    [[ -f "$SWL_3DX_LAUNCHER" ]] || { swl_warn "the 3DEXPERIENCE Launcher was not installed (exit $rc)"; return 1; }
    # Its service asks for confirmation in a window. Only an interactive service can show one (0x110).
    wine reg add 'HKLM\System\CurrentControlSet\Services\3DEXPERIENCELauncher' /v Type /t REG_DWORD /d 0x110 /f \
        >/dev/null 2>&1 || return 1
    wine net stop 3DEXPERIENCELauncher >/dev/null 2>&1 || true
    wine net start 3DEXPERIENCELauncher >/dev/null 2>&1 || true
}

# A Firefox profile of its own: the platform offers its programs only to browsers on Windows.
swl_3dx_browser_profile() {
    local version
    version=$(firefox --version 2>/dev/null | grep -oE '[0-9]+' | head -n 1) || version=""
    [[ -n "$version" ]] || return 1
    ( umask 077; mkdir -p -- "$SWL_3DX_BROWSER/downloads" )   # it will hold the sign-in
    cat > "$SWL_3DX_BROWSER/user.js" <<PREFS
// Written by solidworks-linux at each start. The platform offers its programs only to browsers on Windows, and those are
// the right ones here: SOLIDWORKS and the 3DEXPERIENCE Launcher run in Wine.
user_pref("general.useragent.override", "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:$version.0) Gecko/20100101 Firefox/$version.0");
user_pref("browser.startup.page", 3);
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.aboutwelcome.enabled", false);
user_pref("browser.download.folderList", 2);
user_pref("browser.download.dir", "$SWL_3DX_BROWSER/downloads");
PREFS
}

swl_start_3dx_launcher() {
    ( exec wine "$SWL_3DX_LAUNCHER" >/dev/null 2>&1 </dev/null ) &
}

# Open the platform and wait until the browser is closed. Installs the Launcher when it has been downloaded there.
swl_run_3dx() {  # [address]
    local browser file
    command -v firefox >/dev/null || swl_die "3DEXPERIENCE needs Firefox. Install it and start this again."
    swl_3dx_browser_profile || swl_die "could not prepare the browser profile $SWL_3DX_BROWSER"
    if [[ -f "$SWL_3DX_LAUNCHER" ]]; then
        swl_start_3dx_launcher
    else
        swl_notify "3DEXPERIENCE Launcher" "Sign in, start \"Design with SOLIDWORKS\" and download the Launcher. It is installed as soon as it is here."
    fi
    firefox --profile "$SWL_3DX_BROWSER" "$@" >/dev/null 2>&1 </dev/null &
    browser=$!
    while [[ ! -f "$SWL_3DX_LAUNCHER" ]] && kill -0 "$browser" 2>/dev/null; do
        sleep 2
        for file in "$SWL_3DX_BROWSER/downloads"/*.msi; do
            # Firefox keeps a .part file next to a download that is not complete.
            [[ -s "$file" && ! -e "$file.part" ]] && swl_is_3dx_launcher "$file" || continue
            if swl_install_3dx_launcher "$file"; then
                swl_start_3dx_launcher
                swl_notify "3DEXPERIENCE Launcher" "It is installed. Go on in the browser."
            else
                swl_notify "3DEXPERIENCE Launcher" "It could not be installed. See $SWL_LOGS/3dexperience-launcher.log"
            fi
            break 2
        done
    done
    wait "$browser" || true
}
