# Handoff: where the work stands and what to do next

Updated 2026-12-09. The installer route (`install.sh`) was built and verified on a Fedora laptop on
2026-12-08/09; the earlier work (copy route, UI patches) was done on an Arch desktop until 2026-12-02. Current state: [STATUS.md](STATUS.md). What each change does: [FIXES.md](FIXES.md).

## Development machine layout

| Path | What |
|---|---|
| this repository | scripts, patches, docs, tests (nothing machine-specific) |
| `$SWL_DATA` = `~/.local/share/solidworks-linux` | everything bulky: `wincopy/` (copied Windows install + registry hives), `wine-src/`, `wine-build/`, `wine-install/`, `prefix/`, `reg/` (extracted registry, **contains the serial number**), `logs/`, `venv/` (python-xlib, regipy), `msiwork/` and `prefix-msi/` (media-install experiments) |
| `ref/` in `$SWL_DATA` | clones of related projects used as references (ezeren76neptune/solidworks-wine and others) |

Rebuild Wine after changing a patch: `scripts/02-build-wine.sh`. It re-applies all patches to a clean tree
and builds incrementally (ccache if installed). Check that the installed DLL actually changed: a build of
a few seconds after a patch change is suspicious.

## Next steps, in priority order

The order is set by the project owner:

1. **Make the installer route work**: clone the repo, run the scripts, SOLIDWORKS works.
2. **Make the core functions work**: the UI and the everyday modelling tools, without bugs.
3. **3DEXPERIENCE**: a major requirement.
4. **Other functions and bug checking**: Simulation, add-ins, everything else, and a broad bug hunt.

### 1. Installer route: done, needs a run on real Arch

`./install.sh SolidWorksSetup2026.exe` works on Fedora 45 from a fresh prefix (see FIXES.md for what it
takes: the Installation Manager driven over DevTools, explicit `ADDLOCAL`, Property-table paths). Left:

- Run it once on a real Arch machine (only the package list and the Wine build were checked, in a container).
- Activation from the installer route has not been done (the licence owner decides when to use an
  activation); the copy route activated fine, so no problem is expected.
- Toolbox standards: `SldToolboxUpdater` skips them ("No standards selected"); find the properties the
  Installation Manager passes (its log records install steps only when it installs, so run sldIM with
  "Install" once in a throw-away prefix with `SWL_KEEP_MSI_LOG`-style logging, or read `swinst.dll`).
- Add-ins: `scripts/03b-install-from-media.sh <media> flow plastics cam exchange` installs them (they need
  `SWFOUND=1`, their own `INSTALLDIR` and continue-on-error on SwInst actions, all set by 03b); Flow and
  Plastics load in SOLIDWORKS. Open: CAM (SQLite engine / `cwwrapper.dll` RegAsm exit 100),
  Marketplace (msiexec 1627), and **Simulation/Motion not registered** (`cosworks.dll` crashes in
  `sldanimateu.dll` when registered outside SOLIDWORKS; compare with the copy route's registry, which
  has the registration from Windows). Table in STATUS.md.
- sldIM crashed once mid-download (32-bit NULL read); the retry loop covers it. If it recurs, run with
  `+loaddll,+seh` to map the address.

