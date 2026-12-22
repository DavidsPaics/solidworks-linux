# Status

Last updated 2026-12-22. The patch series now runs through `0063`; the entries below are dated as they
were verified. Open investigations and the roadmap: [DEVELOPMENT.md](DEVELOPMENT.md).

## Test systems

| | Installer route (2026-12-09) | Copy route (2026-12-02) |
|---|---|---|
| OS | Fedora 45, KDE Plasma 6 (Wayland, XWayland) | Arch Linux, KDE Plasma 6 (Wayland, XWayland) |
| GPU | Intel Arrow Lake iGPU (Mesa iris) + NVIDIA RTX 5070 Laptop (kept asleep) | AMD Radeon RX 9060 XT (Mesa radeonsi) |
| Display | 2048×1280 at 120 dpi | multi-monitor, fractional scaling |
| SOLIDWORKS | 2026 SP5.4 Student, installed with `install.sh`, not yet activated (grace period) | 2026 SP4.1 Student, copied from Windows, activated |
| Wine | `wine-11.23` + `wine/patches/0001`–`0063` | `wine-11.23` + `0001`–`0015` (not retested with the later patches) |

The Arch package list of `scripts/00-install-deps.sh` and the Wine build were also checked in an Arch
Linux container.

## Summary

| Area | State |
|---|---|
| Start SOLIDWORKS without visual bugs | Works, apart from the UI problems listed below |
| Open, view and model parts (sketch, extrude, revolve, sweep, loft, patterns, sheet metal) | Works |
| Save SLDPRT and export (STEP, IGES, Parasolid, STL, PDF, DWG, …) to the Linux file system | Works (rechecked 2026-12-22: PDF, STEP and STL from a part are valid; SOLIDWORKS names the STL `.STL` even when asked for `.stl`, which is a different file name on Linux) |
| Open and Save As dialogs | Work. They stay above the main window and get the focus back after alt-tab (patches 0037, 0038). The Open dialog has SOLIDWORKS' own controls: Quick Filter, Mode, Configuration, Display State, References (patch 0058). Save As has its options too: Save as copy and continue, and Save as copy and open, were checked by saving copies; prefix, suffix and Advanced show but were not tried (patch 0059). Both dialogs follow the desktop's light or dark setting (patch 0060) |
| Measure tool | Works: the expand button shows the selection list and results (patches 0041, 0042). Minimizing it with the title bar button no longer hides it for good (0039, 0040) |
| Large assemblies | Works (tested with the ShellEco car assembly, copy route) |
| Drawings | Works |
| RealView | Works (needs the GPU identity the launcher sets, see [FIXES.md](FIXES.md)) |
| Simulation, Toolbox, Flow Simulation, Plastics | Work or load (see Add-ins) |
| 3DEXPERIENCE | Sign-in page opens in SOLIDWORKS (2026-12-22); signing in and the PDM connector are not tested (needs a platform account) |
| Per-document windows (Ctrl+Tab, Alt+Tab, one taskbar entry each) | Not done |

## API feature sweep

`tests/api/feature_sweep.vbs` drives the running SOLIDWORKS through COM. Build Wine with patch
0019, start SOLIDWORKS with `bin/solidworks`, and wait for its main window before running
`tests/run-api-sweep.sh [output parent]` in the same Wine prefix. Each run prints the path to its own directory with
`sweep-results.txt` and the saved and exported files. Only one sweep can run per Wine prefix
because it temporarily changes application preferences. Media installation and Installation Manager
downloads use the same prefix lock. The runner exits with status 1 when
checks fail and 2 when the sweep cannot complete. On error the sweep attempts to close its test
documents and restore the original preferences. Use a fresh output directory when invoking the
script directly. Existing reports and export files are preserved. On the installer-route install (2026-12-09, Intel),
all 59 checks passed.

Passing:
- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point arc,
  ellipse, polygon, slot, point, text, sketch fillet, sketch chamfer
