# Development

How to work on this project, and the state of the open investigations. What works and what doesn't:
[STATUS.md](STATUS.md). What each change does: [FIXES.md](FIXES.md).

## Layout

| Path | What |
|---|---|
| this repository | scripts, patches, docs, tests (nothing machine-specific) |
| `$SWL_DATA` (default `~/.local/share/solidworks-linux`) | `wine-src/`, `wine-build/`, `wine-install/`, `prefix/`, `logs/`, `tools/` (helpers built at install time), `venv/` (regipy), `msiwork/` (staged MSIs); copy route only: `wincopy/` (copied Windows install and hives) and `reg/` (extracted registry, **contains the serial number**) |

Rebuild Wine after changing a patch with `scripts/02-build-wine.sh`. The script checks the new patch
stack before updating the source tree. Files with identical content and modes keep their timestamps
so Wine can rebuild only the affected modules. Check the installed DLL when verifying a source change.

The script installs to `wine-install.new` and swaps the folders when the new Wine is complete. The old one
becomes `wine-install.previous`. It refuses while a Windows program is open in the prefix. To move to a newer
Wine version, change `SWL_WINE_TAG` in `lib/common.sh`: the script fetches that tag into the existing source
and applies the patches to it. If the new version has a different `wine.inf`, `scripts/04-populate-prefix.sh`
lets Wine update the prefix and applies `config/wine-tweaks.reg` again.

For users, all of this is `./update.sh`. It runs `scripts/04-populate-prefix.sh --no-copy` once whenever
`config/wine-tweaks.reg` or that script changed, so put fixes for existing installations there.

Never commit anything from `$SWL_DATA/reg/` or MSI logs: they contain the serial number.

Run repository searches from the checkout. For Wine files, search a directory under `drive_c`
with `rg --no-follow`. Prefix setup and the project launchers add `dosdevices/.ignore` rules for
`z:` and any other drive mapped to `/`. Search options such as `--no-ignore` and explicit search
paths can bypass those rules. Wine keeps the drive mappings for opening Linux files.

## Working without the mouse

SOLIDWORKS is best driven through its COM API:

- VBScript: `bin/sw-wine wine cscript //nologo script.vbs`. `tests/api/feature_sweep.vbs` is the
  reference; its `CmdOK` helper runs any feature command the way a click does (`RunCommand` plus
  PropertyManager OK).
- C# for calls with `ByRef` arguments, which VBScript can't pass: see `tests/dotnet/simtest.cs`
  (late binding with `InvokeMember`). Compile with the prefix's
  `C:\windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe`.
- `tests/dotnet/apisig.cs` prints method signatures and enum values from the interop assemblies.
- `GetObject(, "SldWorks.Application")` attaches to the running session once SOLIDWORKS registers
  its COM object. The VBScript tools use this form, supported by Wine patch 0019.
- SOLIDWORKS 2026 turns the view normal to each new sketch, which breaks `SelectByID2` picks by
  coordinates; scripts turn `swAutoNormalToSketchMode` (477) off.
- Write angles to full precision (2π = `6.283185307179586`). A truncated 2π leaves "full" revolves
  slightly open, and cuts through the gap fail; this was once mistaken for a Wine bug.

Other tools: `tests/cdp.py` controls WebView2 pages over DevTools (set `SWL_WEBVIEW2_DEBUG_PORT`
before the program starts); `tests/native/dlgctl.c` lists and operates Win32 dialogs (click by text,
combo boxes, menus); `tests/native/winlist.c` lists windows with their styles.

