#!/usr/bin/env bash
# Helpers for scripted UI testing of SOLIDWORKS under X11/XWayland.
#   tests/xwin.sh list                     list visible top-level windows of Wine processes
#   tests/xwin.sh shot <title-regex> <out.png>   capture one window (first match)
#   tests/xwin.sh shotid <window-id> <out.png>
#   tests/xwin.sh click <title-regex> <x> <y>   click at window-relative coordinates
#   tests/xwin.sh key <title-regex> <keys...>   send keys (xdotool syntax) to the window
#   tests/xwin.sh wclick <window-id> <x> <y> [btn]  click via the virtual pointer (tests/vpointer.py)
#   tests/xwin.sh wmove <window-id> <x> <y>         move the virtual pointer
#   tests/xwin.sh wdrag <window-id> <x1> <y1> <x2> <y2> [btn]
# The virtual pointer FIFO is $SWL_VP_FIFO.
set -euo pipefail
cmd="${1:-list}"; shift || true

wine_windows() {
    local w pid
    for w in $(xdotool search --onlyvisible --name '.*' 2>/dev/null); do
        pid=$(xdotool getwindowpid "$w" 2>/dev/null || true)
        [[ -n "$pid" ]] || continue
        if tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null | grep -qiE '\.exe|wine'; then echo "$w"; fi
    done
}

find_win() {
    local re="$1" w
    for w in $(wine_windows); do
        if xdotool getwindowname "$w" 2>/dev/null | grep -qE "$re"; then echo "$w"; return; fi
    done
    return 1
}

case "$cmd" in
    list)
        for w in $(wine_windows); do
            eval "$(xdotool getwindowgeometry --shell "$w")"
            printf '%-10s %4dx%-4d +%d+%d  %s\n' "$w" "$WIDTH" "$HEIGHT" "$X" "$Y" "$(xdotool getwindowname "$w")"
        done ;;
    shot)   w=$(find_win "$1") || { echo "no window matching $1" >&2; exit 1; }; timeout 15 import -window "$w" "$2" ;;
    shotid) timeout 15 import -window "$1" "$2" ;;
    click)  w=$(find_win "$1"); xdotool mousemove --window "$w" "$2" "$3" click 1 ;;
    key)    w=$(find_win "$1"); shift; xdotool windowactivate --sync "$w" key --window "$w" "$@" ;;
    wclick|wmove|wdrag)
        [[ -p "${SWL_VP_FIFO:-}" ]] || { echo "SWL_VP_FIFO not set / vpointer not running" >&2; exit 1; }
        w="$1"; shift
        eval "$(xdotool getwindowgeometry --shell "$w")"
        case "$cmd" in
            wclick) echo "click $((X + $1)) $((Y + $2)) ${3:-left}" > "$SWL_VP_FIFO" ;;
            wmove)  echo "move $((X + $1)) $((Y + $2))" > "$SWL_VP_FIFO" ;;
            wdrag)  echo "drag $((X + $1)) $((Y + $2)) $((X + $3)) $((Y + $4)) ${5:-left}" > "$SWL_VP_FIFO" ;;
        esac ;;
    *) echo "unknown command $cmd" >&2; exit 2 ;;
esac
