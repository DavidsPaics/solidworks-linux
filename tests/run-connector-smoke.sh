#!/usr/bin/env bash
# Check the Wine functions that the 3DEXPERIENCE connector needs, in a Wine prefix of their own.
# Nothing here connects to the platform.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in openssl python3 {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing connector test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-connector.XXXXXXXX")
servers=()
cleanup() {
    timeout --kill-after=2s 10s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
    timeout --kill-after=2s 10s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    ((${#servers[@]} == 0)) || kill "${servers[@]}" 2>/dev/null || true
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET WINE WINESERVER WINELOADER WINEDLLPATH
export WINEPREFIX="$work/prefix" WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'
export LC_ALL=C.UTF-8

failed=0
run() {
    timeout --kill-after=3s 60s "$wine_dir/bin/wine" "$@" < /dev/null 2>/dev/null | tr -d '\r' || failed=1
}

# is the library loaded somewhere, with a part of it in the memory file that Wine shares between processes?
is_shared() {
    local maps
    for maps in /proc/[0-9]*/maps; do
        [[ -O "$maps" ]] || continue
        maps=$(cat -- "$maps" 2>/dev/null) || continue
        [[ "$maps" != *"/drive_c/large.dll"* || "$maps" != *memfd:wine-mapping* ]] || return 0
    done
    return 1
}

timeout --kill-after=5s 90s "$wine_dir/bin/wine" wineboot -i > "$work/wineboot.log" 2>&1 < /dev/null
# in the session that creates a prefix, the SamSs service does not start, and TLS waits for it
timeout --kill-after=2s 20s "$wine_dir/bin/wineserver" -k
timeout --kill-after=2s 20s "$wine_dir/bin/wineserver" -w
drive="$WINEPREFIX/drive_c"

openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj '/CN=127.0.0.1' \
    -keyout "$work/server.key" -out "$work/server.pem" 2> "$work/cert.log"
python3 "$repo/tests/websocket_server.py" "$work/port0" & servers+=($!)
python3 "$repo/tests/websocket_server.py" "$work/port1" "$work/server.pem" "$work/server.key" & servers+=($!)
for ((i = 0; i < 50; i++)); do [[ ! -s "$work/port0" || ! -s "$work/port1" ]] || break; sleep .1; done

for arch in x86_64 i686; do
    printf '\n%s\n' "$arch"
    build() { "$arch-w64-mingw32-gcc" -O2 -Wall -o "$drive/$1.exe" "$repo/tests/native/$1.c" "${@:2}"; }
    build regsetvalue_size
    build test_wininet_samesite_cookie
    build throw_cpp_error
    build service_admin
    build wininet_websocket -lwininet
    build large_image
    "$arch-w64-mingw32-gcc" -O2 -shared -Wl,--file-alignment,512 -o "$drive/large.dll" "$repo/tests/native/large_image_dll.c"

    run 'C:\regsetvalue_size.exe'
    run 'C:\test_wininet_samesite_cookie.exe'
    run 'C:\throw_cpp_error.exe'
    run 'C:\service_admin.exe'
    for secure in 0 1; do
        for async in 0 1; do run 'C:\wininet_websocket.exe' "$(< "$work/port$secure")" "$secure" "$async"; done
    done
    # the second process starts while the first one still has the library, with its own copy of a changed page
    run 'C:\large_image.exe' 'C:\large.dll' 3 & first=$!
    sleep 1.5
    is_shared || { echo 'FAIL: the library is not shared'; failed=1; }
    run 'C:\large_image.exe' 'C:\large.dll'
    wait "$first" || failed=1
    if [[ $arch = x86_64 ]]; then  # 64-bit only
        build ndr_supplement -lrpcrt4
        build msi_file_path -lmsi
        run 'C:\ndr_supplement.exe'
        run 'C:\msi_file_path.exe'
    fi
done

printf '\nZIP archives\n'
for bits in system32 syswow64; do
    mkdir -- "$drive/$bits"
    python3 "$repo/tests/zip_folder.py" make "$drive/$bits"
    cp -- "$repo/tests/zip_folder.vbs" "$drive/"
    run "C:\\windows\\$bits\\cscript.exe" //nologo 'C:\zip_folder.vbs' "C:\\$bits" > "$work/zip.txt"
    python3 "$repo/tests/zip_folder.py" check "$drive/$bits" "$work/zip.txt" || failed=1
done

((failed == 0)) || { echo 'Some checks failed.' >&2; exit 1; }
