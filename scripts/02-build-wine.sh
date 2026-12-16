#!/usr/bin/env bash
# Build a private, patched Wine for SOLIDWORKS. The system Wine is not touched.
#
# Fetches $SWL_WINE_TAG from WineHQ, applies wine/patches/*.patch, and installs to
# $SWL_WINE_DIR. Re-running rebuilds incrementally (uses ccache when installed).
#
# Build dependencies: scripts/00-install-deps.sh installs them.
set -euo pipefail
source "$(dirname "$0")/../lib/common.sh"
# Resolve paths before changing directories into the source and build trees.
SWL_DATA=$(realpath -m -- "$SWL_DATA")
SWL_LOGS=$(realpath -m -- "$SWL_LOGS")
SWL_WINE_SRC=$(realpath -m -- "$SWL_WINE_SRC")
SWL_WINE_BUILD=$(realpath -m -- "$SWL_WINE_BUILD")
SWL_WINE_DIR=$(realpath -m -- "$SWL_WINE_DIR")
WINEPREFIX=$(realpath -m -- "$WINEPREFIX")
mkdir -p "$SWL_DATA" "$SWL_LOGS"

if [[ ! -d "$SWL_WINE_SRC/.git" ]]; then
    swl_log "cloning $SWL_WINE_TAG"
    git clone --depth 1 --branch "$SWL_WINE_TAG" https://gitlab.winehq.org/wine/wine.git "$SWL_WINE_SRC"
fi

cd "$SWL_WINE_SRC"
have=$(git describe --tags --exact-match 2>/dev/null || true)
[[ "$have" == "$SWL_WINE_TAG" ]] || swl_die "$SWL_WINE_SRC is at '$have', expected $SWL_WINE_TAG (remove it to re-clone)"

