#!/usr/bin/env bash
# Exercise focus handoffs, WinINet dialogs and drag and drop on a private X display.
set -euo pipefail
umask 077

repo=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
wine_dir=$(realpath -- "$wine_dir")
for tool in xvfb-run Xvfb xauth openbox xdotool xprop cc {x86_64,i686}-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing X11 smoke test dependency: $tool" >&2; exit 1; }
done
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/swl-x11-ui.XXXXXXXX")
export WINEPREFIX="$work/prefix"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 -- "$XDG_RUNTIME_DIR"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
export WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'
cleanup() {
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
cc -O2 -Wall -Wextra -o "$work/set-active" "$repo/tests/native/set_x11_active_window.c" -lX11
cc -O2 -Wall -Wextra -o "$work/xdnd-drop" "$repo/tests/native/xdnd_drop.c" -lX11
cc -O2 -Wall -Wextra -o "$work/x11-window" "$repo/tests/native/x11_window.c" -lX11
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o "$work/focus.exe" \
    "$repo/tests/native/test_wm_take_focus.c" -luser32
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o "$work/late-frame.exe" \
    "$repo/tests/native/test_late_frame.c" -luser32
mkdir -- "$work/documents"
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o "$work/documents/SLDWORKS.exe" \
    "$repo/tests/native/mdi_documents.c" -luser32 -lgdi32
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -municode -mconsole -o "$work/document-windows.exe" \
    "$repo/scripts/document-windows.c" -luser32 -lgdi32 -lshell32
for arch in x86_64 i686; do
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/auth-$arch.exe" \
        "$repo/tests/native/test_wininet_auth_dialog.c" -lwininet -lws2_32 -luser32
    "$arch-w64-mingw32-gcc" -O2 -Wall -Wextra -o "$work/drop-$arch.exe" \
        "$repo/tests/native/test_drop_dialog.c" -lole32 -luuid -luser32 -lshell32
done

timeout --kill-after=5s 120s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -s -- \
    "$wine_dir/bin/wine" "$work" <<'PROBE'
set -euo pipefail
wine=$1
work=$2
openbox >"$work/openbox.log" 2>&1 &
wm=$!
trap 'kill "$wm" 2>/dev/null || true' EXIT
for ((i = 0; i < 50; i++)); do
    if xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id #'; then break; fi
    kill -0 "$wm" 2>/dev/null || { cat "$work/openbox.log" >&2; exit 1; }
    sleep .1
done
if ((i == 50)); then echo 'Openbox did not become ready' >&2; exit 1; fi

"$wine" "$work/focus.exe" >"$work/focus-keys.log" 2>"$work/wine.log" &
focus=$!
window() {
    timeout 15s xdotool search --sync --onlyvisible --name "^SWL focus $1$"
}
owner=$(window owner)
popup=$(window popup)
borderless=$(window borderless)
passive=$(window passive)
uncaptioned=$(window uncaptioned)

key_count=0
check_focus() {
    local expected=$1 expected_name=$2 label=$3 received i
    for ((i = 0; i < 30; i++)); do
        if [[ $(xdotool getwindowfocus 2>/dev/null || true) == "$expected" ]]; then break; fi
        sleep .1
    done
    if ((i == 30)); then
        echo "$label: expected X focus on $expected" >&2
        return 1
    fi

    xdotool key F9
    key_count=$((key_count + 1))
    for ((i = 0; i < 30; i++)); do
        received=$(sed -n "${key_count}p" "$work/focus-keys.log")
        if [[ -n "$received" ]]; then break; fi
        sleep .1
    done
    if [[ ${received%$'\r'} != "SWL focus $expected_name" ]]; then
        echo "$label: expected a keypress in the Win32 foreground window $expected_name" >&2
        return 1
    fi
    echo "$label: pass"
}

expect_focus() {
    local id=$1 expected=$2
    xdotool windowactivate "$id"
    if [[ "$id" != "$expected" ]]; then sleep .4; fi
    check_focus "$expected" "$3" "$4"
}

expect_focus "$owner" "$owner" owner 'Captioned application accepts focus'
expect_focus "$popup" "$owner" owner 'Owned popup preserves focus'
xdotool key F8
check_focus "$popup" popup 'The application can explicitly activate its popup'
expect_focus "$borderless" "$borderless" borderless 'Borderless application accepts focus'
expect_focus "$passive" "$borderless" borderless 'No-activate application preserves focus'
expect_focus "$uncaptioned" "$uncaptioned" uncaptioned 'Main window with its own title bar accepts focus'
expect_focus "$owner" "$owner" owner 'Focus returns to the captioned application'

"$work/set-active" "$popup"
sleep .4
check_focus "$owner" owner 'An X11 active-window update for a popup preserves focus'
"$work/set-active" "$owner"

# Another program comes to the front; what gets the focus when the user comes back?
"$work/x11-window" 'SWL focus other program' &
other_program=$!
other=$(window 'other program')
leave() {
    xdotool windowactivate "$other"
    for ((i = 0; i < 30; i++)); do
        if [[ $(xdotool getwindowfocus 2>/dev/null || true) == "$other" ]]; then sleep .3; return; fi
        sleep .1
    done
    echo 'The other program did not get the X focus' >&2
    return 1
}
leave
expect_focus "$owner" "$owner" owner 'Coming back activates the main window if it was used last'
xdotool key F8
check_focus "$popup" popup 'The application activates its popup again'
leave
expect_focus "$owner" "$popup" popup 'Coming back from another program activates the last popup'
expect_focus "$owner" "$owner" owner 'Within the application, the main window can get the focus'
leave
expect_focus "$owner" "$popup" popup 'The popup is remembered when Alt+Tab went to its main window first'
leave
eval "$(xdotool getwindowgeometry --shell "$owner")"
xdotool mousemove $((X + 250)) $((Y + 100)) click 1
check_focus "$owner" owner 'A click on the main window activates the main window'
leave
expect_focus "$owner" "$owner" owner 'After that click the popup is forgotten'
kill "$other_program"
wait "$other_program" || true

kill "$focus"
wait "$focus" || true

"$wine" "$work/late-frame.exe" 5 &
target=$!
late=$(timeout 15s xdotool search --sync --onlyvisible --name '^SWL late frame$')
decorations=$(xprop -id "$late" _MOTIF_WM_HINTS | cut -d, -f3)
if (( decorations == 0 )); then
    echo 'A window that became resizable late has no title bar' >&2
    exit 1
fi
echo 'A window that became resizable late keeps its title bar: pass'
wait "$target"

printf '\nOne entry for each document\n'
"$wine" "$work/documents/SLDWORKS.exe" 40 >"$work/documents.log" 2>>"$work/wine.log" &
target=$!
"$wine" "$work/document-windows.exe" >>"$work/wine.log" 2>&1 &
helper=$!
entry() { timeout 10s xdotool search --sync --onlyvisible --name "^$1 - SOLIDWORKS\$"; }
frame() { timeout 10s xdotool search --sync --onlyvisible --name "stand-in - \[$1\]\$"; }
gone() {
    for ((i = 0; i < 50; i++)); do
        xdotool search --onlyvisible --name "^$1 - SOLIDWORKS\$" >/dev/null 2>&1 || return 0
        sleep .1
    done
    echo "$1 still has an entry" >&2
    return 1
}
main=$(frame '.*')
first=$(entry Part1)
second=$(entry Part2)
gone Part3
xprop -id "$first" WM_CLASS | grep -qi '"sldworks.exe"' || { echo 'The entries do not belong to SOLIDWORKS' >&2; exit 1; }
[[ "$(xdotool getactivewindow)" == "$main" ]] || { echo 'A new entry took the focus' >&2; exit 1; }
echo 'The other documents have entries: pass'
xdotool windowactivate "$first"
[[ "$(frame Part1)" == "$main" ]]
gone Part1
entry Part3 >/dev/null
for ((i = 0; i < 50; i++)); do [[ "$(xdotool getactivewindow)" != "$main" ]] || break; sleep .1; done
((i < 50)) || { echo 'The main window did not come to the front' >&2; exit 1; }
echo 'Selecting an entry shows its document: pass'
xdotool key m
box=$(timeout 10s xdotool search --sync --onlyvisible --name '^Stand-in box$')
xdotool windowactivate "$second"
gone Part2
[[ "$(frame Part1)" == "$main" && "$(xdotool getactivewindow)" == "$box" ]] ||
    { echo 'The document changed while a box was open' >&2; exit 1; }
xdotool key m
second=$(entry Part2)
sleep .5
[[ "$(frame Part1)" == "$main" && "$(xdotool getactivewindow)" == "$main" ]] ||
    { echo 'The document changed when the box was closed' >&2; exit 1; }
echo 'A document stays while a box is open: pass'
xdotool key q
question=$(timeout 10s xdotool search --sync --onlyvisible --name '^Stand-in question$')
sleep 1.5
xdotool windowactivate "$second"
gone Part2
[[ "$(frame Part1)" == "$main" && "$(xdotool getactivewindow)" == "$question" ]] ||
    { echo 'The document changed while a question was open' >&2; exit 1; }
xdotool windowactivate "$main"
sleep .3
xdotool key q
second=$(entry Part2)
echo 'A document stays while a question is open: pass'
xdotool windowminimize "$main"
gone Part2
gone Part3
xdotool windowactivate "$main"
[[ "$(frame '.*')" == "$main" && "$(frame Part1)" == "$main" ]] ||
    { echo 'Minimizing changed the document' >&2; exit 1; }
second=$(entry Part2)
echo 'Minimizing keeps the document: pass'
xdotool windowquit "$second"
gone Part2
grep -q '^close: Part2' "$work/documents.log" || { echo 'The document was not asked to close' >&2; exit 1; }
echo 'Closing an entry closes its document: pass'
xdotool windowquit "$main"
wait "$target"
for ((i = 0; i < 50; i++)); do kill -0 "$helper" 2>/dev/null || break; sleep .1; done
((i < 50)) || { echo 'The entries outlive the program' >&2; exit 1; }
echo 'The entries end with the program: pass'

for arch in x86_64 i686; do
    printf '\nWinINet dialogs (%s)\n' "$arch"
    timeout --kill-after=2s 25s "$wine" "$work/auth-$arch.exe"

    printf '\nWindow opened during a drop (%s)\n' "$arch"
    timeout --kill-after=2s 20s "$wine" "$work/drop-$arch.exe" &
    target=$!
    timeout 15s xdotool search --sync --onlyvisible --name '^SWL drop target$' >/dev/null
    timeout --kill-after=2s 15s "$work/xdnd-drop" file:///etc/hostname
    wait "$target"
done
PROBE
