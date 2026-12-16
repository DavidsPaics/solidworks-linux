# shellcheck shell=bash
# Helpers for scripted SOLIDWORKS UI tests. Source this file.
# Coordinates are relative to the SOLIDWORKS main window (X11 pixels).
# Needs the virtual pointer (tests/vpointer.py) running and SWL_VP_FIFO set.
# Set SWUI_WINDOW to a window ID from xwin.sh list when testing one of several instances.

SWUI_SHOTS="${SWUI_SHOTS:-/tmp/swui}"
mkdir -p "$SWUI_SHOTS"
_here="$(dirname "${BASH_SOURCE[0]}")"

_swui_window_id() {
    local id
    if [[ "$1" =~ ^0*([0-9]{1,10})$ ]]; then
        id=$((10#${BASH_REMATCH[1]}))
    elif [[ "$1" =~ ^0[xX]0*([[:xdigit:]]{1,8})$ ]]; then
        id=$((16#${BASH_REMATCH[1]}))
    else
        return 2
    fi
    ((id > 0 && id <= 0xffffffff)) || return 2
    printf '%u\n' "$id"
}

_swui_main_from_list() {
    local target="${SWUI_WINDOW:-}"
    if [[ -n "$target" ]]; then target=$(_swui_window_id "$target") || return 2; fi
    awk -v target="$target" '
        target != "" { if ($1 == target) window = $1; next }
        /SOLIDWORKS Design/ {
            split($2, size, "x")
            area = size[1] * size[2]
            if (area > largest) { largest = area; window = $1 }
        }
        END { if (window == "") exit 1; print window }
    '
}

sw_main() { "$_here/xwin.sh" list | _swui_main_from_list; }
sw_title() {
    local w
    w=$(sw_main) || return 1
    xdotool getwindowname "$w" 2>/dev/null
}

# wait_title REGEX [timeout_s]   wait until the main window title matches
wait_title() {
    local re="$1" t="${2:-20}" i
    for ((i = 0; i < t * 10; i++)); do sw_title | grep -qE "$re" && return 0; sleep 0.1; done
    echo "wait_title timeout: /$re/ (title: $(sw_title))" >&2; return 1
}

# wait_win REGEX [timeout_s] -> prints window id of a (non-main) window whose name matches
wait_win() {
    local re="$1" t="${2:-20}" i w windows main
    for ((i = 0; i < t * 10; i++)); do
        windows=$("$_here/xwin.sh" list) || return 1
        main=$(_swui_main_from_list <<< "$windows") || main=
        w=$(SWUI_TITLE_PATTERN="$re" awk -v main="$main" '
            BEGIN { re = ENVIRON["SWUI_TITLE_PATTERN"] }
            NF < 3 || $1 == main { next }
            { id = $1; sub(/^[^ ]+ +[^ ]+ +[^ ]+ +/, "") }
            $0 ~ re { print id; exit }
        ' <<< "$windows")
        [[ -n "$w" ]] && { echo "$w"; return 0; }
        sleep 0.1
    done
    echo "wait_win timeout: /$re/" >&2; return 1
}

# wait_gone WINDOW_ID [timeout_s]   wait until a window is closed or hidden
wait_gone() {
    local id t="${2:-20}" i visible
    id=$(_swui_window_id "$1") || return 2
    for ((i = 0; i < t * 10; i++)); do
        if ! visible=$(xdotool search --onlyvisible --name '.*' 2>/dev/null); then
            # With no visible windows, xdotool exits 1, just as on connection failure.
            xdotool getdisplaygeometry >/dev/null 2>&1 || return 2
        fi
        grep -Fxq -- "$id" <<< "$visible" || return 0
        sleep 0.1
    done
    return 1
}

sw_click() {
    local w
    w=$(sw_main) || return 1
    "$_here/xwin.sh" wmove "$w" "$1" "$2" && sleep "${SWUI_HOVER:-0.4}" && win_click "$w" "$@"
}

_swui_pointer() {
    local action="$1" delay="$2" w
    shift 2
    w=$(sw_main) || return 1
    "$_here/xwin.sh" "$action" "$w" "$@" && sleep "$delay"
}

sw_move()   { _swui_pointer wmove 0.15 "$@"; }
sw_drag()   { _swui_pointer wdrag 0.25 "$@"; }
sw_dclick() { _swui_pointer wdclick 0.3 "$@"; }
win_click() { "$_here/xwin.sh" wclick "$@" && sleep 0.25; }
sw_key() {
    local w
    w=$(sw_main) || return 1
    "$_here/xwin.sh" activate "$w" && xdotool key "$@" && sleep 0.2
}
sw_type()   { xdotool type --delay "${SWUI_TYPE_DELAY:-80}" -- "$1"; }

# shot NAME [crop-geometry]  -> $SWUI_SHOTS/NAME.png (full-size) and NAME_s.png (40%)
shot() {
    local f="$SWUI_SHOTS/$1.png" w
    w=$(sw_main) || return 1
    "$_here/xwin.sh" shotid "$w" "$f" || return 1
    if [[ -n "${2:-}" ]]; then magick "$f" -crop "$2" +repage "$SWUI_SHOTS/$1_c.png" || return 1; fi
    magick "$f" -resize 40% "$SWUI_SHOTS/$1_s.png"
}

# Ribbon / layout positions (X11 px, 168 dpi, maximized 3840 wide window)
SW_TREE_FRONT_PLANE="170 574"
SW_TAB_FEATURES="52 228"
SW_TAB_SKETCH="146 228"
SW_BTN_SKETCH="38 100"
SW_BTN_SMARTDIM="120 100"
SW_BTN_RECT="196 138"
SW_ORIGIN_FRONT="1954 1120"
