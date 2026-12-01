# shellcheck shell=bash
# Helpers for scripted SOLIDWORKS UI tests. Source this file.
# Coordinates are relative to the SOLIDWORKS main window (X11 pixels).
# Needs the virtual pointer (tests/vpointer.py) running and SWL_VP_FIFO set.

SWUI_SHOTS="${SWUI_SHOTS:-/tmp/swui}"
mkdir -p "$SWUI_SHOTS"
_here="$(dirname "${BASH_SOURCE[0]}")"

sw_main() { "$_here/xwin.sh" list | awk '/SOLIDWORKS Design/ && $2 ~ /^3[0-9]{3}x/ {print $1; exit}'; }
sw_title() { xdotool getwindowname "$(sw_main)" 2>/dev/null; }

# wait_title REGEX [timeout_s]   wait until the main window title matches
wait_title() {
    local re="$1" t="${2:-20}" i
    for ((i = 0; i < t * 10; i++)); do sw_title | grep -qE "$re" && return 0; sleep 0.1; done
    echo "wait_title timeout: /$re/ (title: $(sw_title))" >&2; return 1
}

# wait_win REGEX [timeout_s] -> prints window id of a (non-main) window whose name matches
wait_win() {
    local re="$1" t="${2:-20}" i w
    for ((i = 0; i < t * 10; i++)); do
        w=$("$_here/xwin.sh" list | awk -v re="$re" '{n=$0; sub(/^[^ ]+ +[^ ]+ +[^ ]+ +/, "", n)} n ~ re {print $1; exit}')
        [[ -n "$w" ]] && { echo "$w"; return 0; }
        sleep 0.1
    done
    echo "wait_win timeout: /$re/" >&2; return 1
}

# wait_gone WINDOW_ID [timeout_s]
wait_gone() {
    local id="$1" t="${2:-20}" i
    for ((i = 0; i < t * 10; i++)); do xdotool getwindowname "$id" >/dev/null 2>&1 || return 0; sleep 0.1; done
    return 1
}

sw_click()  { "$_here/xwin.sh" wmove "$(sw_main)" "$1" "$2"; sleep "${SWUI_HOVER:-0.4}"; "$_here/xwin.sh" wclick "$(sw_main)" "$@"; sleep 0.25; }   # hover first, like a real mouse
sw_move()   { "$_here/xwin.sh" wmove "$(sw_main)" "$@"; sleep 0.15; }
sw_drag()   { "$_here/xwin.sh" wdrag "$(sw_main)" "$@"; sleep 0.25; }
sw_dclick() { local g; eval "$(xdotool getwindowgeometry --shell "$(sw_main)")"; echo "dclick $((X + $1)) $((Y + $2))" > "$SWL_VP_FIFO"; sleep 0.3; }
win_click() { "$_here/xwin.sh" wclick "$@"; sleep 0.25; }
sw_key()    { xdotool windowactivate --sync "$(sw_main)" >/dev/null 2>&1; xdotool key "$@"; sleep 0.2; }
sw_type()   { xdotool type --delay "${SWUI_TYPE_DELAY:-80}" "$1"; }

# shot NAME [crop-geometry]  -> $SWUI_SHOTS/NAME.png (full-size) and NAME_s.png (40%)
shot() {
    local f="$SWUI_SHOTS/$1.png"
    timeout 15 import -window "$(sw_main)" "$f" 2>/dev/null
    if [[ -n "${2:-}" ]]; then magick "$f" -crop "$2" +repage "$SWUI_SHOTS/$1_c.png"; fi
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