Tools added for driving things without the mouse: `tests/cdp.py` (WebView2 pages over DevTools; set
`SWL_WEBVIEW2_DEBUG_PORT` before the program starts), `tests/native/dlgctl.c` (Win32 dialogs: list,
click by text, combo boxes, menus, posted clicks), `tests/dotnet/apisig.cs` (API signatures and enum
values from the interop assemblies, compiled with the prefix's `csc.exe`). Note: `CreateObject
("SldWorks.Application")` starts a new SOLIDWORKS when none is registered, so never poll with it while
SOLIDWORKS is still starting.

### 2. Core functions

#### 2a. Fast clicks on ribbon buttons are swallowed (investigation in progress)

Symptom: a ~50 ms click on a CommandManager (ribbon) button sometimes does nothing; a normal click works.

Found so far:
- With `WINEDEBUG=+mousebtn` (patches 0011 + 0015), the button-down and button-up of a swallowed click
  **never appear** in the trace. At that moment SOLIDWORKS queries `GetKeyState(VK_LBUTTON)` and gets
  "not pressed".
- The ribbon tooltip appears to be involved. X11 had the tooltip mapped (553×450 px) while Wine's
  `winlist` showed only the main SOLIDWORKS window as visible. The tooltip's X window carried a NORMAL
  `_NET_WM_WINDOW_TYPE`. By Wine's rules it should be unmanaged (override-redirect); whether it really
  was had not been checked yet.
- Open question: does the click reach XWayland at all, and which X window gets it?
  `tests/xi2watch.py` answers that. It prints raw XInput2 button events with the X window under the
  pointer. Its first version saw nothing because XInput2 needs a version query first. That is fixed in
  the committed version but **not re-run yet**.
- Don't use `+relay` for this: it slows SOLIDWORKS so much that the bug disappears.

Next: run `tests/xi2watch.py 10` during a fast click with the tooltip showing. If X gets the click but Wine
doesn't, look at which X window receives it (the tooltip's X window?) and how winex11 routes events for
that window. If X doesn't get it, look at KWin/XWayland. Related: the mouse capture sometimes stays stuck
on `swCmdMgr`; it may be the same root cause.

#### 2b. Black background behind the right-click shortcut menu

Reported by the user. Probably the same family as patches 0005/0006: a layered or owner-drawn popup that
expects the parent or DWM to paint the background. Check its window styles (`WS_EX_LAYERED`,
`UpdateLayeredWindow` and per-pixel alpha, `WS_EX_TRANSPARENT`) with `tests/native/winlist.c` and
`tests/native/winat.c`.

#### 2c. Menu bar shows a cropped second copy of the ribbon

Reported by the user. Likely a surface or invalidation bug (compare patch 0008, the cross-process child
surface).

#### 2d. Cuts involving revolved bodies (top modelling bug)

Revolved cuts, and any cut into a revolved body, fail with "Operation failed due to geometric
condition", from the API and the UI alike; extruded-on-extruded cuts and all bosses work. The case table,
what was ruled out (Wine's CRT math, leftover state) and next ideas are in STATUS.md. Minimal repro: a
disk revolved from a 40×10 mm rectangle on the Front plane, then a revolved cut of a small rectangle across
its rim. The other sweep failures of 2026-12-02 were script errors and are fixed (STATUS.md).

Then extend `tests/api/feature_sweep.vbs` to the remaining sketch and feature tools (the goal is every
sketch and feature tool working). `CmdOK` in the sweep runs any feature command the way a click does.

### 3. 3DEXPERIENCE (major requirement, not started)

SOLIDWORKS connected to the 3DEXPERIENCE platform (versioning/PDM through 3DEXPERIENCE). Install it on
Windows or from media, then see what fails under Wine. Expect WebView2/CEF sign-in pages (patch 0008 and
the WebView2 policy in `config/wine-tweaks.reg` are the starting points) and the 3DEXPERIENCE launcher
service.

### 4. Other functions and bug checking

#### 4a. Simulation: "New Study" crashes SOLIDWORKS

Reported by the user, not investigated. Reproduce with `SWL_DEBUG=1 bin/solidworks`, open a part,
Simulation tab > New Study. Look in the log for the faulting module (`+seh`), then for a missing DLL,
runtime or COM registration (`scripts/extract_registry.py` rebuilds COM registrations from the Windows
hives: check that the Simulation add-in's classes are among them).

#### 4b. Per-document windows

Ctrl+Tab, Alt+Tab and one taskbar entry per open document, as on Windows. Not started.

#### 4c. Broad bug check

Go through the rest of the UI and add-ins (Toolbox, eDrawings, drawings and detailing, motion study,
PDM/sign-in dialogs). Record each problem in [STATUS.md](STATUS.md) with steps to reproduce.

## Practical notes

- The Windows partitions are flagged dirty by Windows, so Linux can only mount them read-only:
  `udisksctl mount -b <dev> -o ro`. That is all the scripts need. Refer to drives by label: NVMe
  numbering changes between boots.
- The Student licence refuses to run in VMs, which is why this project uses Wine, not a VM.
- The licence is activated in the development prefix. Deactivate it before rebuilding that prefix.
- Never commit anything from `$SWL_DATA/reg/` or MSI logs: they contain the serial number
  (`scripts/03b` deletes full MSI logs and keeps only a summary for that reason).
