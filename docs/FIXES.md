# Fixes: what is changed and why

Everything this project changes relative to stock Wine and a stock prefix, with the SOLIDWORKS
symptom each change addresses. Wine is built from upstream tag `SWL_WINE_TAG` (default `wine-11.23`,
see `lib/common.sh`) with every patch in `wine/patches/` applied in order by `scripts/02-build-wine.sh`.

## Wine source patches (`wine/patches/`)

| Patch | Component | SOLIDWORKS symptom without it | What the patch does |
|---|---|---|---|
| 0001 | win32u | PropertyManager buttons stop responding; hover/leave tracking wrong while a control holds the capture | No `WM_CAPTURECHANGED` when the capture is set again to the window that already holds it (Wine bug 27403). Mouse tracking (`TrackMouseEvent`) follows the capture window and hit-tests the window under the cursor, ignoring `HTTRANSPARENT` parts, as Windows does |
| 0002 | win32u | PropertyManager group headers drift on every repaint | `SetWindowPos(HWND_TOPMOST/NOTOPMOST)` on a child window ignores position and size, as on Windows (see user32 `test_SetWindowPos`) |
| 0003 | winex11 | Number boxes lose keyboard focus when a tooltip or suggestion list appears | Refuse the window manager's focus offer for caption-less popups while another window is in the foreground; re-send `_NET_ACTIVE_WINDOW` when activation moves back to a window the WM still considers pending |
| 0004 | comctl32 | A SOLIDWORKS task pane sends `HDM_LAYOUT` with a NULL pointer | `HDM_LAYOUT` with a NULL `HDLAYOUT` returns FALSE (Windows behaviour) |
| 0005 | comctl32 | Black toolbars | Toolbar erases its background when painting into a caller-supplied DC (`WM_PRINTCLIENT`, `WM_PAINT` with a DC), and fills with the class background before a parent erase (SOLIDWORKS' main frame claims the erase without painting) |
| 0006 | uxtheme | Blank check boxes on PropertyManager pages | `DrawThemeParentBackground` lets the parent paint into a private memory DC and copies it back. SOLIDWORKS calls `ReleaseDC()` on the DC it receives in `WM_PRINTCLIENT`, which otherwise disables the control's own paint DC |
| 0007 | wininet | Installation Manager and activation-server checks read no data | `InternetSetFilePointer` keeps buffered response data when seeking within it (responses sent `no-store` have no cache file to re-read) |
| 0008 | server | WebView2 pages (welcome dialog, sign-in) get painted over | Cross-process child windows are kept out of the parent's window surface, like OpenGL/Vulkan children |
| 0009 | mountmgr | FlexNet: "Failed to obtain a computer identifier", licence activation impossible | `\\.\PhysicalDrive0` reports the real serial number of the disk that holds `C:` (on Windows it is normally the system disk). This makes Wine behave like Windows; it does not fake or alter any identifier |
| 0010 | opengl32, win32u | RealView unavailable; graphics card reported as unsupported | `WINE_GL_VENDOR`, `WINE_GL_RENDERER`, `WINE_GL_VERSION` environment variables override the GL strings applications see. The launcher sets them to the strings the vendor's Windows driver reports (see "Launcher" below) |
| 0011 | win32u | (diagnostics only) | `mousebtn` debug channel tracing mouse button dispatch and capture changes. Enable with `WINEDEBUG=+mousebtn` |
| 0012 | wbemprox | Graphics card checks that read WMI disagree with the GL strings | `Win32_VideoController.AdapterCompatibility` reports the driver provider, as Windows does |
| 0013 | winex11 | SOLIDWORKS window vanishes or moves to a fake 1024×768 screen after monitors sleep/disconnect | Keep the previous display configuration while the host reports no monitor attached; the real layout comes back with the monitors |
| 0014 | msi | Installing from media (`scripts/03b`) installs wrong copies of ~300 files | Resolve source files by long name first unless the package declares short names (`msidbSumInfoSourceTypeSFN`). Trying the 8.3 name first picks the wrong file on media whose real 8.3 names differ from the File table (e.g. an administrative image on NTFS) |
| 0015 | win32u | (diagnostics only) | Extends the `mousebtn` channel: `GetKeyState`/`GetAsyncKeyState` queries for mouse buttons and timers set on the capture window. Added while chasing the swallowed fast-click bug (see [HANDOFF.md](HANDOFF.md)) |

0011 and 0015 only add trace output (`TRACE_(mousebtn)`), which costs nothing unless the channel is
enabled. They can be dropped once the click bug is fixed.

Several of the UI patches re-implement, as Wine source changes, fixes whose analysis was first published
by [ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine) (which patches
Wine binaries at runtime instead; its `docs/FIXES.md` has the original analysis).

## Prefix settings (`config/wine-tweaks.reg`, imported by `scripts/04-populate-prefix.sh`)

| Setting | Why |
|---|---|
| `X11 Driver\UseEGL = N` | GLX instead of EGL: the EGL backend gave black or hung viewports |
| `WineDbg\ShowCrashDialog = 0` | No winedbg pop-ups; crashes are in the launcher log |
| `Avalon.Graphics\DisableHWAcceleration = 1` | WPF parts of the UI and eDrawings render black through Direct3D 9 under Wine; software rendering works |
| WebView2 `AdditionalBrowserArguments` policy: `--no-sandbox --disable-gpu --disable-gpu-compositing` | The WebView2 sandbox and GPU process don't work under Wine. It has to be a machine policy: SOLIDWORKS' `WebView2Loader` ignores `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` |
| `AppDefaults\msedgewebview2.exe\Version = win7` | WebView2's browser process runs with Windows version set to 7 (part of the WebView2 setup above; the exact failure it avoids was not recorded) |
| .NET `Release = 0x82348` (4.8.1) | SOLIDWORKS asks for 4.8.1; winetricks installs 4.8, which runs everything needed |

`scripts/04-populate-prefix.sh` also creates `C:\ProgramData\FLEXnet`. Dassault's installer
(`FNP_Act_Installer`) normally creates it, and the FlexNet client refuses to compute a computer
identifier without it.

## Launcher (`bin/solidworks`, functions in `lib/common.sh`)

Applied on every start:

| Function | What and why |
|---|---|
| `swl_sync_dpi` | Sets Wine's `LogPixels` to the desktop's `Xft.dpi` (e.g. 168 at 175 % in KDE) so the UI has the same physical size as other apps. The value is read from `user.reg` without starting Wine, and the wineserver is restarted only if nothing else runs in the prefix: changing DPI under a running wineserver leaves monitor and system DPI inconsistent, which shows as a **double title bar** (Wine's own caption under the WM's). `SWL_DPI` overrides |
| `swl_gl_identity` | Exports `WINE_GL_VENDOR/RENDERER/VERSION` (patch 0010) so the GPU looks like it does on Windows. AMD: `ATI Technologies Inc.`, the renderer without Mesa's `(radeonsi, …)` suffix, and a `GL_VERSION` in the Windows driver's format (`4.6.<build> Compatibility Profile Context …`). SOLIDWORKS matches `4.6.<build>` against its allow-list; plain `4.6.0` does not qualify. Intel: `Intel`. NVIDIA: nothing to change. Clears `HKCU\Software\SolidWorks\AllowList\Current` whenever the presented identity changes, because SOLIDWORKS caches its graphics validation there. `SWL_GL_IDENTITY=0` disables it; `SWL_AMD_GL_VERSION` changes the version string |
| `swl_realview` | Adds the usual `AllowList\Gl2Shaders\<family>\<renderer>` entry for the detected GPU, as people do on Windows for non-certified cards. `SWL_REALVIEW=0` skips it |
| `swl_sw_settings` | Forces "Use Performance Pipeline 2020" off: the OpenGL 4 pipeline renders a black viewport under Wine. `SWL_PERF_PIPELINE=1` allows it |

## Media install (`scripts/03b-install-from-media.sh`)

Table changes applied to a copy of `SolidWorks.Msi` with `msibuild`:

- `InstallSpatialIOP` is disabled. It unpacks `spatialiop.zip` through the Windows shell's zip-folder API,
  which Wine lacks; the script unpacks the zip with `7z` afterwards.
- SOLIDWORKS' own deferred custom actions (`SWRegistration`, `SldToolboxUpdater`, `run_ActivationHooksInsert`,
  `Run_SwLicServInstOEM`, …) get the "continue on error" flag (+64): some `regsvr32` registrations fail
  under Wine, and licensing setup is finished by `scripts/04-populate-prefix.sh --no-copy`.
