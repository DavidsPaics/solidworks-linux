# Status

Last updated 2026-12-08, from the state of the work on 2026-12-02. For what to do next, see [HANDOFF.md](HANDOFF.md).

## Test system

| | |
|---|---|
| OS | Arch Linux, KDE Plasma 6 (Wayland; SOLIDWORKS runs through XWayland) |
| GPU | AMD Radeon RX 9060 XT, Mesa radeonsi |
| Displays | multi-monitor with fractional scaling (the launcher matches Wine's DPI to `Xft.dpi`) |
| SOLIDWORKS | 2026 SP4.1, Student edition, standalone serial-number licence, activated in the Wine prefix |
| Wine | `wine-11.23` + `wine/patches/0001`–`0015` |
| Install route | copy of the Windows install (`scripts/01` + `04`). The media route (`scripts/03b`) is not fully verified yet |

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
`tests/run-api-sweep.sh`. Result on 2026-12-02: **52 pass, 4 fail**.

Passing:
- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point arc,
  ellipse, polygon, slot, point, text, sketch fillet, sketch chamfer
- features: extruded boss, extruded cut, fillet, chamfer, simple hole, shell, draft, revolved boss,
  linear pattern, sweep, offset plane, loft, helix, extruded sketch text
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW
- assemblies: new, insert two components, save, export STEP

Failing when scripted (not yet investigated):
- dome
- revolved cut: the command works from the UI, so this may be the script
- cut through all
- sheet metal: base flange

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
| Media install (`scripts/03b`) | Runs to completion with patch 0014. Not yet confirmed that SOLIDWORKS then starts and activates |