# (Re)apply patches onto a clean tree, keeping mtimes of unchanged files so make stays incremental.
stamp="$SWL_WINE_SRC/.swl-patches"
want=$(cat "$SWL_REPO"/wine/patches/*.patch | sha256sum | cut -d' ' -f1)
build_id=$(swl_wine_build_id "$want")
if [[ "$(cat "$stamp" 2>/dev/null)" != "$want" ]]; then
    swl_log "applying patches"
    # A failed reset or patch application leaves the source tree only partially updated.
    rm -f "$stamp"
    git diff --name-only | xargs -r git checkout --
    for p in "$SWL_REPO"/wine/patches/*.patch; do
        swl_log "  $(basename "$p")"
        git apply "$p"
    done
    echo "$want" > "$stamp"
fi

mkdir -p "$SWL_WINE_BUILD"
cd "$SWL_WINE_BUILD"
# With --enable-archs, configure picks the PE cross compilers from x86_64_CC / i386_CC (CROSSCC is
# not read), so each one is wrapped in ccache here.
use_ccache=0
if command -v ccache >/dev/null; then
    use_ccache=1
    export CC="ccache gcc" x86_64_CC="ccache x86_64-w64-mingw32-gcc" i386_CC="ccache i686-w64-mingw32-gcc"
fi
# The Makefile records the paths used by configure. Reuse it only if it still builds
# from this source, installs to this destination, and uses the selected compilers.
if [[ -f Makefile ]]; then
    configured_with_ccache=0
    if grep -q '^x86_64_CC = ccache ' Makefile; then
        configured_with_ccache=1
    fi
    if ! grep -Fxq "srcdir = $SWL_WINE_SRC" Makefile ||
       ! grep -Fxq "prefix = $SWL_WINE_DIR" Makefile; then
        swl_log "Wine source or install directory changed, reconfiguring"
        rm -- Makefile
    elif [[ "$use_ccache" != "$configured_with_ccache" ]]; then
        swl_log "compilers changed, reconfiguring"
        rm -- Makefile
    fi
fi
if [[ ! -f Makefile ]]; then
    swl_log "configuring"
    if ! CROSSCFLAGS="-O2 -pipe -g" "$SWL_WINE_SRC/configure" --prefix="$SWL_WINE_DIR" \
        --disable-tests --enable-archs=x86_64,i386 --enable-build-id > "$SWL_LOGS/wine-configure.log" 2>&1; then
        rm -f -- Makefile
        swl_die "configure failed, see $SWL_LOGS/wine-configure.log"
    fi
fi
# Build with a progress line. The full make output still goes to the log, unchanged; the terminal
# gets one status line (steps done/total, elapsed, estimated time left, current target), every
# compiler error as it happens, and a warning count at the end.
#
# A "step" is one command make runs: make echoes each command, continuation lines indented, so
# every unindented line of output is one step. `make -n` prints the same commands without running
# them, which gives the total (~20 s for a full build, under a second when little has changed).
fmt_time() { printf '%d:%02d' $(($1 / 60)) $(($1 % 60)); }
build_progress() {
    local total=$1 n=0 warnings=0 errors=0 line target pct left status shown=-1
    local start=$SECONDS tty=0
    [[ -t 2 ]] && tty=1
    while IFS= read -r line; do
        case "$line" in
            *": error:"*|*": fatal error:"*|*"*** "*|*" Error "[0-9]*)
                errors=$((errors + 1))
                ((tty)) && printf '\r\033[K' >&2
                printf '\033[1;31m%s\033[0m\n' "$line" >&2
                continue ;;
            *": warning:"*) warnings=$((warnings + 1)); continue ;;
            [[:space:]]*|"make"*|"Wine build complete."*|"") continue ;;
        esac
        n=$((n + 1))
        target=${line#* -o }
        [[ "$target" == "$line" ]] && target=${line%% -*} || target=${target%% *}
        if ((total > 0)); then
            ((n > total)) && total=$n   # make -n undercounts generated rules a little
            pct=$((n * 100 / total))
            left="?"
            ((n >= 20 && SECONDS - start >= 10)) &&
                left="~$(fmt_time $(( (SECONDS - start) * (total - n) / n )))"
            status="$(printf '%3d%%  %d/%d  %s elapsed, %s left' "$pct" "$n" "$total" \
                "$(fmt_time $((SECONDS - start)))" "$left")"
        else
            pct=0; status="$n steps  $(fmt_time $((SECONDS - start))) elapsed"
        fi
        if ((tty)); then
            printf '\r\033[K\033[1;34m[swl]\033[0m %s  %.60s' "$status" "$target" >&2
        elif ((pct / 5 != shown)); then   # not a terminal (piped, logged): a line every 5 %
            shown=$((pct / 5)); swl_log "$status"
        fi
    done
    ((tty)) && printf '\r\033[K' >&2
    swl_log "$n steps in $(fmt_time $((SECONDS - start))), $warnings compiler warnings, $errors error lines"
}

log="$SWL_LOGS/wine-build.log"
swl_log "counting build steps"
total=$(make -n 2>/dev/null | grep -vcE '^([[:space:]]|make|Wine build complete|$)' || true)
swl_log "building: $total steps (full log: $log)"
if ! nice make -j"$(nproc)" 2>&1 | tee "$log" | build_progress "${total:-0}"; then
    swl_warn "first errors in the log:"
    grep -n -m 10 -A 4 -E ': (fatal )?error:' "$log" >&2 || tail -n 30 "$log" >&2
    swl_die "build failed, full log: $log"
fi
swl_log "installing (log: $SWL_LOGS/wine-install.log)"
rm -f "$SWL_WINE_DIR/.swl-build"
make install > "$SWL_LOGS/wine-install.log" 2>&1 || swl_die "install failed, see $SWL_LOGS/wine-install.log"
if ! installed_version=$("$SWL_WINE_DIR/bin/wine" --version) || [[ -z "$installed_version" ]]; then
    swl_die "cannot run the installed Wine at $SWL_WINE_DIR/bin/wine"
fi
# Give the installed wine.inf a stable mtime (that of its source). Wine updates a prefix whenever
# wine.inf is newer than the prefix's .update-timestamp; with native .NET in the prefix that update
# pops up "rundll32.exe - This application could not be started" (wine.inf re-registers mscoree.dll).
# This way only real wine.inf changes trigger an update.
touch -r "$SWL_WINE_SRC/loader/wine.inf.in" "$SWL_WINE_DIR/share/wine/wine.inf"
if [[ -f "$WINEPREFIX/.update-timestamp" && "$(cat "$WINEPREFIX/.update-timestamp")" != disable ]]; then
    stat -c %Y "$SWL_WINE_DIR/share/wine/wine.inf" > "$WINEPREFIX/.update-timestamp"
fi
printf '%s\n' "$build_id" > "$SWL_WINE_DIR/.swl-build"
swl_log "installed: $installed_version in $SWL_WINE_DIR"
