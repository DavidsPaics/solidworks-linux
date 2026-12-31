#!/usr/bin/env bash
# Run native GUI regressions with a disposable prefix and a private display.
set -euo pipefail
ulimit -c 0

usage() {
    echo "Usage: $0 [--x11|--xwayland|--caption|--gl]"
    echo "Set SWL_WINE_DIR to the patched Wine installation and TMPDIR for scratch space."
}

mode=${1:---x11}
case "$mode" in
    --x11) tools=(xvfb-run Xvfb xauth) ;;
    --xwayland|--gl) tools=(weston Xwayland) ;;
    --caption) tools=(xvfb-run Xvfb xauth openbox xprop) ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || { usage >&2; exit 2; }

for tool in "${tools[@]}" cc x86_64-w64-mingw32-gcc timeout; do
    command -v "$tool" >/dev/null || { echo "Missing required command: $tool" >&2; exit 1; }
done

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
wine_dir=${SWL_WINE_DIR:-${SWL_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/solidworks-linux}/wine-install}
[[ -x "$wine_dir/bin/wine" && -x "$wine_dir/bin/wineserver" ]] ||
    { echo "Patched Wine not found at $wine_dir. Set SWL_WINE_DIR or run scripts/02-build-wine.sh." >&2; exit 1; }
wine_dir=$(cd -- "$wine_dir" && pwd -P)
wine=$wine_dir/bin/wine
# Three tests need Gecko, which shows HTML pages in Wine. The installers come from the system or from an
# earlier download; the private prefix gets links to them.
gecko=()
for dir in /usr/share/wine/gecko "${XDG_CACHE_HOME:-$HOME/.cache}/wine"; do
    if compgen -G "$dir/wine-gecko-*-x86_64.msi" >/dev/null; then gecko=("$dir"/wine-gecko-*.msi); break; fi
