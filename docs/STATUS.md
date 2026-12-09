# Status

Last updated 2026-12-09. Open investigations and the roadmap: [DEVELOPMENT.md](DEVELOPMENT.md).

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

## Summary

| Area | State |
|---|---|
| Start SOLIDWORKS without visual bugs | Works, apart from the UI problems listed below |
| Open, view and model parts (sketch, extrude, revolve, sweep, loft, patterns, sheet metal) | Works, except some cuts (below) |
| Save SLDPRT and export (STEP, IGES, Parasolid, STL, PDF, DWG, …) to the Linux file system | Works |
| Large assemblies | Works (tested with the ShellEco car assembly, copy route) |
| Drawings | Works |
| RealView | Works (needs the GPU identity the launcher sets, see [FIXES.md](FIXES.md)) |
| Simulation, Toolbox, Flow Simulation, Plastics | Work or load (see Add-ins) |
| 3DEXPERIENCE | Not tried yet |
| Per-document windows (Ctrl+Tab, Alt+Tab, one taskbar entry each) | Not done |

## API feature sweep

`tests/api/feature_sweep.vbs` drives the running SOLIDWORKS through COM. Run it with
`tests/run-api-sweep.sh`. Result on the installer-route install (2026-12-09, Intel): 54 pass, 2 fail.

Passing:
- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point arc,
  ellipse, polygon, slot, point, text, sketch fillet, sketch chamfer
- features: extruded boss, extruded cut, fillet, chamfer, simple hole, shell, draft, dome, revolved boss,
  mirror, reference axis, circular pattern, linear pattern, sweep, offset plane, loft, helix,
  extruded sketch text, sheet-metal base flange
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW
- assemblies: new, insert two components, save, export STEP

Failing: revolved cut and cut through all (on the revolved disk). Not a scripting problem: see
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

Found 2026-12-09; probably a Wine problem, cause not known yet. Revolved bodies are only the common
case: what matters is where the cut crosses the circular geometry (below).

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
| extruded cut into a disk revolved from the Front plane | fails |
| the same cut into the same disk revolved from the Right plane | works or fails depending on where the cut is (see below) |

What decides it (2026-12-09, `tests/dotnet/booltest.cs`, debug scripts in `$SWL_DATA/dbg/dbg29-31.vbs`):

- A cut fails when its tool crosses the half-plane z = 0, x > 0 (the 0°/360° seam of the disk's
  circular geometry): a rim cut at +X fails, the same cut at −X, at ±Z, or above z = 0 works; even a
  hole through the flat faces at x = 20 mm fails if it crosses z = 0, and works at z = ±10 mm.
- Parasolid itself rejects it: the feature calls `PK_BODY_boolean_2` (subtract), which returns
  success but result 21653 with no bodies (21650 when it works). Traced with gdb on the exported PK
  functions; all ~21,000 PK calls of the failing cut return 0, so the failure is inside the boolean.
- The same subtraction through `Body2.Operations2` (Parasolid's older KI interface) succeeds on the
  same bodies, also with tool faces exactly on the seam.

Ruled out:
- Wine's C runtime maths: Microsoft's `ucrtbase.dll` (verified mapped in the process) still fails.
- Wine's C++ runtime: Microsoft's `msvcp140`, `msvcp140_2`, `vcruntime140_1` still fail.
- Floating-point modes: MXCSR is 0x1F80 and the x87 control word 0x27F in all Windows threads.
- CPU features: `IsProcessorFeaturePresent` matches the CPU (AVX2, FMA reported).
- Threads: pinning to one CPU (`taskset -c 0`) still fails. Reporting one CPU to Windows code (an
  `LD_PRELOAD` shim for `sysconf`) makes SOLIDWORKS hang at the splash screen, so Parasolid's
  multi-threading could not be switched off this way.
- `longjmp`: Parasolid longjmps inside the failing boolean (2 per failed subtract); Wine's
  `RtlUnwindEx` restores rbx–r15, xmm6–15, MXCSR and the x87 control word from the jump buffer.
- Leftover state: fails right after a restart.

Next: decode `PK_BODY_boolean_o_t` (version 19, captured in the trace) and replay the boolean with
default options through a small add-in that calls `pskernel.dll` in-process; or turn Parasolid SMP
off (`PK_SESSION_set_smp`) from inside the process. Comparing with Windows on the same file would
settle whether it is Wine at all.

## Add-ins (installer route, 2026-12-09)

`scripts/03b-install-from-media.sh <media> flow plastics cam exchange` installs the add-ins, and
`scripts/swregister.py` (run by 03b) redoes SOLIDWORKS' COM registrations: regsvr32, RegAsm (64-bit,
and 32-bit for x86-only assemblies), type libraries (the MSI registered them for win32 only), and the
add-in entries SOLIDWORKS normally gets from the Installation Manager (Simulation, Motion, Toolbox
Library). 104 of 115 registrations succeed; log in `$SWL_DATA/logs/swregister.log`.

