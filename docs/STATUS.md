# Status

Last updated 2026-12-09. For what to do next, see [HANDOFF.md](HANDOFF.md).

## Test systems

| | Installer route (2026-12-09) | Copy route (2026-12-02) |
|---|---|---|
| OS | Fedora 45, KDE Plasma 6 (Wayland, XWayland) | Arch Linux, KDE Plasma 6 (Wayland, XWayland) |
| GPU | Intel Arrow Lake iGPU (Mesa iris) + NVIDIA RTX 5070 Laptop (kept asleep) | AMD Radeon RX 9060 XT (Mesa radeonsi) |
| Display | 2048×1280 at 120 dpi | multi-monitor, fractional scaling |
| SOLIDWORKS | 2026 SP5.4 Student, installed with `install.sh`, not yet activated (grace period) | 2026 SP4.1 Student, copied from Windows, activated |
| Wine | `wine-11.23` + `wine/patches/0001`–`0015` | same |

The Arch package list of `scripts/00-install-deps.sh` and the Wine build were also checked in an Arch
Linux container.

## Current priorities

Set by the project owner; details in [HANDOFF.md](HANDOFF.md):

1. **Installer route**: clone the repo, run the scripts (installing from media), SOLIDWORKS works.
2. **Core functions**: the UI and the everyday modelling tools, without bugs.
3. **3DEXPERIENCE**: a major requirement.
4. **Other functions and bug checking**: Simulation, add-ins, everything else.

## Goals, in the original priority order

| # | Goal | State |
|---|---|---|
| 1 | Start SOLIDWORKS with no visual bugs (no model open) | **Works**, with the open UI bugs listed below |
| 2 | Open and view a simple part | **Works** |
| 3 | Save SLDPRT and export (STEP, …) to the Linux file system | **Works** (see the sweep below) |
| 4 | Model a simple part: sketch, extrude, revolve, sweep | **Works** |
| 5 | Open a large assembly (`main.SLDASM` of the ShellEco car) | **Works** |
| 6 | RealView | **Works** (needs the GPU identity set by the launcher: see [FIXES.md](FIXES.md)) |
| 7 | 3DEXPERIENCE versioning | **Not started. A major requirement**: listed last only because 3DEXPERIENCE was not yet installed on the Windows side when work began |

Asked for later:
- every sketch and feature tool working (the API sweep covers most; see below),
- Ctrl+Tab, Alt+Tab and one taskbar entry per open document, as on Windows (**not started**),
- a one-step flow: clone the repo, let a script run the SOLIDWORKS installer (or copy an install),
  and it works. NTFS drives may hold the bulky data (**partly done**: `scripts/03b-install-from-media.sh`).

## API feature sweep

`tests/api/feature_sweep.vbs` drives the running SOLIDWORKS through COM. Run it with
`tests/run-api-sweep.sh`. Result on the installer-route install (2026-12-09, Intel): **54 pass, 2 fail**.

Passing:
- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point arc,
  ellipse, polygon, slot, point, text, sketch fillet, sketch chamfer
- features: extruded boss, extruded cut, fillet, chamfer, simple hole, shell, draft, dome, revolved boss,
  mirror, reference axis, circular pattern, linear pattern, sweep, offset plane, loft, helix,
  extruded sketch text, sheet-metal base flange
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW
- assemblies: new, insert two components, save, export STEP

Failing: **revolved cut** and **cut through all** (on the revolved disk). Not a scripting problem: see
"Cuts involving revolved bodies" below.

What was wrong in the script and is fixed (2026-12-09):
- `ModelDoc2.SimpleHole2` and `ModelDoc2.InsertDome` (old one-call methods) create nothing in 2026:
  the sweep uses `FeatureManager.SimpleHole2`, and runs Dome and Base Flange the way a click does
  (`RunCommand` + PropertyManager OK). `InsertSheetMetalBaseFlange2` also returns nothing, with or
  without a `CustomBendAllowance`; the command works.
- `FeatureCut4`'s 2nd argument is "flip side to cut", the 3rd the direction: cuts from a plane that
  lies on a face of the body need `Dir=True` to go into it.
- SOLIDWORKS 2026 turns the view normal to each new sketch by default, and `SelectByID2` picks along
  the view direction, so later face picks by coordinates missed. The sweep turns
  `swAutoNormalToSketchMode` off while it runs.

### Cuts involving revolved bodies fail ("Operation failed due to geometric condition")

Found 2026-12-09; probably a Wine problem, cause not known yet:

| Case | Result |
|---|---|
| extruded cut into an extruded body (from a face, a plane on a face, a mid plane; blind, through all) | works |
| revolved boss, also merging into an existing revolved body | works |
| revolved cut into a revolved disk (any angle: 86°, 180°, 355°, 360°) | fails |
| revolved cut into an extruded disk of the same shape | fails |
| extruded cut (blind or through all, either direction) into a revolved disk | fails |

The same happens from the UI (Cut-Revolve PropertyManager → OK shows "Rebuild Errors: Operation failed
due to geometric condition"), so it is not the API. The geometry is valid (the disk's volume is exactly
πr²h). More cases (2026-12-09, later):