- features: extruded boss, extruded cut, cut through all, fillet, chamfer, simple hole, shell, draft,
  dome, revolved boss, revolved cut, mirror, reference axis, circular pattern, linear pattern, sweep,
  offset plane, loft, helix, extruded sketch text, sheet-metal base flange
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW; View Palette thumbnails (patches 0035, 0036; before them it showed only the view names)
- drawings: Smart Dimension on view edges and sheet sketch lines (2026-12-22): the preview follows the cursor and the text lands at the click. An earlier report that it landed at the window corner came from the test pointer's jumps; see DEVELOPMENT.md
- text entry (2026-12-22): Modify box, renaming in the feature tree (F2, slow double-click, Esc) and Save As behave as on Windows: name filled in and selected, Ctrl+A, Ctrl+Left/Right, Ctrl+Backspace (patches 0052 to 0055)
- assemblies: new, insert two components, save, export STEP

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
- 2π was written as `6.283185307`. A "full" revolve with that angle stops about 1e-8 rad short of
  360°, which leaves a gap below Parasolid's tolerance at the sketch plane. Every cut that crossed that
  gap failed with "Operation failed due to geometric condition", which looked like a Wine bug in
  revolved cuts (see below). The sweep now uses 2π to full precision, and `tests/api/seam_cut.vbs`
  shows the difference.
- The circular-pattern axis was the Z axis instead of the disk's Y axis. This was hidden while the cut
  before it failed.

### Resolved: "cuts involving revolved bodies fail"

From 2026-12-02 to 2026-12-09 revolved cuts, and cuts into revolved parts, were listed here as a Wine
bug. The cause was the truncated 2π in the test scripts (above): the API-made disks had a tiny gap at
their seam, and only cuts through that gap failed. With 2π at full precision all
cases work. Ruled out along the way, which is still useful to know: Wine's C and C++ runtimes, the FP
control state that Parasolid sees, CPU feature reporting, thread count, timing calls, and heap
contents. Tools from that investigation: `tests/dotnet/booltest.cs` (Parasolid booleans through
`Body2.Operations2`) and the gdb notes in [DEVELOPMENT.md](DEVELOPMENT.md).

## Add-ins (installer route, 2026-12-09)

The installer includes Flow Simulation and Plastics by default since 2026-12-22 (tested with mocked
packages; the packages themselves were installed by name on 2026-12-09, not yet in a full fresh install).
`scripts/swregister.py` (run by 03b) redoes SOLIDWORKS' COM registrations: regsvr32, RegAsm (64-bit,
and 32-bit for x86-only assemblies), type libraries (the MSI registered them for win32 only) and
Simulation's add-in entry. 104 of 115 registrations succeed; log in `$SWL_DATA/logs/swregister.log`.

*Tools > Add-ins* lists the same Premium add-ins as the registry of a Windows installation, each once. On
2026-12-22 all twelve were switched on together in that dialog and loaded. Loading is not a test of
every function; the table says what was used.

| Add-in | Install | In SOLIDWORKS |
|---|---|---|
| Simulation | (core) | works: loads at startup; a static study (material, fixture, force) meshes, solves and reports stresses, through the API (`tests/dotnet/simtest.cs`) and through the UI (Run This Study, patch 0047) |
| Motion, Routing, FeatureWorks, MBD, Utilities, Toolbox Utilities, CircuitWorks | (core) | load (not used yet) |
| Toolbox Library | (core) | works: 19 standards installed (1,844 parts in `C:\SOLIDWORKS Data\browser`); Toolbox parts open |
| Flow Simulation | yes | loads (not used yet) |
| Plastics | yes | loads (not used yet) |
| TolAnalyst, ScanTo3D, Design Checker, Autotrace, Presentation Manager | (core) | load |
| Costing, Green analysis | (core) | registered, load not confirmed |
| CAM | yes | no: "SOLIDWORKS CAM detected an issue with SQLite Database Engine". Its add-in asks for class `{6015E885-0B0D-11D6-A982-00062999E55F}`; `cwapiu.dll` registers a year-versioned `{6015E885-0B0D-11D6-2012-2018CE99E55F}` instead |
| 3DEXPERIENCE Exchange | yes | registered, not tested |
| 3DEXPERIENCE Marketplace | no (msiexec 1627) | — |

Notes: `LoadAddIn` on an add-in that is already loaded unloads it here (on Windows it returns 2);
right after startup the first `LoadAddIn` can fail (−1) until SOLIDWORKS has finished starting.

## Known problems

