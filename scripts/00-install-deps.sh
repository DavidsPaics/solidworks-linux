#!/usr/bin/env bash
# Install the packages the other scripts need: Wine's build dependencies (MinGW cross compilers
# included), winetricks, msitools, 7-Zip, and a few small tools. Uses sudo. Supported: Fedora and
# Arch Linux (and distributions based on them).
#
#   scripts/00-install-deps.sh          (asks for your password through sudo)
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"

[[ -r /etc/os-release ]] || swl_die "cannot identify the distribution (/etc/os-release missing)"
. /etc/os-release
family=""
for id in $ID ${ID_LIKE:-}; do
    case "$id" in fedora|rhel) family=fedora; break ;; arch) family=arch; break ;; esac
done
SUDO=sudo; [[ $EUID == 0 ]] && SUDO=

case "$family" in
fedora)
    swl_log "Fedora: Wine build dependencies (dnf builddep wine)"
    # builddep reads wine's source package: needs the source repositories
    if ! $SUDO dnf -y builddep wine --enablerepo=fedora-source --enablerepo=updates-source --skip-unavailable; then
        # some systems have OpenCL-ICD-Loader, which conflicts with ocl-icd-devel: OpenCL is optional
        swl_warn "that did not work, trying again without the optional OpenCL packages"
        $SUDO dnf -y builddep wine --enablerepo=fedora-source --enablerepo=updates-source --skip-unavailable \
            --exclude='ocl-icd*'
    fi
    swl_log "Fedora: tools"
    $SUDO dnf -y install mingw64-gcc mingw32-gcc ccache git-core rsync python3 curl \
        winetricks cabextract msitools 7zip glx-utils xrdb xrandr psmisc ;;
arch)
    swl_log "Arch: Wine build dependencies and tools"
    $SUDO pacman -Syu --needed --noconfirm \
        base-devel git mingw-w64-gcc ccache \
        alsa-lib ffmpeg fontconfig freetype2 gettext gnutls gst-plugins-base-libs libcups libgphoto2 \
        libpcap libpulse libxcomposite libxcursor libxi libxinerama libxkbcommon libxrandr libxxf86vm \
        mesa opencl-headers opencl-icd-loader pcsclite perl samba sane sdl2-compat unixodbc v4l-utils \
        vulkan-headers vulkan-icd-loader wayland \
        rsync python curl winetricks cabextract msitools 7zip mesa-utils xorg-xrdb xorg-xrandr psmisc ;;
*)
    swl_die "unsupported distribution '$ID': install Wine's build dependencies, MinGW (x86_64 and i686), winetricks, cabextract, msitools, 7-Zip, glxinfo, xrdb, xrandr and fuser yourself" ;;
esac
swl_log "dependencies installed"