| Case | Result |
|---|---|
| revolved cut, profile and axis on the Front, Right or Top plane | fails on all three |
| extruded cut into a disk revolved from the **Front** plane | fails |
| the same cut into the same disk revolved from the **Right** plane (also when the cut crosses that disk's seam) | **works** |

Ruled out:
- Wine's C runtime math: SOLIDWORKS run with Microsoft's `ucrtbase.dll` (verified mapped in the process)
  still fails the revolved cuts.
- Threads: SOLIDWORKS pinned to one CPU (`taskset -c 0`) still fails.
- The x87 control word: Wine starts threads with `0x27F`, as Windows does.
- Leftover state: fails right after a restart.

The plane dependence (Front-plane sketches have an identity transform, so many coordinates are exactly
zero) suggests an exact-zero / signed-zero or tolerance edge case somewhere below Parasolid. Next ideas:
compare `pskernel.dll`'s imports from Wine's builtin DLLs other than the CRT (kernel32/ntdll
interlocked, `RtlUnwind`/SEH in error recovery: Parasolid signals failures through its own exception
handling), run with `WINEDEBUG=+seh` restricted to the failing call, and compare with Windows.

## Add-ins (installer route, 2026-12-09)

`scripts/03b-install-from-media.sh <media> flow plastics cam exchange` installs the add-ins, and
`scripts/swregister.py` (run by 03b) redoes SOLIDWORKS' COM registrations: regsvr32, RegAsm (64-bit,
and 32-bit for x86-only assemblies), type libraries (the MSI registered them for win32 only), and the
add-in entries SOLIDWORKS normally gets from the Installation Manager (Simulation, Motion, Toolbox
Library). 104 of 115 registrations succeed; log in `$SWL_DATA/logs/swregister.log`.

| Add-in | Install | In SOLIDWORKS |
|---|---|---|
| **Simulation** | (core) | **works**: loads at startup; a static study (material, fixture, force) meshes, solves and reports stresses (`tests/dotnet/simtest.cs`) |
| Motion | (core) | loads (not used yet) |
| Toolbox Library | (core) | **works**: 19 standards installed (1,844 parts in `C:\SOLIDWORKS Data\browser`); Toolbox parts open |
| Flow Simulation | yes | loads (not used yet) |
| Plastics | yes | loads (not used yet) |
| TolAnalyst, ScanTo3D, Autotrace, Presentation Manager | (core) | load |
| Costing, Design Checker, Green analysis | (core) | registered, load not confirmed |
| CAM | yes | **no**: "SOLIDWORKS CAM detected an issue with SQLite Database Engine". Its add-in asks for class `{6015E885-0B0D-11D6-A982-00062999E55F}`; `cwapiu.dll` registers a year-versioned `{6015E885-0B0D-11D6-2012-2018CE99E55F}` instead |
| 3DEXPERIENCE Exchange | yes | registered, not tested |
| 3DEXPERIENCE Marketplace | **no** (msiexec 1627) | — |

Notes: `LoadAddIn` on an add-in that is already loaded unloads it here (on Windows it returns 2);
right after startup the first `LoadAddIn` can fail (−1) until SOLIDWORKS has finished starting.

## Known problems

| Problem | State |
|---|---|
| **Fast clicks on ribbon (CommandManager) buttons are sometimes ignored.** A click of ~50 ms is swallowed; a normal-length click works | Being traced when work stopped. Notes in [HANDOFF.md](HANDOFF.md) |
| Mouse capture occasionally stays stuck on the CommandManager (`swCmdMgr`) | Open; possibly the same root cause as above |
| **Black background behind the right-click shortcut menu** (the context toolbar/menu shown on right-click) | Reported by the user, not investigated |
| The menu bar (File, Edit, …) sometimes shows a cropped second copy of the ribbon | Reported by the user, not investigated |
| Simulation: clicking New Study crashed SOLIDWORKS (copy route, 2026-12-02) | On the installer route a study is created, meshed and solved through the API (2026-12-09); not yet tried from the UI |
| "Use Performance Pipeline 2020" renders a black viewport | Worked around: the launcher keeps it off |
| After monitors sleep or disconnect, SOLIDWORKS windows can vanish or land off-screen | Mitigated by patch 0013; `bin/sw-recover` brings windows back. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| Installer route (`install.sh`) | **Works** on Fedora 45: download with the Installation Manager, install, start, API. Arch: dependencies and Wine build checked in a container only |
| Installation Manager crashed once at ~65 % of the download | Not reproduced; `scripts/03a` retries and the download resumes |
| SOLIDWORKS 2026 starts in the Simplified Interface | Expected (new default); "Simplified Interface" in the status bar switches. Registry: `HKCU\Software\SolidWorks\SOLIDWORKS 2026\General\Use Simplified Interface` |
| Dome PropertyManager shows no live preview (the dome is created correctly on OK) | Not investigated |
| Shading of revolved faces shows dark/light bands (Intel iGPU) | Not investigated |
| Toolbox updater (`sldtoolboxupdater.exe`) never exits under Wine | After unpacking it spins in a WPF window that is never shown; `scripts/03b` runs it with a watchdog and stops it once its output is complete |
| The whole OS hard-froze once (2026-12-09 00:38) while an API test ran | Cause unknown: the journal ends with the laptop switching to battery and the firmware to low-power mode, nothing from Wine or the GPU drivers. Not seen again |