XWayland under KWin ignores XTEST pointer events, so `xdotool click` does nothing. UI tests use a
uinput virtual pointer instead (`tests/vpointer.py serve FIFO`, then `SWL_VP_FIFO=FIFO`). It needs
python-evdev and write access to `/dev/uinput`; on Fedora the desktop user has that through an ACL,
so no sudo is needed (`$SWL_DATA/venv/bin/pip install evdev`). On a 125 % desktop pass
`SWL_XSCALE=1.25 SWL_LOGICAL=2048x1280` (logical size from `kscreen-doctor -o`). Ribbon tooltips only
appear when the pointer moves onto a button in small steps, as a hand does; a single jump shows none.
The same goes for Smart Dimension: after picking an edge, move with `glide X Y` (small steps from the last
position), not `move`, or the dimension is not attached to the cursor (see below). It moves
the real cursor, so nobody may use the mouse while a test runs. The same server types: `key enter`,
`key ctrl+a`, `key shift+tab`, `type 25.4`, `type Z:\home\user\a_b.SLDPRT` (a second uinput device, created at
the first key; it types by key position with US-layout shift symbols, so the desktop's keyboard layout
applies; a line with a character it can't type is refused whole). Before sending keys, check that
SOLIDWORKS is the active window: keys go to whatever window has focus, and an Esc that lands in a
terminal can interrupt the program running there. SOLIDWORKS' dialogs have other titles, so check the
X class (`xprop -id "$(xdotool getactivewindow)" WM_CLASS` is `"sldworks.exe"`) rather than the title. Helpers: `tests/xwin.sh` (list,
screenshot, click windows) and `tests/swui.sh` (SOLIDWORKS-specific waits and clicks).

Run `tests/xwin.sh list` to see the X11 window IDs, dimensions, and origins. `source tests/swui.sh`
selects the largest window titled `SOLIDWORKS Design` by default. Set `SWUI_WINDOW` to an ID from
the list when testing one of several instances. Click coordinates are in X11 pixels relative to the
window. Existing scripts with fixed ribbon coordinates still need the display and DPI settings used
to record those coordinates. A pointer command fails after three seconds if the FIFO has no reader.
The pointer server creates a FIFO with mode `0600` for the calling user. Use a fresh path if an
older test left a shared FIFO behind.
Keyboard commands also time out after three seconds if the target window cannot be activated.

Run the GUI regressions with a MinGW-w64 compiler and the Wine build from `scripts/02-build-wine.sh`.
Set `SWL_WINE_DIR` if Wine is installed outside `$SWL_DATA/wine-install`. The runner creates and
removes a disposable prefix and uses a private virtual display. Set `TMPDIR` to a directory with
at least 2 GB free if `/tmp` is small.

```bash
tests/run-gui-smoke.sh --x11
tests/run-gui-smoke.sh --xwayland
tests/run-gui-smoke.sh --caption
tests/run-gui-smoke.sh --gl
```

The X11 mode needs Xvfb, `xvfb-run`, and `xauth`. You don't have to install them: unpack the
packages into a folder and add its `usr/bin` to `PATH` and its library folder to `LD_LIBRARY_PATH`.
Three of its tests show HTML pages. They need the Gecko installers that `update.sh` downloads, and
are skipped without them. The script stops at the first failure, so later tests have not run then.

The X11 mode checks that `winrecover.exe` brings an off-screen modal dialog and its disabled owner
back onto the display. It also checks minimized, maximized, and unresponsive windows. The clipboard
test verifies that sent messages keep flowing while `OpenClipboard` waits for Wine's bridge, that
the wait expires after two seconds, and that another application's clipboard lock gives an immediate
failure. The input attachment test checks that cross-thread child windows share focus for their
lifetime, that reparenting moves the attachment, and that detaching or exiting one thread preserves
any remaining input group. It also checks that the foreground window and its keyboard focus survive
an attachment change. Mouse capture follows its window when the input group changes, and the old
group releases it. The caret also keeps its position and follows the window that created it.

The XWayland mode needs Xwayland and Weston with its headless backend, Pixman renderer, and kiosk
shell. It runs the input attachment checks and verifies `GetPixel` and `BitBlt` with overlapping
opaque, translucent, transparent, and shaped Win32 popups.

The caption mode needs the X11 tools plus Openbox and `xprop`. It drives a Win32 fixture with a
client-drawn maximized caption. It checks click, double-click, the drag threshold, cursor position
after restoring the window, Escape, and capture release before and during a drag.

The GL mode uses Weston's headless GL renderer with XWayland and Wine's GLX backend. It prints
the renderer the Win32 program sees and checks a legacy triangle, an OpenGL 4 core framebuffer
blit, pixel readback, and buffer swaps. Check the reported renderer to tell which GPU or software
renderer the test exercised.

## Roadmap

1. Installer route: done on Fedora. Still to do: a full run on a real Arch machine (only the packages
   and the Wine build were checked, in a container).
2. Core functions: the UI and the everyday modelling tools without bugs, and every sketch and feature
   tool in `tests/api/feature_sweep.vbs`.
3. 3DEXPERIENCE: connecting SOLIDWORKS to the platform (versioning). The sign-in page opens in
   SOLIDWORKS; signing in is not tested. The connector (Collaborative Designer for SOLIDWORKS) is not on
   the SP5.4 media: the platform installs it through the 3DEXPERIENCE Launcher, so this needs a tester with
   a platform. ezeren76neptune/solidworks-wine runs the Launcher under Wine; its service has to be marked
   interactive (service `Type` 0x110), or its confirmation box stays on a hidden desktop.
4. Everything else: add-ins, per-document windows, a broad bug check.

## Open investigations

### Fast clicks on ribbon buttons are ignored

A ~50 ms click on a CommandManager (ribbon) button sometimes did nothing on the Arch/AMD computer; a normal
click worked.

On the Fedora/Intel laptop this could be reproduced on 2026-12-23 with the first click of a session: wait
until the large tooltip shows, then click for 50 ms. Patch 0074 fixed it there. The steps were:

1. SOLIDWORKS repaints its whole window in its mouse hook while the large tooltip shows. That takes 50 to
   140 ms, so a short click is over before `WM_LBUTTONDOWN` is delivered.
2. The button-down handler captures the mouse and reads messages in a loop of its own until the button goes
   up.
3. That loop dispatched a message to the hidden window of Wine's Gecko (`nsAppShell:EventWindow`). Gecko then
   took the waiting `WM_LBUTTONUP` out of the queue, so the loop never saw it.

**Not seen any more on an Arch/AMD laptop** (2026-12-23, Plasma Wayland, 125 % scaling): 14 of 14 clicks of
50 ms on Instant3D worked, 8 of them with the large tooltip showing. The traces below are older, from the
Arch/AMD computer, and show no button-down either, so there may be a second cause. If it happens again with
patch 0074, continue with these notes.

A separate effect, not this bug (2026-12-22): clicking the *same* sketch-tool button again right
after Esc does nothing, and the click after that works, so it alternates. A `WH_GETMESSAGE` probe
on the UI thread showed every click delivers an identical `WM_LBUTTONDOWN`+`WM_LBUTTONUP` to the
CommandManager, ~3 s apart, so the click is not lost. Esc leaves the Rectangle PropertyManager
open, and the next click on its button closes it: SOLIDWORKS is toggling the tool. Alternating
between two different tools always works. **Not checked on Windows:** if Esc closes the
PropertyManager there, the difference is in how Esc is handled under Wine, not in the clicks. This is
distinct from the lost-click bug below, where no button-down reaches a window.

- Earlier `WINEDEBUG=+mousebtn` traces showed no Win32 button-down or button-up for the ignored
  click. At that moment SOLIDWORKS queried `GetKeyState(VK_LBUTTON)` and got "not pressed".
- The ribbon tooltip seems involved: X11 had it mapped (553×450 px) while Wine's window list showed
  only the main window as visible, and its X window had a NORMAL `_NET_WM_WINDOW_TYPE`. Whether it
  was override-redirect was not checked.
- Launch with `WINEDEBUG=+mousebtn` (patches 0011 and 0015). Run `tests/xi2watch.py 10` with
  `python-xlib` installed and make a fast click with the tooltip showing. Match the raw press
  and release to the Wine driver's `X ButtonPress` and `X ButtonRelease` lines by button number
  and X timestamp. Those lines record the X window and the HWND Wine resolved for it. The raw
  trace's sampled top-level window shows what was under the pointer when the watcher read the event.
- If raw events appear without matching driver lines, inspect X11 delivery, including pointer
  grabs and the tooltip window. If the driver records the events without Win32 `msg 0201` or
  `msg 0202` lines, inspect Wine's routing and capture changes. If neither trace records the
  click, check input delivery in the compositor and X server first.
- `+relay` slows SOLIDWORKS so much that the bug disappears.
- The mouse capture sometimes stayed stuck on `swCmdMgr`. With patch 0074 it was free after every click tested
  on the Fedora/Intel laptop.

Patch 0027 fixes a reproducible Wine input failure with stacked popups. X11 can deliver both
button events to a popup that returns `HTTRANSPARENT`. Wine used to try only the immediately
lower window, and only if it was the owner. Wine now hit-tests each owner's popup stack in
Z-order on the same thread, including when a transparent popup owns another popup. The
SOLIDWORKS ribbon still needs an end-to-end check.

`tests/xi2watch.py` adds the XInput device IDs and a window path showing the window manager's frame
and nested client windows. The path describes the pointer when the trace read the event. The trace
marks it incomplete if the pointer moves or a window disappears during sampling.

`tests/run-popup-mouse-smoke.sh` exercises short and long clicks on that stack in a disposable
Wine prefix and private Xvfb display. It needs `xvfb-run`, `xauth`, `xdotool`, and both MinGW
compilers. Pass `--kwin` to run the same checks on a private KWin XWayland display using
compositor-delivered pointer events. That mode needs KWin with EIS support, XWayland,
`dbus-run-session`, and development packages for libei, GLib/GIO, and Xlib. Set `SWL_WINE_DIR`
to point to a Wine build outside the usual install directory.

### Sketch not updating after a dimension change; Modify box behaviour

Reported on the Fedora/Intel laptop: a rectangle dimensioned 2:1 with Smart Dimension and the Modify box
still looked about 3:4 until a rebuild. Another developer reported that focus and submit in the Modify box
differ from Windows (no details). Tested on 2026-12-22 with the reporter's settings (Input Value On
Dimension Creation, Sketch Numerical Input, Add Dimension On Sketch Numerical Input, Instant2D, Shaded
Sketch Contours on), driving the real UI with `tests/vpointer.py`:

