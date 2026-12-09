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
`tests/run-api-sweep.sh`. Results: **51 pass, 5 fail** on the fresh installer-route install (2026-12-09,
Intel); 52 pass, 4 fail on the copy route (2026-12-02, AMD).

Passing:
- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point arc,
  ellipse, polygon, slot, point, text, sketch fillet, sketch chamfer
- features: extruded boss, extruded cut, fillet, chamfer, simple hole, shell, draft, revolved boss,
  linear pattern, sweep, offset plane, loft, helix, extruded sketch text
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW
- assemblies: new, insert two components, save, export STEP

Failing when scripted:
- simple hole: the sweep calls `ModelDoc2.SimpleHole2`, which no longer creates anything;
  `FeatureManager.SimpleHole2` works (checked by hand, the sweep still needs changing)
- dome: `ModelDoc2.InsertDome` with a planar face selected creates nothing (no error, no message);
  not the Simplified Interface (checked with the full interface too)
- sheet metal: base flange, also with a `CustomBendAllowance` object from `CreateCustomBendAllowance`
- revolved cut, cut through all: not investigated yet

Whether these fail on Windows too with the same calls has not been checked: the UI equivalents should
be tried first.

The sweep cannot cover API calls that need typed arrays or ByRef numbers from VBScript (splines, mates,
SaveAs with error codes). Those were checked by hand in the UI.

## Known problems

| Problem | State |
|---|---|
| **Fast clicks on ribbon (CommandManager) buttons are sometimes ignored.** A click of ~50 ms is swallowed; a normal-length click works | Being traced when work stopped. Notes in [HANDOFF.md](HANDOFF.md) |
| Mouse capture occasionally stays stuck on the CommandManager (`swCmdMgr`) | Open; possibly the same root cause as above |
| **Black background behind the right-click shortcut menu** (the context toolbar/menu shown on right-click) | Reported by the user, not investigated |
| The menu bar (File, Edit, …) sometimes shows a cropped second copy of the ribbon | Reported by the user, not investigated |
| **Simulation: clicking New Study crashes SOLIDWORKS** | Reported by the user, not investigated. Blocks all Simulation use |
| "Use Performance Pipeline 2020" renders a black viewport | Worked around: the launcher keeps it off |
| After monitors sleep or disconnect, SOLIDWORKS windows can vanish or land off-screen | Mitigated by patch 0013; `bin/sw-recover` brings windows back. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| Installer route (`install.sh`) | **Works** on Fedora 45: download with the Installation Manager, install, start, API. Arch: dependencies and Wine build checked in a container only |
| Installation Manager crashed once at ~65 % of the download | Not reproduced; `scripts/03a` retries and the download resumes |
| SOLIDWORKS 2026 starts in the Simplified Interface | Expected (new default); "Simplified Interface" in the status bar switches. Registry: `HKCU\Software\SolidWorks\SOLIDWORKS 2026\General\Use Simplified Interface` |
| Toolbox standards are not installed by the installer route | `SldToolboxUpdater` reads which standards to install from properties the Installation Manager passes; not done yet |
| The whole OS hard-froze once (2026-12-09 00:38) while an API test ran | Cause unknown: the journal ends with the laptop switching to battery and the firmware to low-power mode, nothing from Wine or the GPU drivers. Not seen again |
