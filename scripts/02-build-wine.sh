#!/usr/bin/env bash
# Build a private, patched Wine for SOLIDWORKS. The system Wine is not touched.
#
# Fetches $SWL_WINE_TAG from WineHQ, applies wine/patches/*.patch, and installs to
# $SWL_WINE_DIR. Re-running rebuilds incrementally (uses ccache when installed).
# The new Wine replaces the installed one only when it is complete; the old one is kept in
# $SWL_WINE_DIR.previous (./update.sh --rollback).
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
if [[ "$SWL_WINE_SRC" == / || "$SWL_WINE_BUILD" == / || "$SWL_WINE_DIR" == / ]]; then
    swl_die "choose Wine source, build, and install directories below the filesystem root"
fi
mkdir -p "$SWL_DATA" "$SWL_LOGS"

if [[ ! -d "$SWL_WINE_SRC/.git" ]]; then
    swl_log "cloning $SWL_WINE_TAG"
    git clone --depth 1 --branch "$SWL_WINE_TAG" https://gitlab.winehq.org/wine/wine.git "$SWL_WINE_SRC"
fi

cd "$SWL_WINE_SRC"
exec {source_lock}<"$SWL_WINE_SRC"
flock -n "$source_lock" || swl_die "another build is using Wine source at $SWL_WINE_SRC"
mkdir -p "$SWL_WINE_BUILD"
if [[ ! "$SWL_WINE_BUILD" -ef "$SWL_WINE_SRC" ]]; then
    exec {build_lock}<"$SWL_WINE_BUILD"
    flock -n "$build_lock" || swl_die "another build is using $SWL_WINE_BUILD"
fi

# A newer Wine version: fetch it into the existing clone. The source changes together with the patches below.
have=$(git describe --tags --exact-match 2>/dev/null || true)
if [[ "$have" != "$SWL_WINE_TAG" ]]; then
    if ! git rev-parse -q --verify "refs/tags/$SWL_WINE_TAG^{commit}" >/dev/null; then
        swl_log "fetching $SWL_WINE_TAG"
        git fetch -q --depth 1 origin "refs/tags/$SWL_WINE_TAG:refs/tags/$SWL_WINE_TAG" ||
            swl_die "could not fetch $SWL_WINE_TAG into $SWL_WINE_SRC"
    fi
    swl_log "Wine source: ${have:-unknown version} -> $SWL_WINE_TAG"
fi
base=$(git rev-parse --verify "refs/tags/$SWL_WINE_TAG^{commit}")

stamp="$SWL_WINE_SRC/.swl-patches"
want=$(cat "$SWL_REPO"/wine/patches/*.patch | sha256sum | cut -d' ' -f1)
build_id=$(swl_wine_build_id "$want")
apply_wine_patches() (
    local scratch desired_tree current_tree patch path
    local added="$stamp.added"
    scratch=$(mktemp -d "$SWL_WINE_SRC/.swl-patches.XXXXXXXX")
    trap 'rm -rf -- "$scratch"' EXIT

    # Apply the complete series to a temporary index before changing any source files.
    export GIT_INDEX_FILE="$scratch/desired"
    git read-tree "$base"
    swl_log "applying patches"
    for patch in "$SWL_REPO"/wine/patches/*.patch; do
        swl_log "  $(basename "$patch")"
        git apply --cached "$patch"
    done
    desired_tree=$(git write-tree)
    git diff --cached --name-only --no-renames --diff-filter=A -z "$base" > "$scratch/desired-added"
    # Relative to the source as it is now, a newer Wine version adds files of its own as well.
    git diff --cached --name-only --no-renames --diff-filter=A -z HEAD > "$scratch/checkout-added"

    # Capture the current source, including files introduced by earlier patches. Git can then
    # check out the delta without rewriting sources whose final content and mode are unchanged.
    export GIT_INDEX_FILE="$scratch/current"
    git read-tree HEAD
    git add -u -- .
    if [[ -f "$added" ]]; then
        while IFS= read -r -d '' path; do
            if [[ -f "$path" || -L "$path" ]]; then
                git add -f -- "$path"
            elif [[ -e "$path" ]]; then
                swl_die "a file added by a Wine patch was replaced by a directory: $path"
            fi
        done < "$added"
        sort -zu -- "$added" "$scratch/checkout-added" > "$scratch/pending-added"
    else
        cp -- "$scratch/checkout-added" "$scratch/pending-added"
    fi
    current_tree=$(git write-tree)
    git read-tree -n -m -u "$current_tree" "$desired_tree"

    # Track both sets of added files during checkout so an interrupted update can be retried.
    mv -fT -- "$scratch/pending-added" "$added"
    git read-tree -m -u "$current_tree" "$desired_tree"
    if [[ "$(git rev-parse HEAD)" != "$base" ]]; then
        # Configure again, but keep the object files for an incremental build.
        rm -f -- "$SWL_WINE_BUILD/Makefile"
        git update-ref --no-deref HEAD "$base"
        env -u GIT_INDEX_FILE git read-tree HEAD
    fi
    mv -fT -- "$scratch/desired-added" "$added"
    printf '%s\n' "$want" > "$scratch/stamp"
    mv -fT -- "$scratch/stamp" "$stamp"
)
if [[ "$have" != "$SWL_WINE_TAG" || "$(cat "$stamp" 2>/dev/null)" != "$want" ]]; then
    apply_wine_patches
fi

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
# An interrupted compiler can leave an empty object with a recent timestamp.
for dir in dlls libs loader programs server tools; do
    [[ -d "$dir" && ! -L "$dir" ]] || continue
    find "$dir" -xdev -type f -name '*.o' -empty -delete
done
swl_log "counting build steps"
total=$(make -n 2>/dev/null | grep -vcE '^([[:space:]]|make|Wine build complete|$)' || true)
swl_log "building: $total steps (full log: $log)"
if ! nice make -j"$(nproc)" 2>&1 | tee "$log" | build_progress "${total:-0}"; then
    swl_warn "first errors in the log:"
    grep -n -m 10 -A 4 -E ': (fatal )?error:' "$log" >&2 || tail -n 30 "$log" >&2
    swl_die "build failed, full log: $log"
fi
# Install next to the current Wine and swap the two directories at the end. If anything fails, or
# SOLIDWORKS is open, the installed Wine stays as it is.
staging="$SWL_WINE_DIR.new"
new="$staging$SWL_WINE_DIR"
rm -rf -- "$staging"
trap 'rm -rf -- "$staging"' EXIT
rm -f -- "$SWL_LOGS/wine-install.log"
swl_busy "installing Wine" "$SWL_LOGS/wine-install.log" make install DESTDIR="$staging" ||
    swl_die "install failed, see $SWL_LOGS/wine-install.log"
if ! installed_version=$("$new/bin/wine" --version) || [[ -z "$installed_version" ]]; then
    swl_die "cannot run the new Wine, the installed one was not changed"
fi
# Give the installed wine.inf a stable mtime (that of its source). Wine updates a prefix whenever
# wine.inf is newer than the prefix's .update-timestamp; with native .NET in the prefix that update
# pops up "rundll32.exe - This application could not be started" (wine.inf re-registers mscoree.dll).
touch -r "$SWL_WINE_SRC/loader/wine.inf.in" "$new/share/wine/wine.inf"
printf '%s\n' "$build_id" > "$new/.swl-build"
swl_swap_wine "$new"
swl_log "installed: $installed_version in $SWL_WINE_DIR"