- The Modify box gets keyboard focus 40–90 ms after the double-click, with the value selected; typing
  replaces it; Enter and the green check apply it; the spin arrows update the sketch live. Clicking in the
  graphics area deactivates the box (the main window becomes active) but leaves it open with the typed
  value unapplied; whether Windows applies the value there has not been checked.
- On-screen numeric input while drawing lines, rectangles (Tab moves between width and height) and
  circles, the inline Instant2D box and the Dimension PropertyManager's Primary Value all apply on Enter.
- The sketch redraws 0.05–1 s after Enter (measured with a screen-hash probe through patch 0017's screen
  reads). The first change after a fresh start can take about 1.5 s; the main thread is busy for that
  time (window handle locking, text, halftone scaling in win32u), not waiting.
- Keys typed within ~20 ms of the double-click, before the box exists, go to the graphics area (a scripted
  "33" became 3). Wine picks the keyboard target when the message is read, as Windows does, so this is
  SOLIDWORKS' own timing and only matters for scripted input.
- After a long screen lock followed by a suspend, dimensions stopped being pickable (see STATUS); a
  double-click then did nothing and the typed Enter repeated the last command, which closed the sketch.

**Wrong proportions after the first dimension (found on 2026-12-23, patch 0088).** About one in ten first
dimensions went wrong: a rectangle drawn 495 × 304 pixels became 4.83 × 36 mm after typing 36. The view scale
matched a height of 3 mm. SOLIDWORKS had scaled the sketch to "3" and then set only the height to 36.

- Every key in the Modify box shows a small list (window title "Filter Quick Hits"). It is activated, and
  SOLIDWORKS sets the focus back to the input field at once.
- In the bad cases the list was activated a second time, because the window manager's report arrived late. The
  field got `WM_KILLFOCUS`, and SOLIDWORKS applied what was typed so far.
- `tests/native/latefocus.c` does the same without SOLIDWORKS. It lost the focus in 5 of 75 tries before the
  patch and in 0 of 150 after it. It needs a real window manager, so it is not part of the smoke test.

The front buffer (patch 0085) is not the reason: SOLIDWORKS flushes while the front buffer is selected.

