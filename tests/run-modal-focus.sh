#!/usr/bin/env bash
# Window manager activation with modal dialogs open (patches 0037, 0038), using
# tests/native/modalfocus.c:
#  1. disabled-owner: the WM activates a window that a modal dialog has disabled (as alt-tab or a
#     taskbar click would); the dialog must end up active with the keyboard focus.
#  2. hidden-owner: the dialog's owner is a hidden window owned by the main window (SOLIDWORKS'
#     Save As / Open); WM_TRANSIENT_FOR must name the main window, and the dialog must stay above it
#     when the WM activates the main window.
#  3. minimize-owned (patch 0039): a window without a minimize box owned by the main window (like
#     SOLIDWORKS' Measure window) must come back when the WM minimizes it on its own, hide with its
#     minimized owner and come back when the owner is restored.
#  4. hide-show (patch 0040): an owned window hidden and shown again at once must keep
#     _NET_WM_STATE_SKIP_TASKBAR (KWin removes _NET_WM_STATE when it withdraws a window).
# Needs an X11 window manager that honours _NET_ACTIVE_WINDOW requests (KWin does), xdotool and
# xprop. Runs in the SOLIDWORKS prefix through bin/sw-wine (or $WINE); windows appear briefly.
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
for tool in xdotool xprop; do
    command -v "$tool" >/dev/null || { echo "$tool is required" >&2; exit 1; }
done
exe=$repo/tests/native/modalfocus.exe
[[ -x $exe && $exe -nt $repo/tests/native/modalfocus.c ]] ||
    x86_64-w64-mingw32-gcc -O2 -o "$exe" "$repo/tests/native/modalfocus.c" -luser32
read -r -a wine <<< "${WINE:-$repo/bin/sw-wine wine}"
out=$(mktemp)
trap 'rm -f "$out"' EXIT
find_window() { xdotool search --name "^$1\$" 2>/dev/null | head -1; }
start() {
    : > "$out"
    "${wine[@]}" "$exe" "$@" > "$out" 2>/dev/null &
    pid=$!
    for _ in $(seq 150); do grep -q ready "$out" && break; sleep 0.1; done
    sleep 1
}
failures=0

echo "== disabled-owner"
start
xdotool windowactivate --sync "$(find_window swl-modal-other)" 2>/dev/null || true
sleep 1.5
xdotool windowactivate "$(find_window swl-modal-owner)" 2>/dev/null || true
status=0
wait "$pid" || status=$?
cat "$out"
((status == 0)) || failures=$((failures + 1))

echo "== hidden-owner"
start hidden-owner
main=$(find_window swl-modal-owner)
dialog=$(find_window swl-modal-dialog)
transient=$(xprop -id "$dialog" WM_TRANSIENT_FOR | grep -o '0x[0-9a-f]*' || true)
if [[ -n $transient && $((transient)) == "$main" ]]; then
    echo "ok: WM_TRANSIENT_FOR is the visible main window"
else
    echo "FAIL: WM_TRANSIENT_FOR is ${transient:-unset}, main window is $(printf 0x%x "$main")"
    failures=$((failures + 1))
fi
xdotool windowactivate "$(find_window swl-modal-other)" 2>/dev/null || true
sleep 1
xdotool windowactivate "$main" 2>/dev/null || true
sleep 1.5
stacking=$(xprop -root _NET_CLIENT_LIST_STACKING | grep -o '0x[0-9a-f]*' | while read -r w; do echo $((w)); done)
main_pos=$(grep -nx "$main" <<< "$stacking" | cut -d: -f1)
dialog_pos=$(grep -nx "$dialog" <<< "$stacking" | cut -d: -f1)
if [[ -n $main_pos && -n $dialog_pos ]] && ((dialog_pos > main_pos)); then
    echo "ok: the dialog stays above the activated main window"
else
    echo "FAIL: stacking position of the dialog ${dialog_pos:-?}, main window ${main_pos:-?} (higher is on top)"
    failures=$((failures + 1))
fi
wait "$pid" || true

echo "== minimize-owned"
wm_state() { xprop -id "$1" WM_STATE 2>/dev/null | sed -n 's/.*window state: //p'; }
skips_taskbar() { xprop -id "$1" _NET_WM_STATE 2>/dev/null | grep -q _NET_WM_STATE_SKIP_TASKBAR; }
check() { # description, condition
    if eval "$2"; then echo "ok: $1"
    else
        echo "FAIL: $1 (owned window: WM_STATE $(wm_state "$tool"), $(xprop -id "$tool" _NET_WM_STATE 2>/dev/null))"
        failures=$((failures + 1))
    fi
}
start minimize-owned
main=$(find_window swl-modal-owner)
tool=$(find_window swl-owned-tool)
for n in 1 2; do
    xdotool windowminimize "$tool" 2>/dev/null || true
    sleep 2
    check "the owned window comes back after the WM minimized it ($n)" '[[ $(wm_state "$tool") == Normal ]] && skips_taskbar "$tool"'
done
xdotool windowminimize "$main" 2>/dev/null || true
sleep 2
check "the owned window hides with its minimized owner" '[[ $(wm_state "$tool") != Normal ]]'
xdotool windowactivate "$main" 2>/dev/null || true
sleep 2
check "the owned window is shown again with its owner" '[[ $(wm_state "$tool") == Normal ]]'
wait "$pid" || true
cat "$out"

echo "== hide-show"
start hide-show
tool=$(find_window swl-owned-tool)
for n in 1 2; do
    for _ in $(seq 60); do grep -q "cycle $n" "$out" && break; sleep 0.1; done
    sleep 1
    check "the owned window keeps skip-taskbar after hide and show ($n)" '[[ $(wm_state "$tool") == Normal ]] && skips_taskbar "$tool"'
done
wait "$pid" || true

echo "$failures failures"
exit $((failures != 0))
