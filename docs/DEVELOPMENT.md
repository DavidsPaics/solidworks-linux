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

Never commit anything from `$SWL_DATA/reg/` or MSI logs: they contain the serial number.

Run repository searches from the checkout. For searches in a Wine prefix, pass `rg --no-follow`
and scope the search to the directory you need. `dosdevices/z:` usually points to `/`, so avoid
passing it as a search path. Prefix setup and the project launchers add a `dosdevices/.ignore`
rule for `z:` so recursive ripgrep searches that honor ignore rules skip that link. Wine keeps
the mapping for opening Linux files.

## Working without the mouse

SOLIDWORKS is best driven through its COM API:

- VBScript: `bin/sw-wine wine cscript //nologo script.vbs`. `tests/api/feature_sweep.vbs` is the
  reference; its `CmdOK` helper runs any feature command the way a click does (`RunCommand` plus
  PropertyManager OK).
- C# for calls with `ByRef` arguments, which VBScript can't pass: see `tests/dotnet/simtest.cs`
  (late binding with `InvokeMember`). Compile with the prefix's
  `C:\windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe`.
- `tests/dotnet/apisig.cs` prints method signatures and enum values from the interop assemblies.
- `CreateObject("SldWorks.Application")` starts a new SOLIDWORKS when none is registered yet: never
  poll with it while SOLIDWORKS is starting.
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

- With `WINEDEBUG=+mousebtn` (patches 0011 and 0015), the button-down and button-up of an ignored
  click never appear. At that moment SOLIDWORKS queries `GetKeyState(VK_LBUTTON)` and gets "not
  pressed".
- The ribbon tooltip seems involved: X11 had it mapped (553×450 px) while Wine's window list showed
  only the main window as visible, and its X window had a NORMAL `_NET_WM_WINDOW_TYPE`. Whether it
  was override-redirect was not checked.
- Run `tests/xi2watch.py 10` with `python-xlib` installed and make a fast click with the tooltip
  showing. Compare the X timestamps of the press and release with the `+mousebtn` trace. The
  sampled top-level window shows what was under the pointer when the trace read the event.
  Inspect winex11 routing if only the X trace records the click, or KWin and XWayland if neither does.
- `+relay` slows SOLIDWORKS so much that the bug disappears.
- The mouse capture sometimes stays stuck on `swCmdMgr`; possibly the same cause.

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

### Menu bar shows a cropped second copy of the ribbon

Not investigated. Probably a surface or invalidation bug (compare patch 0008).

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
