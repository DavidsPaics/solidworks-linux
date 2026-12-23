#!/usr/bin/env bash
# Check that mail attachments outlive the application's own files. Uses a stand-in for the mail program.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing mail test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-mail.XXXXXXXX")
cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
export WINEPREFIX="$work/prefix"
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

mkdir -- "$work/bin"
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/arguments"\n' "$work" > "$work/bin/xdg-email"
chmod 700 -- "$work/bin/xdg-email"
export PATH="$work/bin:$PATH"

fail() { echo "$1" >&2; exit 1; }

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/send-$arch.exe" "$repo/tests/native/test_send_mail.c"
    timeout --kill-after=5s 90s "$wine_dir/bin/wine" "$work/send-$arch.exe" || fail "$arch: MAPISendMail failed"
    mapfile -t files < <(grep -A1 -x -- --attach "$work/arguments" | grep '^/' || true)
    (( ${#files[@]} == 2 )) || fail "$arch: ${#files[@]} attachments instead of 2"
    for i in 0 1; do
        [[ "${files[i]##*/}" == 'part with spaces.SLDPRT' ]] || fail "$arch: wrong name: ${files[i]##*/}"
        [[ -f "${files[i]}" ]] || fail "$arch: the attachment is gone before the mail program could read it"
    done
    [[ "$(cat -- "${files[@]}")" == firstsecond ]] || fail "$arch: wrong content"

    # Copies are removed when the next mail is sent, but only after a day.
    touch -d '2 days ago' -- "${files[0]%/*}"
    timeout --kill-after=5s 90s "$wine_dir/bin/wine" "$work/send-$arch.exe" || fail "$arch: MAPISendMail failed"
    [[ ! -e "${files[0]%/*}" ]] || fail "$arch: an old copy was not removed"
    [[ -f "${files[1]}" ]] || fail "$arch: a recent copy was removed"
    echo "$arch: attachments have the right name and content after the original files are gone: pass"
done