| Problem | State |
|---|---|
| Fast clicks on ribbon (CommandManager) buttons are sometimes ignored: a ~50 ms click does nothing, a normal one works | Seen on the Arch/AMD desktop (copy route). Not reproduced on the Fedora/Intel laptop (installer route, 2026-12-09): 38 of 38 50 ms clicks on Mass Properties worked, with and without the ribbon tooltip showing. Nor on 2026-12-22: 32 of 32 clicks of 8 to 50 ms worked, most of them right as the pointer arrived, 14 of 14 while the tooltip appeared, and 12 of 12 quick changes between two tabs. Notes in [DEVELOPMENT.md](DEVELOPMENT.md) |
| Mouse capture occasionally stays stuck on the CommandManager (`swCmdMgr`) | Open; possibly the same root cause as above |
| The menu bar (File, Edit, …) sometimes shows a cropped second copy of the ribbon | Seen on the Arch/AMD desktop. Not reproduced on the Fedora/Intel laptop (File and View menus) |
| Simulation: New Study crashed SOLIDWORKS (2026-12-02 copy route; 2026-12-22 installer route, fault module `mshtml:00053f15`) | Fixed by patch 0044: New Study opens the Study PropertyManager, and OK creates the study and its tree (2026-12-22). The Material dialog works: the first selection shows the properties (patch 0046), and switching tabs repaints correctly. Run This Study hung SOLIDWORKS for good. Fixed by patch 0047: the mesh progress and solver windows show, and the stress plot appears in about 6 s for the test plate (2026-12-22). Results: plots, Probe (with its chart), Animate and Save as AVI work. The numbers check out against beam theory: the 120 × 75 × 30 mm test plate in AISI 1020, fixed at one end with 1000 N spread over a face, deflects 6.785e-3 mm. Euler-Bernoulli gives 6.40e-3 mm, plus 0.42e-3 mm shear deformation, about 6.82e-3 mm in total. The root bending stress is about 5.3 MPa. Save As while an animation played killed SOLIDWORKS (GLX `BadAccess`), fixed by patch 0048. Save as AVI: fixed by patches 0049 ("Write Error" with the default compressor) and 0050 (black video); checked by looking at the frames. Earlier notes called it working because the files had the right size; those videos were black. Open: twice, the first run in a new Animation PropertyManager wrote nothing and only Stop was enabled; not seen in two first runs since. The black bar under the Material dialog's search box is fixed by patch 0057 |
| "Use Performance Pipeline 2020" showed an empty graphics area (black on AMD) | Fixed on Intel by patch 0062 (2026-12-22) and turned on by the launcher. Mesa's software driver has the same gap in its formats, so AMD probably had the same cause, but the fix has not been tried there. If the graphics area stays empty, start once with `SWL_PERF_PIPELINE=0` |
| After monitors sleep or disconnect, SOLIDWORKS windows can vanish or land off-screen | Mitigated by patch 0013; the black, "minimized" main window after the screen turns off is fixed by patch 0034. `bin/sw-recover` brings windows back. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| A sketch looked like it kept its old proportions after its dimensions were changed with Smart Dimension and the Modify box (a 2:1 rectangle drawn about 3:4; seen once on the Fedora/Intel laptop) | Not reproduced on 2026-12-22: Modify box (Enter, green check, spin arrows), the inline Instant2D box, on-screen numeric input (with Tab) and the Dimension PropertyManager all updated the geometry within 0.05–1 s, also after a short suspend and a screen-off cycle. The black window fixed by patch 0034 is one way a stale picture could stay on screen. See DEVELOPMENT.md |
| After a long screen lock followed by a suspend, sketch dimensions could no longer be picked (no hover highlight, double-click did nothing) while sketch lines still could | Seen once (2026-12-22); a restart cleared it. Not reproduced with a short suspend, a screen-off cycle, minimize/restore or a refresh-rate change |
| Installation Manager crashed once at ~65 % of the download | Not reproduced; `scripts/03a` retries and the download resumes |
| SOLIDWORKS 2026 starts in the Simplified Interface | Expected (new default); "Simplified Interface" in the status bar switches. Registry: `HKCU\Software\SolidWorks\SOLIDWORKS 2026\General\Use Simplified Interface` |
| Dome PropertyManager shows no live preview (the dome is created correctly on OK) | Not reproduced on the Fedora/Intel laptop (2026-12-22): the preview is drawn as a translucent yellow surface (alpha 0.6) over the selected face. Seen face-on it only tints the cyan selection green, which can look like no preview; from the side the bulge shows. The OpenGL calls (logged with an import-table probe) are the same as for any other preview |
| Shading of cylinders shows dark and light streaks | Fixed by the new renderer (patch 0062). The older one, `SWL_PERF_PIPELINE=0`, still shows them |
| Toolbox updater (`sldtoolboxupdater.exe`) never exits under Wine | After unpacking it spins in a WPF window that is never shown; `scripts/03b` runs it with a watchdog and stops it once its output is complete |
| The whole OS froze once while an API test ran (2026-12-09) | Cause unknown; the system log shows nothing from Wine or the GPU drivers. Not seen again |