done
work=$(mktemp -d "${TMPDIR:-/tmp}/swl-gui.XXXXXXXX")
work=$(cd -- "$work" && pwd -P)
export WINEPREFIX="$work/prefix"
weston_pid=
cleanup() {
    if [[ -n "$weston_pid" ]]; then
        kill "$weston_pid" 2>/dev/null || true
        wait "$weston_pid" 2>/dev/null || true
    fi
    if [[ -d "$WINEPREFIX" ]]; then
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k >/dev/null 2>&1 || true
        timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

export HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data"
export XDG_CACHE_HOME="$work/cache" XDG_STATE_HOME="$work/state" XDG_RUNTIME_DIR="$work/runtime"
export TMPDIR="$work/tmp"
mkdir -m 700 -- "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" \
    "$XDG_RUNTIME_DIR" "$TMPDIR"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY DBUS_SESSION_BUS_ADDRESS
unset WINE WINESERVER WINELOADER WINEDLLPATH WINEFSYNC WINEESYNC
unset WINE_GL_VENDOR WINE_GL_RENDERER WINE_GL_VERSION
export WINEARCH=win64 WINEDEBUG=${WINEDEBUG:--all}
export WINEDLLOVERRIDES='mscoree,mshtml=d;winemenubuilder.exe=d'

cd -- "$work"
if [[ "$mode" == --caption ]]; then
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_caption_drag.exe \
        "$repo/tests/native/test_caption_drag.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_frame_position.exe \
        "$repo/tests/native/test_frame_position.c" -luser32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_maximize.exe \
        "$repo/tests/native/test_maximize.c" -luser32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_fullscreen_clip.exe \
        "$repo/tests/native/test_fullscreen_clip.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_maximized_topmost.exe \
        "$repo/tests/native/test_maximized_topmost.c" -luser32 -lgdi32
    cc -O2 -Wall -o x11-pointer-grabbed "$repo/tests/native/x11_pointer_grabbed.c" -lX11
    timeout --kill-after=5s 180s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -c '
        set -euo pipefail
        openbox > openbox.log 2>&1 &
        wm=$!
        trap '\''kill "$wm" 2>/dev/null || true; wait "$wm" 2>/dev/null || true'\'' EXIT
        ready=
        for ((i = 0; i < 50; i++)); do
            if [[ $(xprop -root _NET_SUPPORTING_WM_CHECK) == *"window id #"* ]]; then
                ready=1
                break
            fi
            kill -0 "$wm" 2>/dev/null || break
            sleep 0.1
        done
        if [[ -z "$ready" ]]; then
            cat openbox.log >&2
            echo "Openbox did not start on the private display." >&2
            exit 1
        fi
        "$1" wineboot -u
        for scenario in drag click jitter double escape veto cancel cancel-move; do
            timeout --kill-after=3s 15s "$1" ./test_caption_drag.exe "$scenario"
        done
        timeout --kill-after=3s 60s "$1" ./test_frame_position.exe
        timeout --kill-after=3s 60s "$1" ./test_maximize.exe
        timeout --kill-after=3s 30s "$1" ./test_maximized_topmost.exe
        for window in maximized fullscreen; do
            timeout --kill-after=3s 20s "$1" ./test_fullscreen_clip.exe "$window" > clip.log 2>&1 &
            for ((i = 0; i < 150; i++)); do grep -q ready clip.log && break; sleep 0.1; done
            grabbed=no
            ./x11-pointer-grabbed || grabbed=yes
            echo "$window window: pointer grabbed: $grabbed"
            [[ "$window $grabbed" == "maximized no" || "$window $grabbed" == "fullscreen yes" ]] ||
                { echo "FAIL pointer of the $window window" >&2; cat clip.log >&2; exit 1; }
            wait $!
        done
    ' bash "$wine"
elif [[ "$mode" == --x11 ]]; then
    x86_64-w64-mingw32-gcc -O2 -o winrecover.exe "$repo/tests/native/winrecover.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -o test_winrecover.exe "$repo/tests/native/test_winrecover.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o cliphold.exe "$repo/tests/native/cliphold.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_input_attachment.exe \
        "$repo/tests/native/test_input_attachment.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_pending_input.exe \
        "$repo/tests/native/test_pending_input.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_button_capture.exe \
        "$repo/tests/native/test_button_capture.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_nurbs_curves.exe \
        "$repo/tests/native/test_nurbs_curves.c" -lopengl32 -lglu32 -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_live_menu.exe \
        "$repo/tests/native/test_live_menu.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_netdfsenum.exe \
        "$repo/tests/native/test_netdfsenum.c" -lnetapi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o rledibits.exe "$repo/tests/native/rledibits.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o glmemdc.exe "$repo/tests/native/glmemdc.c" -lopengl32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o toolbarsize.exe "$repo/tests/native/toolbarsize.c" -lcomctl32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o toolbarerase.exe "$repo/tests/native/toolbarerase.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o deferbits.exe "$repo/tests/native/deferbits.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o docopen.exe "$repo/tests/native/docopen.c" -lole32 -loleaut32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o sharedname.exe "$repo/tests/native/sharedname.c" -lole32 -loleaut32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o unlinkedwin.exe "$repo/tests/native/unlinkedwin.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o bgfocus.exe "$repo/tests/native/bgfocus.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o typelibcache.exe "$repo/tests/native/typelibcache.c" -loleaut32 -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o nodirection.exe "$repo/tests/native/nodirection.c" -loleaut32 -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o comstale.exe "$repo/tests/native/comstale.c" -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o siblingshow.exe "$repo/tests/native/siblingshow.c" -lcomctl32 -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -D_WIN32_WINNT=0x0601 -o taskdlg.exe "$repo/tests/native/taskdlg.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o ownerthread.exe "$repo/tests/native/ownerthread.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o glbusy.exe "$repo/tests/native/glbusy.c" -lopengl32 -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o msvcenc.exe "$repo/tests/native/msvcenc.c" -lmsvfw32 -lavifil32 -lole32
    x86_64-w64-mingw32-gcc -O2 -Wall -o gldib16.exe "$repo/tests/native/gldib16.c" -lopengl32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o inputux.exe "$repo/tests/native/inputux.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o savename.exe "$repo/tests/native/savename.c" -lole32 -luuid -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o savebar.exe "$repo/tests/native/savebar.c" -lole32 -luuid -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o dlghost.exe "$repo/tests/native/dlghost.c" -lole32 -luuid -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o overwrite.exe "$repo/tests/native/overwrite.c" -lole32 -luuid -luser32 -lcomdlg32
    x86_64-w64-mingw32-gcc -O2 -Wall -o dlgtexts.exe "$repo/tests/native/dlgtexts.c" -lole32 -luuid -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o grayconv.exe "$repo/tests/native/grayconv.c" -lole32 -luuid -lwindowscodecs
    x86_64-w64-mingw32-gcc -O2 -Wall -o glformat.exe "$repo/tests/native/glformat.c" -lopengl32 -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o poolcancel.exe "$repo/tests/native/poolcancel.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o wintree.exe "$repo/tests/native/wintree.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o winhooks.exe "$repo/tests/native/winhooks.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o netlist.exe "$repo/tests/native/netlist.c" -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o wmithread.exe "$repo/tests/native/wmithread.c" -lole32 -loleaut32 -lwbemuuid -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o zorderdead.exe "$repo/tests/native/zorderdead.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o httpqueue.exe "$repo/tests/native/httpqueue.c" -lhttpapi
    x86_64-w64-mingw32-gcc -O2 -Wall -o xmltyped.exe "$repo/tests/native/xmltyped.c" -lole32 -loleaut32 -luuid
    cp "$repo/tests/native/createobject.vbs" .
    x86_64-w64-mingw32-gcc -O2 -Wall -o showbehind.exe "$repo/tests/native/showbehind.c" -luser32
    cc -O2 -Wall -o x11-compositor "$repo/tests/native/x11_compositor.c" -lX11 -lXcomposite
    x86_64-w64-mingw32-gcc -O2 -Wall -o comdetach.exe "$repo/tests/native/comdetach.c" -lole32 -luuid -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o textwidth.exe "$repo/tests/native/textwidth.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o shapemask.exe "$repo/tests/native/shapemask.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o wizdefault.exe "$repo/tests/native/wizdefault.c" -lcomctl32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o codeccache.exe "$repo/tests/native/test_codec_cache.c" \
        -lgdiplus -lwindowscodecs -lole32 -luuid -ladvapi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o imagelist.exe "$repo/tests/native/test_imagelist_growth.c" -lcomctl32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o drawtext.exe "$repo/tests/native/test_drawtext_lines.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -municode -O2 -Wall -o childplacement.exe "$repo/tests/native/test_child_placement.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o toolbarprepaint.exe "$repo/tests/native/test_toolbar_prepaint.c" -luser32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o treebackground.exe "$repo/tests/native/test_tree_background.c" -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -municode -o topmostpopups.exe "$repo/tests/native/test_topmost_popups.c" -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o tooltipcovered.exe "$repo/tests/native/test_tooltip_covered.c" -lcomctl32 -luser32
    x86_64-w64-mingw32-gcc -O2 -Wall -o symbolranges.exe "$repo/tests/native/test_symbol_ranges.c" -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o themename.exe "$repo/tests/native/test_theme_name.c" -luxtheme
    x86_64-w64-mingw32-gcc -O2 -Wall -o transresize.exe "$repo/tests/native/test_transparent_resize.c" -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o editctrla.exe "$repo/tests/native/test_edit_ctrl_a.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o pendingpaint.exe "$repo/tests/native/test_pending_paint.c" -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o menukeys.exe "$repo/tests/native/test_menu_keys.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o menuletters.exe "$repo/tests/native/test_menu_letters.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o menumove.exe "$repo/tests/native/test_menu_move.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o menudelay.exe "$repo/tests/native/test_menu_delay.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o richmeasure.exe "$repo/tests/native/test_richedit_measure.c" -lole32 -loleaut32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o richservice.exe "$repo/tests/native/test_richedit_service.c" -lole32 -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o rootstorage.exe "$repo/tests/native/test_root_storage.c" -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o printerlist.exe "$repo/tests/native/test_printer_list.c" -lwinspool
    x86_64-w64-mingw32-gcc -O2 -Wall -o combobox.exe "$repo/tests/native/test_combo_box.c"
    x86_64-w64-mingw32-gcc -O2 -Wall -o desktopgone.exe "$repo/tests/native/test_desktop_gone.c" -lgdi32
    x86_64-w64-mingw32-gcc -O2 -Wall -o gluncover.exe "$repo/tests/native/test_gl_uncover.c" -lopengl32 -lgdi32 -luser32
    x86_64-w64-mingw32-gcc -municode -O2 -Wall -o namelookup.exe "$repo/tests/native/test_name_lookup.c"
    x86_64-w64-mingw32-gcc -municode -O2 -Wall -o localserver.exe "$repo/tests/native/test_local_server.c" -lole32 -luuid
    x86_64-w64-mingw32-gcc -O2 -Wall -o pagesetup.exe "$repo/tests/native/test_page_setup_hook.c" \
        -lcomdlg32 -lwinspool
    x86_64-w64-mingw32-gcc -O2 -Wall -o browsermsg.exe "$repo/tests/native/test_browser_messages.c" -lole32 -luser32
    if ((${#gecko[@]})); then
        export WINEDLLOVERRIDES='mscoree=d;winemenubuilder.exe=d'
        mkdir -- "$XDG_CACHE_HOME/wine"
        ln -s -- "${gecko[@]}" "$XDG_CACHE_HOME/wine/"
    else
        echo "Wine Gecko not found: skipping docopen, sharedname and browsermsg" >&2
    fi
    timeout --kill-after=5s 300s xvfb-run -a -s '-screen 0 1280x800x24 -nolisten tcp' bash -c '
        set -e
        gecko=$2
        html() {  # tests that need Gecko
            [ "$gecko" -eq 0 ] || timeout --kill-after=3s 60s "$@"
        }
        "$1" ./test_winrecover.exe
        "$1" ./cliphold.exe
        timeout --kill-after=3s 30s "$1" ./test_input_attachment.exe
        timeout --kill-after=3s 30s "$1" ./test_pending_input.exe
        timeout --kill-after=3s 30s "$1" ./test_button_capture.exe
        timeout --kill-after=3s 30s "$1" ./test_button_capture.exe v6
        timeout --kill-after=3s 60s "$1" ./test_nurbs_curves.exe
        timeout --kill-after=3s 30s "$1" ./test_live_menu.exe
        timeout --kill-after=3s 30s "$1" ./test_netdfsenum.exe
        timeout --kill-after=3s 30s "$1" ./rledibits.exe
        timeout --kill-after=3s 60s "$1" ./glmemdc.exe
        timeout --kill-after=3s 30s "$1" ./toolbarsize.exe
        timeout --kill-after=3s 30s "$1" ./toolbarerase.exe
        timeout --kill-after=3s 30s "$1" ./deferbits.exe
        html "$1" ./docopen.exe
        html "$1" ./sharedname.exe
        timeout --kill-after=3s 30s "$1" ./unlinkedwin.exe
        timeout --kill-after=3s 30s "$1" ./bgfocus.exe
        timeout --kill-after=3s 30s "$1" ./typelibcache.exe
        timeout --kill-after=3s 30s "$1" ./nodirection.exe
        timeout --kill-after=3s 60s "$1" ./comstale.exe
        timeout --kill-after=3s 60s "$1" ./siblingshow.exe
        timeout --kill-after=3s 60s "$1" ./taskdlg.exe
        timeout --kill-after=3s 60s "$1" ./ownerthread.exe
        timeout --kill-after=3s 60s "$1" ./glbusy.exe
        timeout --kill-after=3s 120s "$1" ./msvcenc.exe
        timeout --kill-after=3s 60s "$1" ./gldib16.exe
        timeout --kill-after=3s 60s "$1" ./inputux.exe
        timeout --kill-after=3s 60s "$1" ./savename.exe
        timeout --kill-after=3s 60s "$1" ./savebar.exe
        timeout --kill-after=3s 60s "$1" ./dlghost.exe
        timeout --kill-after=3s 60s "$1" ./overwrite.exe
        timeout --kill-after=3s 60s "$1" ./dlgtexts.exe
        timeout --kill-after=3s 60s "$1" ./grayconv.exe
        timeout --kill-after=3s 60s "$1" ./glformat.exe
        timeout --kill-after=3s 60s "$1" ./poolcancel.exe
        timeout --kill-after=3s 60s "$1" ./wintree.exe
        timeout --kill-after=3s 60s "$1" ./winhooks.exe
        timeout --kill-after=3s 60s "$1" ./netlist.exe
        timeout --kill-after=3s 60s "$1" ./wmithread.exe
        timeout --kill-after=3s 60s "$1" ./zorderdead.exe
        timeout --kill-after=3s 60s "$1" ./httpqueue.exe
        timeout --kill-after=3s 60s "$1" ./xmltyped.exe
        timeout --kill-after=3s 60s "$1" cscript //nologo createobject.vbs >createobject.txt
        grep PASSED createobject.txt
        timeout --kill-after=3s 60s ./x11-compositor "$1" ./showbehind.exe
        timeout --kill-after=3s 60s "$1" ./comdetach.exe
        timeout --kill-after=3s 60s "$1" ./textwidth.exe
        timeout --kill-after=3s 60s "$1" ./shapemask.exe
        timeout --kill-after=3s 60s "$1" ./wizdefault.exe
        timeout --kill-after=3s 60s "$1" ./codeccache.exe
        timeout --kill-after=3s 60s "$1" ./imagelist.exe
        timeout --kill-after=3s 60s "$1" ./drawtext.exe
        timeout --kill-after=3s 60s "$1" ./childplacement.exe
        timeout --kill-after=3s 60s "$1" ./toolbarprepaint.exe
        timeout --kill-after=3s 60s "$1" ./toolbarprepaint.exe 6
        timeout --kill-after=3s 30s "$1" ./treebackground.exe
        timeout --kill-after=3s 30s "$1" ./topmostpopups.exe
        timeout --kill-after=3s 30s "$1" ./tooltipcovered.exe
        timeout --kill-after=3s 30s "$1" ./symbolranges.exe
        timeout --kill-after=3s 30s "$1" ./themename.exe
        timeout --kill-after=3s 30s "$1" ./transresize.exe
        timeout --kill-after=3s 30s "$1" ./editctrla.exe
        timeout --kill-after=3s 30s "$1" ./pendingpaint.exe
        timeout --kill-after=3s 30s "$1" ./menukeys.exe
        timeout --kill-after=3s 30s "$1" ./menuletters.exe
        timeout --kill-after=3s 30s "$1" ./menumove.exe
        timeout --kill-after=3s 60s "$1" ./menudelay.exe
        timeout --kill-after=3s 60s "$1" ./richmeasure.exe
        timeout --kill-after=3s 60s "$1" ./richservice.exe
        timeout --kill-after=3s 60s "$1" ./rootstorage.exe
        timeout --kill-after=3s 60s "$1" ./printerlist.exe
        timeout --kill-after=3s 60s "$1" ./combobox.exe
        timeout --kill-after=3s 60s "$1" ./gluncover.exe
        timeout --kill-after=3s 60s "$1" ./namelookup.exe
        timeout --kill-after=3s 60s "$1" ./localserver.exe
        timeout --kill-after=3s 60s "$1" ./pagesetup.exe || [ $? -eq 77 ]  # 77: no printer
        html "$1" ./browsermsg.exe
        # last, because it ends the desktop process
        timeout --kill-after=3s 60s "$1" ./desktopgone.exe
    ' bash "$wine" "${#gecko[@]}"
else
    # Initialize without a display so Wine's first-run windows never reach the kiosk shell.
    if [[ "$mode" == --gl ]]; then
        renderer=gl
        fixture=("$wine" ./glinfo.exe --render)
        x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o glinfo.exe \
            "$repo/tests/native/glinfo.c" -lopengl32 -lgdi32 -luser32
        timeout --kill-after=5s 120s "$wine" reg add \
            'HKCU\Software\Wine\X11 Driver' /v UseEGL /t REG_SZ /d N /f
    else
        renderer=pixman
        x86_64-w64-mingw32-gcc -O2 -o test_xwayland_screen.exe \
            "$repo/tests/native/test_xwayland_screen.c" -luser32 -lgdi32
        x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o test_input_attachment.exe \
            "$repo/tests/native/test_input_attachment.c" -luser32
        fixture=(bash -ec '
            "$1" ./test_xwayland_screen.exe
            timeout --kill-after=3s 30s "$1" ./test_input_attachment.exe
        ' bash "$wine")
        timeout --kill-after=5s 120s "$wine" reg add \
            'HKCU\Software\Wine\AppDefaults\test_xwayland_screen.exe\X11 Driver' /v Managed /t REG_SZ /d N /f
    fi
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -k
    timeout --kill-after=2s 5s "$wine_dir/bin/wineserver" -w
    timeout --kill-after=5s 180s weston --no-config --backend=headless --renderer="$renderer" \
        --shell=kiosk --socket=swl-gui --width=1280 --height=800 --xwayland --log="$work/weston.log" -- \
        bash -c '
            status=0
            if [[ -z "${DISPLAY:-}" ]]; then
                echo "Weston did not provide an XWayland display." >&2
                status=1
            else
                "$@" || status=$?
            fi
            printf "%s\n" "$status" > status.tmp
            mv status.tmp status
        ' bash "${fixture[@]}" > "$work/fixture.log" 2>&1 &
    weston_pid=$!
    while [[ ! -f status ]] && kill -0 "$weston_pid" 2>/dev/null; do sleep 0.1; done
    cat fixture.log
    if [[ ! -f status || $(cat status) != 0 ]]; then
        [[ ! -f weston.log ]] || tail -30 weston.log >&2
        echo "XWayland GUI smoke test ($mode) failed." >&2
        exit 1
    fi
fi
