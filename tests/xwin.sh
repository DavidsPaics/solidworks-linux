#!/usr/bin/env bash
# Helpers for scripted UI testing of SOLIDWORKS under X11/XWayland.
#   tests/xwin.sh list                     list visible top-level windows of Wine processes
#   tests/xwin.sh shot <title-regex> <out.png>   capture one window (first match)
#   tests/xwin.sh shotid <window-id> <out.png>
#   tests/xwin.sh click <title-regex> <x> <y>   click at window-relative coordinates
#   tests/xwin.sh key <title-regex> <keys...>   send keys (xdotool syntax) to the window
#   tests/xwin.sh activate <window-id>         wait for the window manager to activate the window
#   tests/xwin.sh wclick <window-id> <x> <y> [btn]  click via the virtual pointer (tests/vpointer.py)
#   tests/xwin.sh wdclick <window-id> <x> <y>       double-click via the virtual pointer
#   tests/xwin.sh wmove <window-id> <x> <y>         move the virtual pointer
#   tests/xwin.sh wdrag <window-id> <x1> <y1> <x2> <y2> [btn]
# The virtual pointer FIFO is $SWL_VP_FIFO.
set -euo pipefail
cmd="${1:-list}"; shift || true

wine_windows() {
    local w pid
    for w in $(xdotool search --onlyvisible --name '.*' 2>/dev/null); do
        pid=$(xdotool getwindowpid "$w" 2>/dev/null || true)
        [[ "$pid" =~ ^[0-9]+$ ]] || continue
        if tr '\0' ' ' 2>/dev/null < "/proc/$pid/cmdline" | grep -qiE '\.exe|wine'; then echo "$w"; fi
    done
}

find_win() {
    local re="$1" w
    for w in $(wine_windows); do
        if xdotool getwindowname "$w" 2>/dev/null | grep -qE "$re"; then echo "$w"; return; fi
    done
    return 1
}

activate_window() {
    local target active
    if [[ ! "$1" =~ ^([0-9]+|0[xX][[:xdigit:]]+)$ ]] || ! printf -v target '%u' "$1" 2>/dev/null; then
        echo "activate requires a numeric window ID" >&2
        return 2
    fi
    if ! active=$(timeout 3s xdotool windowactivate --sync "$target" getactivewindow) || [[ "$active" != "$target" ]]; then
        echo "window manager did not activate window $1" >&2
        return 1
    fi
}

window_geometry() {
    local geometry key value
    geometry=$(xdotool getwindowgeometry --shell "$1" 2>/dev/null) || return 1
    win_x= win_y= win_width= win_height=
    while IFS='=' read -r key value; do
        case "$key" in
            X) win_x=$value ;;
            Y) win_y=$value ;;
            WIDTH) win_width=$value ;;
            HEIGHT) win_height=$value ;;
        esac
    done <<< "$geometry"
    [[ "$win_x" =~ ^-?[0-9]+$ && "$win_y" =~ ^-?[0-9]+$ &&
        "$win_width" =~ ^[0-9]+$ && "$win_height" =~ ^[0-9]+$ ]]
}

case "$cmd" in
    list)
        for w in $(wine_windows); do
            window_geometry "$w" || continue
            title=$(xdotool getwindowname "$w" 2>/dev/null) || continue
            printf '%-10s %4dx%-4d %+d%+d  %s\n' "$w" "$win_width" "$win_height" "$win_x" "$win_y" "${title//$'\n'/ }"
        done ;;
    shot)   w=$(find_win "$1") || { echo "no window matching $1" >&2; exit 1; }; timeout 15 import -window "$w" "$2" ;;
    shotid) timeout 15 import -window "$1" "$2" ;;
    click)  w=$(find_win "$1"); xdotool mousemove --window "$w" "$2" "$3" click 1 ;;
    key)    w=$(find_win "$1"); shift; activate_window "$w"; xdotool key --window "$w" "$@" ;;
    activate) activate_window "${1:-}" ;;
    wclick|wdclick|wmove|wdrag)
        [[ -p "${SWL_VP_FIFO:-}" ]] || { echo "SWL_VP_FIFO not set / vpointer not running" >&2; exit 1; }
        w="${1:-}"; shift || true
        coordinates=2
        [[ "$cmd" != wdrag ]] || coordinates=4
        for ((i = 1; i <= coordinates; i++)); do
            [[ "${!i:-}" =~ ^-?(0|[1-9][0-9]*)$ ]] || {
                echo "$cmd requires $coordinates integer coordinates following the window ID" >&2
                exit 2
            }
        done
        window_geometry "$w" || { echo "cannot find window geometry for $w" >&2; exit 1; }
        case "$cmd" in
            wclick)  action="click $((win_x + $1)) $((win_y + $2)) ${3:-left}" ;;
            wdclick) action="dclick $((win_x + $1)) $((win_y + $2))" ;;
            wmove)   action="move $((win_x + $1)) $((win_y + $2))" ;;
            wdrag)   action="drag $((win_x + $1)) $((win_y + $2)) $((win_x + $3)) $((win_y + $4)) ${5:-left}" ;;
        esac
        # A stopped pointer process can leave its FIFO behind without a reader.
        timeout 3s bash -c 'printf "%s\n" "$2" > "$1"' bash "$SWL_VP_FIFO" "$action" || {
            echo "cannot send pointer command to $SWL_VP_FIFO; check that vpointer is running" >&2
            exit 1
        } ;;
    *) echo "unknown command $cmd" >&2; exit 2 ;;
esac