Enter in a PropertyManager: typing a depth in Boss-Extrude opens SOLIDWORKS' unit suggestion list under
the field (for example "25mm"). The first Enter is taken by SOLIDWORKS' own message filter while that
list is open (a relay trace shows no `WM_KEYDOWN` reaching any window procedure, only the list being
queried): it applies the value and closes the list. The next Enter reaches the page and runs OK
(`WM_COMMAND` 0x1324), creating the feature. With no list open, Enter accepts the PropertyManager at once,
as documented ("Click OK or press Enter", [PropertyManager overview](https://help.solidworks.com/2022/english/SolidWorks/sldworks/r_pm_overview.htm)).
So this is SOLIDWORKS' behaviour, not lost keys.

Further checks on 2026-12-22, all on the Intel laptop:
- **First dimension.** On an undimensioned sketch the first dimension scales the whole sketch
  (Tools > Options > Sketch, "Scale sketch on first dimension"), and SOLIDWORKS changes the view scale by
  the same factor. The sketch therefore looks unchanged on screen. Example: an 80 × 50 mm rectangle
  dimensioned to 120 mm became 120 × 75 mm, and `IModelView.Scale2` went from 2.147 to 1.431. Rotating the
  view, a forced redraw and undo/redo all confirm that the picture is current. This may explain "the
  picture still looked 3:4": after the first dimension the proportions stay those of the drawn rectangle
  until the second dimension is set.
- **Redraw timing.** With a Modify box open on a fully drawn sketch, the sketch area changed 185 ms
  after Enter.
- **Context toolbar and mate pop-up.**
  - The face context toolbar fades in translucent over the selection, becomes opaque on hover and
    shows tooltips; Edit Sketch works.
  - The mate pop-up toolbar becomes the active window with focus on its first button; Enter accepts the
    mate, and the Mate PropertyManager stays open for the next one.
  - The S-key Shortcut Bar opens at the cursor with focus in its "Search All Commands" box, and lists
    matches as you type.
  - Renaming in the FeatureManager tree with F2 opens the edit box with the name selected. Enter and a
    click elsewhere commit the new name; Esc cancels.
- **Ribbon after scripts.** After parts are built through the API, the ribbon's feature commands stay grey
  until the pointer moves over the graphics area.
- **Modify box opened by a script.** With "Input Value On Dimension Creation" on, `AddDimension2`
  called from a script opens the Modify box and waits. The main window is then disabled but keeps the
  keyboard focus, and the box is inactive until clicked. Interactive dimensioning is not affected.
  The same state followed any window manager activation of a window disabled by a modal dialog
  (Save As, alt-tab, taskbar). Patch 0037 fixes that when the dialog had been active. A box that was
  never active is not anyone's "last active popup", so this script case remains.
- **Dialogs owned through a hidden frame.** SOLIDWORKS' Save As and Open dialogs are owned by a hidden
  `AfxMDIFrame140u` window, which the main window owns. The dialog's modal loop therefore disables the
  hidden frame, not the main window, and the main window stays clickable, as on Windows. Before patch
  0038, clicking the main window buried the dialog.
- **Exit crash, seen once.** After using the Save As dialog, quitting through the API left a
  `<defunct>` SLDWORKS.exe with 140 threads. The log had `virtual_setup_exception stack overflow` on
  the main thread, then page faults executing at an unmapped address in four other threads.
  `kill -9` was needed. The next session, with the same steps, exited cleanly. The faulting address
  lay in `xul.dll` (Wine Gecko, behind mshtml), so Gecko threads ran on after it was unloaded.
  `bin/solidworks` now ends such leftovers (`swl_stuck_processes`: a zombie main thread with live
  threads, read through a live thread because the zombie's own cmdline is empty).
- **SOLIDWORKS Plastics classes.** At start-up Plastics asks for the COM classes SimpoeEmptyActiveX
  `{CB957663-…}` (`SimpoeEmptyActiveXx64.ocx`) and SimpoeEmptyExe32 `{F2D99499-…}`. Neither is registered.
  The OCX's own `DllRegisterServer` writes other class IDs (`{1D414804-…}`, `{6BBC57AF-…}`), so this
  looks the same on Windows.
- **Equations dialog.** Works with mouse and keyboard:
  - Adding a global variable: Tab moves to the value cell with "=" filled in, and the "Quick Hits"
    list opens. Down, Right and Enter pick a variable from it.
  - With a cell in edit mode, a double-click on the part shows its dimensions, and a click on one
    inserts `"D1@Boss-Extrude1"`.
  - OK rebuilds the part at once.
- **Command search.** In Commands mode (chosen from the search box's drop-down) the top-right search
  lists matches as you type. Down and Enter start the chosen command without moving the model view.
- **View Palette drag and drop.** Dragging a view from the palette onto a drawing sheet places it and
  starts Projected View, as on Windows.
- **Hole Wizard and Table.**
  - Choosing the slot hole type left pieces of the old layout in the Slot length and Options rows.
    SOLIDWORKS relays the page out twice. The first pass runs under `WM_SETREDRAW` and ends with
    `RedrawWindow(RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW)`. The second moves every control
    in one visible `DeferWindowPos` batch. With patch 0043, which changes only how such a batch is
    applied, the page comes out clean, so the leftovers came from the second pass.
  - A general table in a drawing: double-click edits a cell, Tab moves to the next, Enter commits.
- **Material dialog: black bar under the search box**: fixed by patch 0057, from the Windows reference.
- **Sheet format previews look square.** In Sheet Format/Size and Sheet Properties, an A3 or A0 preview
  is almost square. Hooks on the drawing calls show SOLIDWORKS stretching the format's stored preview
  into the preview box with `StretchDIBits` (destination 215×156, source 1420×718, `BI_RLE8`). Decoded
  independently, that preview holds the sheet in its right proportions, centred between wide margins.
  The distortion comes from SOLIDWORKS' choice of rectangle, so Windows should look the same. Not a Wine
  bug as far as can be seen.

### Keys in the drop-down lists of the Options dialog's Units grid

A click on a Decimals cell in Document Properties > Units opens an in-place combo box. Its list is
SOLIDWORKS' own window: an unowned popup (`Afx:...:800`, created with the desktop as parent) with a
`ComboLBox` (no `LBS_COMBOBOX`) inside. Choosing with the mouse works. Down, Up and Esc do nothing.
Hooks showed:
- Wine delivers `WM_KEYDOWN` to the list, which has the focus.
- SOLIDWORKS' message loop never dispatches it. Its main frame's `PreTranslateMessage` (MFC tries the
  main window's accelerators for keys in windows outside it) turns Down into `WM_COMMAND` 0x18526 for
  the main frame, and Esc into 0x1810e for the document window.
- The main frame is disabled by the modal dialog. Wine's `TranslateAccelerator` still sends the
  command to it, because it only checks for a disabled window when the command is a menu item.

The commands run: three Down presses in the list rotated the model view behind the modal dialog.
Wine's own comment in `translate_accelerator` lists "window is disabled" among the reasons for not
sending `WM_COMMAND`, but the code applies it only to menu items. What Windows does here (no
`WM_COMMAND` to a disabled window? returning FALSE so the list gets the key?) needs a Windows test
before changing `TranslateAccelerator`. Microsoft's documentation lists a disabled window only
among the cases in which `WM_INITMENU`/`WM_INITMENUPOPUP` are not sent, which is what Wine does.

### Menu bar shows a cropped second copy of the ribbon

Not investigated. Probably a surface or invalidation bug (compare patch 0008).

### Per-document windows

On Windows, SOLIDWORKS has one Alt+Tab entry for all open documents, the same as here. An entry for each
document would be an extra, see [#63](https://github.com/DavidsPaics/solidworks-linux/issues/63). Not started.

## Findings and techniques

### SOLIDWORKS CAM and its database

CAM reads `C:\ProgramData\SOLIDWORKS\SOLIDWORKS CAM 2026\TechDB\TechDB.cwdb`, an SQLite file, through
`mwadowrapperu.dll` → `msado15` → `msdasql` → `odbc32` → its own ODBC driver "CAMWorks SQLite3 ODBC Driver".
Good to know:

- `WINEDEBUG=+msado15,+msdasql,warn+odbc` shows every statement and the driver's errors.
- `tests/ado/rows_and_commands.vbs` reads, changes and queries a copy of that database without SOLIDWORKS.
- CAM catches exceptions and shows messages such as "Problem in notification of part sel change." The exception
  record is still on the stack of the main thread while the message is open. A `_com_error` there means that an
  ADO call failed, and the return addresses above it name the caller.
- CAM asks for the class `{6015E885-0B0D-11D6-A982-00062999E55F}` before every message. Nothing registers it,
  and it has nothing to do with the cause.
- Still missing in Wine's ADO, and not used by CAM so far: transactions, `OpenSchema`, `Sort`, `Filter`,
  `GetRows` and the `Properties` of a Recordset.

### MSI packages that `msibuild` damages

The 3DEXPERIENCE Marketplace package failed with error 1627 after `scripts/03b` had changed one property in it.
`msibuild` (msitools 0.106) writes a wrong text table when a package holds a text longer than 64 KB. Afterwards
`msiinfo` says "string table load failed! (… != …), please report", and names in the package are mixed up.
`install_addin` in `scripts/03b` looks for that message, takes the untouched package from the media instead and
passes `SWFOUND=1` on the command line.

The untouched package failed as well, because `DllRegisterServer` of the add-in did: ATL takes the short path of
the DLL, replaces the extension with `TLB` and loads that file. Wine gave the two files unrelated short names.
Patch 0082 fixes this; `tests/native/test_short_names.c` checks it.

### Pages in SOLIDWORKS' panels

Several panels, such as the 3DEXPERIENCE Marketplace and the sign-in window, are pages in a Chromium (CEF) that
runs inside `SLDWORKS.exe`. SOLIDWORKS passes its command line on to it, so the DevTools can be opened:

```bash
bin/solidworks --remote-debugging-port=9333
$SWL_DATA/venv/bin/python tests/cdp.py --port 9333 list
```

Any program on the computer can read the pages through this port, including a signed-in one. Use it only while
nobody is signed in, and close SOLIDWORKS afterwards.

Add-ins give objects to a page by name (`AddJSHandler` in `SWCEFComWrapper.dll`). `swCefSubProc.exe`, the process of
the page, receives the object as an `IDispatch` and creates one JavaScript function for each method that
`GetTypeInfo` lists. If an object is missing in a page (`typeof sw3DPrintConnector` is `"undefined"`), check that
call first. For .NET objects it needs a complete `ICreateTypeInfo2` in `oleaut32`: .NET describes them with a type
library that it builds in memory. `WINEDEBUG=fixme+ole` shows stubs that are in its way.

### The newer renderer and its pixel format

With "Use Performance Pipeline 2020" on, the graphics area stayed empty. `WINEDEBUG=+wgl,+opengl` showed
hundreds of `null_gl…` calls: OpenGL calls without a current context. Just before them,
`wglChoosePixelFormatARB` had returned no format, and `filter_format_array` names the attribute that
removed the last candidates (`WGL_ACCUM_BITS_ARB`). Patch 0062 fixes this. Good to know:

- SOLIDWORKS chooses the renderer when it starts. The API toggle `swEnablePerformancePipeline` (745)
  changes the option, not the renderer of the running session.
- Dropping the attributes whenever no format has them breaks Wine's own `opengl` tests: a program that asks
  only for `WGL_SWAP_COPY_ARB` must get no format. Hence the narrow second search.

### Long sessions

Test on 2026-12-22: 40 rounds in one session, each opening a part, an assembly and a drawing, rotating, using
Mass Properties and Save As, and building a part. No round failed, but threads and file descriptors grew all
the time, up to 709 threads. Wine's thread pool was the cause; with patch 0063 the same test stays at about
200. How it was found:

- `WINEDEBUG=+threadpool` showed new worker threads starting although the others were idle. The channel can
  also be switched on in a running process, by changing the flag byte in front of the channel's name in ntdll.
- Wine keeps idle pool threads for 60 seconds, so compare numbers at rest only after more than a minute.
- At rest, SOLIDWORKS kept about 9 MB more per round. This is not a leak in a single action: opening and
  closing a part, an assembly or a drawing, rotating, Mass Properties and Save As were each repeated eight
  times (Save As six times), and none kept more than 0.25 MB. Each drawing or assembly leaves about
  5 handles open, which is far from the limit of a million.
- Each open document takes about 550 MB of graphics memory in a 2560×1406 graphics area. SOLIDWORKS' newer
  renderer reserves a 275 MB buffer (80 bytes per pixel) and a dozen textures of the size of the window. Wine
  only passes these requests on.

### Server requests

Every request to the wineserver makes SOLIDWORKS wait for another process. `wineserver -d` lists them. To see
them for one action in a running session, set the server's `debug_level` variable to 1 for a moment through
`/proc/PID/mem`; the list goes to the log of `bin/solidworks`. Requests of SOLIDWORKS' main thread:

| Action | Before patch 0064 | With patch 0064 |
|---|---|---|
| Mouse once across the model | 42,000 | 10,000 |
| New part | 116,000 | 76,000 |

Processor time of SOLIDWORKS and the wineserver together, each in a freshly started session:

| Action | Before | After |
|---|---|---|
| 5.6 s of mouse movement over a box | 5.3 s | 2.2 s |
| 8 s idle | 0.36 s | 0.27 s |

`EditSketch` through the API took 436 ms before and 291 ms after (one run each). A new part still takes about
0.9 s. Its other requests are mostly registry reads for icons and the dark mode setting; they add up to only
about 50 ms.

### File dialogs

SOLIDWORKS uses Wine's `IFileDialog` and adds its own controls as children of the dialog window.
`tests/windows/sw-reference.cmd` records the window trees on real Windows; it was run on Windows 11 with
SOLIDWORKS 2026 SP4.1 (2026-12-22), and patches 0057 and 0058 come from that report.

**Open** works like on Windows since patch 0058. What SOLIDWORKS (`sldfileopen.dll`) does:
- In the first `OnFolderChange` it finds `DUIViewWndClassName` and `DirectUIHWND` by enumerating the
  dialog's children, subclasses the dialog, creates its controls (ids 55000 to 55004, panel 12345), sets the
  name box to `*.*` and selects "All Files".
- In `WM_SIZE` it calls the original procedure first. If both windows, the type box (0x470) and the name box
  (0x47c or 0x480) exist, it moves the bottom of both windows up and places its controls above the type box.
- At Wine's default size the dialog is narrower than on Windows and the References button is cut off; it
  shows when the dialog is made wider.
- The controls at the bottom move in several steps and across each other, so copied pixels left broken
  borders and blank buttons after a resize. Patch 0059 repaints that area after every layout change.

**Save As**: SOLIDWORKS adds its options ("Save as copy and continue", "Save as copy and open", prefix, suffix,
Advanced) along the bottom of the Save dialog. It anchors them on an empty-titled `ToolbarWindow32` it finds with
`FindWindowExW(dialog, NULL, L"ToolbarWindow32", L"")` (the "Hide Folders" toggle on Windows), and resizes
`DUIViewWndClassName` to end 19 + 54 px above it. Patch 0059 gives Wine's Save dialog that anchor (hidden;
SOLIDWORKS only reads its position) and keeps the file name and type rows at the bottom of
`DUIViewWndClassName`, so they move up when SOLIDWORKS shortens it. The rows are still children of the dialog,
placed over the host window, because applications look them up with `GetDlgItem`. The dialogs of programs
that don't resize the host look as before.

The plain-Windows Save dialog was captured (Windows 11, a .NET `SaveFileDialog` at the same
1200x720 outer rect as SOLIDWORKS') for comparison:

```
#32770 'Save As'                                 client 1184x681
  DUIViewWndClassName / DirectUIHWND  956,567 1184x569   (bottom edge y=1136)
    FloatNotifySink -> ComboBox -> Edit id 1001  1081,1047 1054x23   (file name, near DUI bottom)
    CtrlNotifySink (folder tree) / CtrlNotifySink (file list)
    FloatNotifySink -> ComboBox                  1081,1072 1054x23   (file type)
  ToolbarWindow32 id 0 ("Hide Folders")          966,1155 106x21     (child of #32770, below DUI)
  Button id 1 'Save'  1935,1150 ; Button id 2 'Cancel'  2035,1150 ; ScrollBar -1 (size grip)
```

So on Windows the name and type rows live inside `DirectUIHWND`, and the gap between the DUI's
bottom (1136) and the buttons holds the "Hide Folders" toolbar. SOLIDWORKS shrinks the DUI by 54
and fills 1082..1151 with its own options, anchored on that toolbar's left edge and the Save
button.

**Dark mode** (patch 0060): screenshots taken inside Wine (`GetPixel`, `BitBlt`) show the light original, because the
conversion happens in winex11. Check it with an X11 or desktop screenshot. SOLIDWORKS itself (`sldmfcu.dll`) reads
`AppsUseLightTheme`; when that says dark, it draws the labels of its options differently, which left visible
boxes. That is why the setting has its own registry value. Seen once: right after SOLIDWORKS started, the file
name in Save As was filled in but not selected; it was selected in the next three tries.

Wine's own differences that may matter:
- `on_default_action` in `itemdlg.c` uses the whole typed string, path included, as the filter and does
  not browse to its folder part. The older `filedlg.c` uses `PathFindFileName`, browses, and selects
  a matching type.
- `IServiceProvider::QueryService(SID_ExplorerPaneVisibility)` is unimplemented.

### Finding the Windows call that fails

For the View Palette (patches 0035, 0036) the useful steps were:
- `WINEDEBUG=trace+imagelist` showed `ImageList_AddMasked` receiving NULL bitmaps.
- A relay trace limited to GDI and WGL (`RelayInclude` with `gdi32.CreateDIBSection;gdi32.GetDIBits;opengl32.wglMakeCurrent;...`) placed
  the failure at `GetDIBits` returning 0.
- A small DLL injected with `SetWindowsHookEx(WH_GETMESSAGE)` on the SOLIDWORKS UI thread overwrote the
  start of `gdi32!GetDIBits` with a jump to a logger that calls `NtGdiGetDIBitsInternal`. It showed the
  arguments that the relay trace cannot show (`BI_RLE8` with a bits buffer), and a copy for
  `CreateDIBSection` showed the 24 bpp render target.
- Decoding the data offline told the two bugs apart.

A relay trace slows start-up a lot (about 3 minutes); remove `HKCU\Software\Wine\Debug\RelayInclude` afterwards.

For the Measure dialog (patches 0041, 0042), hooks on the running SOLIDWORKS were enough, without a
restart:
- A `WH_CBT` hook (`HCBT_CREATEWND`) logged the `CreateWindowEx` arguments of every control. SOLIDWORKS
  created the toolbars at 276×38 and 52×38. A `WH_CALLWNDPROCRET` hook on the toolbars then showed
  comctl32 resizing them to 205 pixels.
- With the same hook on the dialog's `WM_NOTIFY`, `NM_CUSTOMDRAW` (`CDDS_PREPAINT`) came back as
  `CDRF_NOTIFYITEMDRAW`, but no item notifications followed. `GetClipBox` on the notification's DC
  was empty: the parent had selected a clip region while erasing the toolbar's background.
- A hook DLL stays loaded in SOLIDWORKS after `UnhookWindowsHookEx`. Give each new build of it a new
  file name, or the old code runs again.

### Keyboard focus after switching windows

SOLIDWORKS can look active and still get no keys. KWin's active window and the X11 input focus are two
different things: KWin sends `WM_TAKE_FOCUS`, and Wine has to answer it by setting the input focus. To see
whether that happened, compare `xdotool getactivewindow` with `xdotool getwindowfocus`. If they differ, turn
on `+event` with warnings and look for "Ignoring window ... WM_TAKE_FOCUS" (patch 0096).

With a box like Modify open, two processes decide which window becomes active: the one that owns the
window (`WM_TAKE_FOCUS`) and Wine's desktop process (`_NET_ACTIVE_WINDOW`). Both must come to the same
result, or the outcome depends on which is faster. That is why they share `window_to_activate()` (patch 0099).

KWin doesn't list such boxes in its window switcher. Alt+Tab goes from the box to SOLIDWORKS' main window
first; press it twice to reach the next program. Wine can't change that.

After such a switch the status bar says "(Locked Focus)" if a line was being drawn. That is SOLIDWORKS' own
state. It also appears when Esc works.

### Surfaces that SOLIDWORKS doesn't compute itself

Domes on several faces come from `surfacing/sldsurfacing.exe`, a COM server with CATIA's geometry
kernel. SOLIDWORKS starts it once and keeps the connection. If you end the server, SOLIDWORKS doesn't start it
again. To trace it, start it by hand with `-Embedding` before SOLIDWORKS; SOLIDWORKS then uses that one.

A round face alone doesn't need the server: SOLIDWORKS makes a sphere with Parasolid. So test
with two faces.

### Measure dialog

The Measure box opens collapsed (406×40: toolbar and selection box) as on Windows. The ⌄ button at
the right end of its toolbar expands it to show the selection list and the results. Before patches
0041 and 0042 that button was invisible, so results were only visible in the status bar. SOLIDWORKS
creates the toolbars at y = −12 and relies on Windows moving them down to −2 (patch 0092).

Minimizing the Measure window with KWin's title bar button hid it for good before patch 0039
(KWin offers minimize on every window). A Measure window left open when SOLIDWORKS exits is
restored at the next start, before any document is open. It then stays titled "Measure", with greyed
buttons. Closing it and starting Measure again gives a working one. Not compared with Windows.

### WebView2 painting and input

`tests/run-webview2-smoke.sh <unpacked-sdk> <x64-runtime-directory>` launches a fixture through
`bin/solidworks` in a disposable Wine prefix, a private Xvfb display, and an isolated network.
It checks the painted page before and after a window resize, then types into an HTML field.
Use the [WebView2 Win32 SDK](https://learn.microsoft.com/en-us/microsoft-edge/webview2/get-started/win32)
and an unpacked runtime containing `msedgewebview2.exe`. To exercise the loader distributed
with an existing SOLIDWORKS installation, set `SWL_TEST_WEBVIEW2_LOADER` to its `WebView2Loader.dll`.
The test needs x86_64 MinGW, Xvfb, xauth, Openbox, xdotool, and Linux user and network namespaces.

The eDrawings first-run dialog can load its local page and still leave a blank browser area on
X11 and KWin XWayland. Its browser host responds to an asynchronous Win32 redraw after the
renderer appears. The viewer command requests that redraw in the eDrawings process it launches.

### Startup with long hostnames

SOLIDWORKS can pause at “Loading registry…” while Linux searches for Wine’s truncated NetBIOS
name. Patch 0029 lets Wine resolve its own truncated name if the first lookup reports no match.
The host resolver still determines how long that first lookup takes.

### Drawing dimensions at the document window's corner (test-pointer artifact, not a Wine bug)

Smart Dimension in a drawing placed every dimension text at the graphics window's client (0, 0) (sheet
(−80.67, 218.06) mm at the test zoom), and no preview followed the cursor, while the test pointer jumped
straight from the picked edge to the placement point. SOLIDWORKS doesn't attach the dimension to the
cursor when the first move after the pick is one long jump. A single 1-pixel move first is enough;
after that, jumps are followed. A relative uinput mouse (it moves like a hand) and `vpointer.py glide`
both place the text at the click:

- D2 on a sheet sketch line lands at (193.42, 21.34) mm for a click at about (194, 20.7) mm.
- RD1 on a view edge lands at (122.94, 52.66) mm for a click at about (123.5, 52.1) mm.

Before this was found, hot-patch probes on the cursor, point-mapping, DPI, key-state, queue-state,
raw-input and OpenGL calls all returned the right values, and no exceptions were thrown during
placement. In parts, the dimension lands at the click either way. `tests/dotnet/dimpos.cs` prints the
sheet size, view outlines and dimension text positions.

### Simulation animation: Save as AVI

Simulation results → Animate → Save as AVI file writes the AVI from a worker thread. `DSPOGL.dll` renders each frame with OpenGL into a 16-bit DIB section on a memory DC (`ChoosePixelFormat` flags 0x38, 16 color bits); `DgxPost.dll` then uses `AVIFileOpenW`, `AVIMakeCompressedStream` and `AVIStreamWrite`. After a fresh start the compressor is Microsoft Video 1 (`msvc`, quality 10000); after picking Full Frames in Options... it is "DIB " (about 70 MB for the default 5 frames). Fixed by patches 0049 and 0050. When checking a video, look at the frames (`ffmpeg -i x.avi -vf scale=640:-1,tile=2x3 -frames:v 1 x.png`): the black ones had the right size and format.

If the writer fails, it shows its message box while holding a lock that the main window's painting needs, so SOLIDWORKS looks hung until the box is closed.

Still open: twice, the first Play with Save as AVI ticked in a newly opened Animation PropertyManager wrote nothing and left only Stop enabled, with no worker thread and no AVIFile call. Stop, then Play again, wrote the file. Not seen in two first runs since (one with patch 0049, one with both).

The AVI path box was empty in a study loaded from a file; Play then shows "File path cannot be empty". In a study created in the same session it was pre-filled. This looks like SOLIDWORKS' own behaviour; not checked on Windows.

### Checked UX oddities that are not Wine bugs

- Mass Properties and Equations open in the top-left corner the first time. SOLIDWORKS shows them at the template's (0, 0) itself; Wine creates them hidden there, as Windows does. The position is remembered per dialog under `HKCU\Software\SolidWorks\SOLIDWORKS 2026\User Interface\Dialogs` (`ui..._c` values).
- The "Distance" tooltip stays over the Modify box while typing: it is a tracking tooltip, which SOLIDWORKS has to hide.
- Seen once, not reproduced: old ribbon pixels over the feature tree after opening a part, when the CommandManager had been undocked and docked again.

### Scripting SOLIDWORKS through its API

Mistakes in the first version of `tests/api/feature_sweep.vbs` (fixed 2026-12-09), useful to anyone writing
SOLIDWORKS macros:

- `ModelDoc2.SimpleHole2` and `ModelDoc2.InsertDome` (old one-call methods) create nothing in 2026:
  the sweep uses `FeatureManager.SimpleHole2`, and runs Dome and Base Flange the way a click does
  (`RunCommand` + PropertyManager OK). `InsertSheetMetalBaseFlange2` also returns nothing, with or
  without a `CustomBendAllowance`; the command works.
- `FeatureCut4`'s 2nd argument is "flip side to cut", the 3rd the direction: cuts from a plane that
  lies on a face of the body need `Dir=True` to go into it.
- SOLIDWORKS 2026 turns the view normal to each new sketch by default, and `SelectByID2` picks along
  the view direction, so later face picks by coordinates missed. The sweep turns
  `swAutoNormalToSketchMode` off while it runs.
- 2π was written as `6.283185307`. A "full" revolve with that angle stops about 1e-8 rad short of
  360°, which leaves a gap below Parasolid's tolerance at the sketch plane. Every cut that crossed that
  gap failed with "Operation failed due to geometric condition", which looked like a Wine bug in
  revolved cuts (see below). The sweep now uses 2π to full precision, and `tests/api/seam_cut.vbs`
  shows the difference.
- The circular-pattern axis was the Z axis instead of the disk's Y axis. This was hidden while the cut
  before it failed.

#### "Cuts involving revolved bodies fail" was not a Wine bug

From 2026-12-02 to 2026-12-09 revolved cuts, and cuts into revolved parts, were listed in STATUS.md as a Wine
bug. The cause was the truncated 2π in the test scripts (above): the API-made disks had a tiny gap at
their seam, and only cuts through that gap failed. With 2π at full precision all
cases work. Ruled out along the way, which is still useful to know: Wine's C and C++ runtimes, the FP
control state that Parasolid sees, CPU feature reporting, thread count, timing calls, and heap
contents. Tools from that investigation: `tests/dotnet/booltest.cs` (Parasolid booleans through
`Body2.Operations2`) and the gdb notes in the next section.

## Looking inside Parasolid

`pskernel.dll` exports Parasolid's PK interface, so gdb can break on any `PK_*` function (export
addresses from the PE export table, plus the DLL's load address from `/proc/<pid>/maps`). Parasolid
reports internal failures through `longjmp`; the string arguments of its error routine name the module
and function that gave up (for example `BOO_CLASS_UTILS`, `BOO__consolidate_facesets`). Attach with
`handle all nostop noprint pass` so Wine's own signals pass through.

One difference from Windows found this way: in SOLIDWORKS' main thread, while it handled API calls,
the x87 control word was `0x137f` (Linux default, 64-bit precision) instead of Windows' `0x27f`. Parasolid and the CRT maths
functions don't use x87, so it has no known effect; code that does use x87 (Intel's `libmmd.dll`)
could compute slightly differently.

## Not yet taken from ezeren76neptune/solidworks-wine

[ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine) (`docs/FIXES.md`)
fixes these as patched binaries or helper DLLs; they are candidates for Wine source patches here:

- One taskbar entry per open document (`ITaskbarList3::RegisterTab`, a stub in Wine), and dragging a
  maximized SOLIDWORKS by its title bar to restore it (`tools/swtaskbar.c`).
- The desktop's own file dialogs for Open/Save (`IFileDialog`) and the folder picker
  (`SHBrowseForFolderW`), folders opening in the Linux file manager, "Show in Folder"
  (`swfiledlg.c`, `swopenfolder.c`, `shell32_openfolder.c`, `shell32_browse.c`).
- 3DEXPERIENCE sign-in (needed for the 3DEXPERIENCE goal): `InternetSetCookieEx2`, `LdrpHandleTlsData`,
  `RtlIsNameInExpression`, interactive launcher service, admin token for services, and typing into
  WebView2 pages (implicit `AttachThreadInput` between a parent window and a cross-thread child).
- Fonts: `gasp` tables of the old core fonts (jagged text in WebView2 pages); Segoe UI Symbol.
- NVIDIA PRIME offload rendering (front-buffer drawing without SwapBuffers, `GL_KTX_buffer_region`,
  memory-DC pbuffer format) for `SWL_GPU=nvidia`.
- McMaster-Carr add-in (EO.WebBrowser): executable file mappings, `VirtualProtect` on copy-on-write
  views, `GetPointerDevice`, and a misaligned-stack `setjmp`.

## Practical notes

- `tests/run-volume-identity-smoke.sh` checks the reported identities of `C:` and
  `PhysicalDrive0` with synthetic volumes on a private D-Bus. It needs `dbus-run-session`,
  Python’s PyGObject bindings, both MinGW compilers, and patched Wine. For the Btrfs case,
  set `SWL_BTRFS_TEST_MOUNT` to a different subvolume on the same single-disk filesystem
  as `TMPDIR`.
- `tests/run-mail-smoke.sh` sends two files with `MAPISendMail` to a stand-in for the mail program and deletes
  them, then checks that the attachments are complete and have the right names.
- `tests/run-hostname-smoke.sh` uses private Linux user, UTS, mount, and network namespaces to test
  patch 0029. If the normal resolver cannot find Wine's truncated local NetBIOS name, Wine retries
  the full local hostname. The check verifies that an existing resolver entry keeps precedence.
  It needs unprivileged user namespaces, `hostname`, `ip`, `mount`, and both MinGW compilers.
- `tests/run-secure-cookie-smoke.sh` checks that WinINet restricts Secure cookies to HTTPS and
  rebuilds its cookie header for each redirect and proxy tunnel. The test uses loopback servers
  and trusts its generated root certificate only in a disposable prefix. It needs Python,
  OpenSSL, `ip`, unprivileged user namespaces, and both MinGW compilers.
- `tests/run-structured-cookie-smoke.sh` checks the host-only support in `InternetSetCookieEx2`,
  `InternetGetCookieEx2`, and `InternetFreeCookies`. It covers Secure and HttpOnly filtering,
  path and subdomain isolation, and persistence across Wine restarts. The setter returns
  `ERROR_NOT_SUPPORTED` for broader cookie domains and unsupported privacy contexts, including
  third-party policies and explicit SameSite attributes. The test needs unprivileged user
  namespaces and both MinGW compilers. 3DEXPERIENCE sign-in still needs a live check.
- The patched Wine used by the launchers skips automatic Gecko and Mono download dialogs. Wine
  still checks available local packages. Set `WINE_NO_ADDON_PROMPTS=0` for a command that should
  allow those prompts. `tests/run-addon-prompt-smoke.sh` checks both settings for each Wine
  architecture using a private Xvfb display and disconnected network namespace.
- `tests/run-name-expression-smoke.sh` checks the Wine exports `RtlIsNameInExpression` and
  `RtlIsNameInUnUpcasedExpression` with counted UTF-16 names, DOS wildcards, and a caller-supplied
  uppercase table. It needs unprivileged user namespaces and both MinGW compilers.
  [Microsoft's filename-expression documentation](https://learn.microsoft.com/en-us/windows/win32/devnotes/rtlisnameinexpression)

- Windows partitions flagged dirty by Windows can only be mounted read-only:
  `udisksctl mount -b <dev> -o ro`. That is all the copy route needs. Refer to drives by label: NVMe
  numbering changes between boots.
- Student licences refuse to run in a VM, which is why this project uses Wine.
- Deactivate the licence before rebuilding an activated prefix.
- Under Wine, `LoadAddIn` on an add-in that is already loaded unloads it (Windows returns 2), and
  the first `LoadAddIn` right after startup can fail.

## Testing X11 focus and WinINet dialogs

`0025-wininet-skip-password-dialog-without-challenge.patch` prevents Wine from asking for a
password when a 401 or 407 response contains no authentication challenge. `InternetErrorDlg`
preserves the original error and HTTP status in this case.

`0026-winex11-keep-foreground-on-wm-activation.patch` keeps keyboard focus when the X11 window
manager sets `_NET_ACTIVE_WINDOW` to a window marked `WS_EX_NOACTIVATE` or to a captionless tool
window owned by the enabled foreground window. Wine applications can still activate their own
windows.

`tests/run-x11-ui-smoke.sh` checks focus handoffs, keyboard input to the foreground window,
and password prompts under private Xvfb and Openbox. The WinINet tests use a loopback HTTP
server to verify 401 and 407 handling in both 64-bit and 32-bit applications. The runner needs
`xvfb-run`, `xauth`, `xdotool`, `xprop`, a native C compiler with X11 headers, the x86_64 and
i686 MinGW GCC compilers, and the patched Wine build. Set `SWL_WINE_DIR` to use a build outside
the usual install directory.