| Add-in | Install | In SOLIDWORKS |
|---|---|---|
| Simulation | (core) | works: loads at startup; a static study (material, fixture, force) meshes, solves and reports stresses (`tests/dotnet/simtest.cs`) |
| Motion | (core) | loads (not used yet) |
| Toolbox Library | (core) | works: 19 standards installed (1,844 parts in `C:\SOLIDWORKS Data\browser`); Toolbox parts open |
| Flow Simulation | yes | loads (not used yet) |
| Plastics | yes | loads (not used yet) |
| TolAnalyst, ScanTo3D, Autotrace, Presentation Manager | (core) | load |
| Costing, Design Checker, Green analysis | (core) | registered, load not confirmed |
| CAM | yes | no: "SOLIDWORKS CAM detected an issue with SQLite Database Engine". Its add-in asks for class `{6015E885-0B0D-11D6-A982-00062999E55F}`; `cwapiu.dll` registers a year-versioned `{6015E885-0B0D-11D6-2012-2018CE99E55F}` instead |
| 3DEXPERIENCE Exchange | yes | registered, not tested |
| 3DEXPERIENCE Marketplace | no (msiexec 1627) | — |

Notes: `LoadAddIn` on an add-in that is already loaded unloads it here (on Windows it returns 2);
right after startup the first `LoadAddIn` can fail (−1) until SOLIDWORKS has finished starting.

## Known problems

| Problem | State |
|---|---|
| Fast clicks on ribbon (CommandManager) buttons are sometimes ignored: a ~50 ms click does nothing, a normal one works | Partly traced, see [DEVELOPMENT.md](DEVELOPMENT.md) |
| Mouse capture occasionally stays stuck on the CommandManager (`swCmdMgr`) | Open; possibly the same root cause as above |
| Black background behind the right-click shortcut menu | Not investigated |
| The menu bar (File, Edit, …) sometimes shows a cropped second copy of the ribbon | Not investigated |
| Simulation: New Study crashed SOLIDWORKS on the copy route (2026-12-02) | On the installer route a study is created, meshed and solved through the API; not yet tried from the UI |
| "Use Performance Pipeline 2020" renders a black viewport | Worked around: the launcher keeps it off |
| After monitors sleep or disconnect, SOLIDWORKS windows can vanish or land off-screen | Mitigated by patch 0013; `bin/sw-recover` brings windows back. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| Installation Manager crashed once at ~65 % of the download | Not reproduced; `scripts/03a` retries and the download resumes |
| SOLIDWORKS 2026 starts in the Simplified Interface | Expected (new default); "Simplified Interface" in the status bar switches. Registry: `HKCU\Software\SolidWorks\SOLIDWORKS 2026\General\Use Simplified Interface` |
| Dome PropertyManager shows no live preview (the dome is created correctly on OK) | Not investigated |
| Shading of revolved faces shows dark/light bands (Intel iGPU) | Not investigated |
| Toolbox updater (`sldtoolboxupdater.exe`) never exits under Wine | After unpacking it spins in a WPF window that is never shown; `scripts/03b` runs it with a watchdog and stops it once its output is complete |
| The whole OS froze once while an API test ran (2026-12-09) | Cause unknown; the system log shows nothing from Wine or the GPU drivers. Not seen again |
