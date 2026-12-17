# Development

How to work on this project, and the state of the open investigations. What works and what doesn't:
[STATUS.md](STATUS.md). What each change does: [FIXES.md](FIXES.md).

## Layout

| Path | What |
|---|---|
| this repository | scripts, patches, docs, tests (nothing machine-specific) |
| `$SWL_DATA` (default `~/.local/share/solidworks-linux`) | `wine-src/`, `wine-build/`, `wine-install/`, `prefix/`, `logs/`, `tools/` (helpers built at install time), `venv/` (regipy), `msiwork/` (staged MSIs); copy route only: `wincopy/` (copied Windows install and hives) and `reg/` (extracted registry, **contains the serial number**) |

Rebuild Wine after changing a patch with `scripts/02-build-wine.sh`. It re-applies all patches to a clean
tree and builds incrementally (with ccache if installed). A build of a few seconds after a patch change
means the patched file was not rebuilt; check that the installed DLL changed.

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
appear when the pointer moves onto a button in small steps, as a hand does; a single jump shows none. It moves
the real cursor, so nobody may use the mouse while a test runs. Helpers: `tests/xwin.sh` (list,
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

The X11 mode needs Xvfb, `xvfb-run`, and `xauth`. It checks that `winrecover.exe` brings an
off-screen modal dialog and its disabled owner back onto the display. It also checks minimized,
maximized, and unresponsive windows. The clipboard test verifies that sent messages keep flowing
while `OpenClipboard` waits for Wine's bridge, that the wait expires after two seconds, and that
another application's clipboard lock gives an immediate failure. The input attachment test checks
that cross-thread child windows share focus for their lifetime, that reparenting moves the
attachment, and that detaching or exiting one thread preserves any remaining input group.
It also checks that the foreground window and its keyboard focus survive an attachment change.
Mouse capture follows its window when the input group changes, and the old group releases it.
The caret also keeps its position and follows the window that created it.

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
3. 3DEXPERIENCE: connecting SOLIDWORKS to the platform (versioning). Not started.
4. Everything else: add-ins, per-document windows, a broad bug check.

## Open investigations

### Fast clicks on ribbon buttons are ignored

A ~50 ms click on a CommandManager (ribbon) button sometimes does nothing; a normal click works.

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
- The mouse capture sometimes stays stuck on `swCmdMgr`; possibly the same cause.

### Menu bar shows a cropped second copy of the ribbon

Not investigated. Probably a surface or invalidation bug (compare patch 0008).

### SOLIDWORKS CAM

Its add-in asks for COM class `{6015E885-0B0D-11D6-A982-00062999E55F}`, but `cwapiu.dll` registers a
year-versioned `{6015E885-0B0D-11D6-2012-2018CE99E55F}`. Find which installer step writes the
unversioned class on Windows.

### 3DEXPERIENCE Marketplace

Its MSI fails with error 1627. Run it with `WINEDEBUG=+msi` and look for the failing action.

### Per-document windows

On Windows, each open document has its own Ctrl+Tab, Alt+Tab and taskbar entry. Not started.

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
- 3DEXPERIENCE sign-in (needed for the 3DEXPERIENCE goal): `InternetErrorDlg` without a Wine
  password box for 401s without an auth scheme, `InternetSetCookieEx2`, `LdrpHandleTlsData`,
  `RtlIsNameInExpression`, interactive launcher service, admin token for services, and typing into
  WebView2 pages (implicit `AttachThreadInput` between a parent window and a cross-thread child).
- Fonts: `gasp` tables of the old core fonts (jagged text in WebView2 pages); Segoe UI Symbol.
- Hostnames longer than 15 characters: SOLIDWORKS waits for DNS timeouts on Wine's truncated computer
  name ("Loading registry…" for minutes); they map the name to 127.0.0.1.
- NVIDIA PRIME offload rendering (front-buffer drawing without SwapBuffers, `GL_KTX_buffer_region`,
  memory-DC pbuffer format) for `SWL_GPU=nvidia`.
- McMaster-Carr add-in (EO.WebBrowser): executable file mappings, `VirtualProtect` on copy-on-write
  views, `GetPointerDevice`, and a misaligned-stack `setjmp`.

## Practical notes

- Windows partitions flagged dirty by Windows can only be mounted read-only:
  `udisksctl mount -b <dev> -o ro`. That is all the copy route needs. Refer to drives by label: NVMe
  numbering changes between boots.
- Student licences refuse to run in a VM, which is why this project uses Wine.
- Deactivate the licence before rebuilding an activated prefix.
- Under Wine, `LoadAddIn` on an add-in that is already loaded unloads it (Windows returns 2), and
  the first `LoadAddIn` right after startup can fail.
