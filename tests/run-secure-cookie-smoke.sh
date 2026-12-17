#!/usr/bin/env bash
# Check WinINet cookie handling against private HTTP and trusted TLS fixtures.
set -euo pipefail
umask 077
ulimit -c 0

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in unshare ip openssl python3 {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing secure cookie test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-secure-cookie.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH
export WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/cookies-$arch.exe" \
        "$repo/tests/native/test_wininet_secure_cookie.c" -lwininet -lcrypt32
done

cat > "$work/extensions" <<'EXTENSIONS'
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=IP:127.0.0.1,IP:127.0.0.2
EXTENSIONS
if ! {
    openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj '/CN=SWL Cookie Test CA' \
        -addext 'basicConstraints=critical,CA:TRUE' -addext 'keyUsage=critical,keyCertSign,cRLSign' \
        -keyout "$work/root.key" -out "$work/root.pem" &&
    openssl req -new -newkey rsa:2048 -nodes -subj '/CN=SWL Cookie Test Server' \
        -keyout "$work/server.key" -out "$work/server.csr" &&
    openssl x509 -req -in "$work/server.csr" -CA "$work/root.pem" -CAkey "$work/root.key" \
        -set_serial 1 -days 1 -extfile "$work/extensions" -out "$work/server.pem" &&
    openssl x509 -in "$work/root.pem" -outform DER -out "$work/root.der"
} > "$work/cert.log" 2>&1; then
    tail -10 "$work/cert.log" >&2
    exit 1
fi

# The test root is imported only into the disposable Wine prefix.
timeout --kill-after=5s 90s unshare --user --map-root-user --net bash -s -- \
    "$repo" "$wine_dir" "$work" <<'PROBE'
set -euo pipefail
repo=$1 wine_dir=$2 work=$3
export WINEPREFIX="$work/prefix" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/no-system-bus"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -p -m 700 -- "$XDG_RUNTIME_DIR" "$WINEPREFIX/drive_c"
install -m 600 -- "$work/root.der" "$WINEPREFIX/drive_c/swl-test-root.der"
ip link set lo up
python3 "$repo/tests/wininet_cookie_fixture.py" "$work" > "$work/server.log" 2>&1 &
server=$!
cleanup() {
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    kill "$server" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 143' TERM
for ((i = 0; i < 50; i++)); do
    [[ ! -s "$work/ports" ]] || break
    kill -0 "$server" 2>/dev/null || break
    sleep .1
done
if [[ ! -s "$work/ports" ]]; then
    echo "The loopback cookie fixtures did not start." >&2
    tail -10 "$work/server.log" >&2
    exit 1
fi
read -r http https proxy < "$work/ports"
for arch in x86_64 i686; do
    printf '\n%s cookie checks\n' "$arch"
    timeout --kill-after=3s 30s "$wine_dir/bin/wine" "$work/cookies-$arch.exe" "$http" "$https" "$proxy"
done
PROBE
