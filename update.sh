#!/usr/bin/env bash
# Update this project: its scripts, the patched Wine and the settings of the Wine prefix.
# SOLIDWORKS itself is not changed.
set -euo pipefail
REPO="$(cd "$(dirname "$(readlink -f "$0")")" && pwd -P)"
source "$REPO/lib/common.sh"

usage() {
    cat <<'EOF'
Usage
  ./update.sh [--no-pull] [--no-deps]
  ./update.sh --rollback

  --no-pull   Use the project files as they are, without "git pull".
  --no-deps   Don't install system packages with sudo, even if the list changed.
  --rollback  Go back to the Wine from before the last update. Run it again to undo that.
EOF
}

PULL=1 DEPS=1 ROLLBACK=0
while (($#)); do
    case "$1" in
        --no-pull) PULL=0 ;;
        --no-deps) DEPS=0 ;;
        --rollback) ROLLBACK=1 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; swl_die "unknown option: $1" ;;
    esac
    shift
done
[[ $EUID != 0 ]] || swl_die "run as your normal user, not root (sudo is used only for packages)"
[[ -x "$SWL_WINE_DIR/bin/wine" && ! -f "$WINEPREFIX/.swl-media-install-pending" &&
   -f "$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe" ]] ||
    swl_die "the installation is not complete yet (run ./install.sh first)"

step() { printf '\n\033[1;32m==> %s\033[0m\n' "$*" >&2; }
check_closed() {
    ! swl_prefix_busy || swl_die "close SOLIDWORKS and the other Windows programs in $WINEPREFIX first"
}
check_closed

if [[ $ROLLBACK == 1 ]]; then
    previous="$(realpath -m -- "$SWL_WINE_DIR").previous"
    [[ -x "$previous/bin/wine" ]] || swl_die "there is no previous Wine to go back to"
    step "previous Wine"
    swl_swap_wine "$previous"
    ! swl_prefix_outdated || "$REPO/scripts/04-populate-prefix.sh" --no-copy
    swl_wine_build_id > "$SWL_DATA/.swl-update-notice"   # this mismatch is intended
    if [[ "$(cat "$SWL_WINE_DIR/.swl-build")" == "$(swl_wine_build_id)" ]]; then
        swl_log "the newest Wine is in use again"
    else
        swl_log "the Wine from before the last update is in use again. ./update.sh --rollback or ./update.sh undoes this."
    fi
    exit 0
fi

if [[ $PULL == 1 ]]; then
    step "project files"
    [[ "$(git -C "$REPO" rev-parse --show-toplevel 2>/dev/null)" == "$REPO" ]] ||
        swl_die "$REPO is not a git checkout. Download the new version of the project and run ./update.sh --no-pull in it."
    old=$(git -C "$REPO" rev-parse HEAD)
    git -C "$REPO" pull -q --ff-only ||
        swl_die "could not update the project files, see above (./update.sh --no-pull skips this step)"
    new=$(git -C "$REPO" rev-parse HEAD)
    if [[ "$old" == "$new" ]]; then
        swl_log "already the newest version"
    else
        git -C "$REPO" --no-pager log --no-merges --format='  - %s' "$old..$new" >&2
        if [[ $DEPS == 1 ]] && ! git -C "$REPO" diff --quiet "$old" "$new" -- scripts/00-install-deps.sh; then
            step "system packages"
            "$REPO/scripts/00-install-deps.sh"
        fi
        exec "$REPO/update.sh" --no-pull   # continue with the new version of this script
    fi
fi

step "patched Wine"
if [[ "$(cat "$SWL_WINE_DIR/.swl-build" 2>/dev/null)" == "$(swl_wine_build_id)" ]]; then
    swl_log "Wine is up to date"
else
    "$REPO/scripts/02-build-wine.sh"
fi

step "settings"
if ! swl_prefix_outdated && [[ "$(cat "$WINEPREFIX/.swl-settings" 2>/dev/null)" == "$(swl_settings_id)" ]]; then
    swl_log "settings are up to date"
else
    check_closed
    "$REPO/scripts/04-populate-prefix.sh" --no-copy
fi
if [[ -f "${XDG_DATA_HOME:-$HOME/.local/share}/applications/solidworks-linux.desktop" ]]; then
    "$REPO/bin/solidworks" --install-desktop
fi

printf '\nUp to date.\n' >&2
[[ ! -d "$(realpath -m -- "$SWL_WINE_DIR").previous" ]] ||
    printf 'If something works worse than before, ./update.sh --rollback brings the previous Wine back.\n' >&2
