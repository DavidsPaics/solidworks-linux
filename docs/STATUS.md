# Status

What has been tested, on which system, and what doesn't work yet. Last updated 2026-12-23, with
the Wine patches in [FIXES.md](FIXES.md). Open investigations and plans are in [DEVELOPMENT.md](DEVELOPMENT.md).

## Test systems

| | Installer route (2026-12-09) | Copy route (2026-12-02) |
|---|---|---|
| OS | Fedora 45, KDE Plasma 6 (Wayland, XWayland) | Arch Linux, KDE Plasma 6 (Wayland, XWayland) |
| GPU | Intel Arrow Lake iGPU (Mesa iris) + NVIDIA RTX 5070 Laptop (kept asleep) | AMD Radeon RX 9060 XT (Mesa radeonsi) |
| Display | 2048×1280 at 120 dpi | multi-monitor, fractional scaling |
| SOLIDWORKS | 2026 SP5.4 Student, installed with `install.sh`, activated | 2026 SP4.1 Student, copied from Windows, activated |
| Wine | `wine-11.23` + `wine/patches/0001`–`0072` | `wine-11.23` + `0001`–`0015` (not retested with the later patches) |

The Arch package list of `scripts/00-install-deps.sh` and the Wine build were also checked in an Arch
Linux container.

## Summary

| Area | State |
|---|---|
| Starting SOLIDWORKS, main window, menus and ribbon | Works, apart from the [known problems](#known-problems) |
| Open, view and model parts (sketch, extrude, revolve, sweep, loft, patterns, sheet metal) | Works |
| Save SLDPRT and export (STEP, IGES, Parasolid, STL, PDF, DWG, …) to the Linux file system | Works (rechecked 2026-12-22: PDF, STEP and STL from a part are valid; SOLIDWORKS names the STL `.STL` even when asked for `.stl`, which is a different file name on Linux) |
| Open and Save As dialogs | Work. They stay above the main window and get the focus back after alt-tab (patches 0037, 0038). The Open dialog has SOLIDWORKS' own controls: Quick Filter, Mode, Configuration, Display State, References (patch 0058). Save As has its options too: Save as copy and continue, and Save as copy and open, were checked by saving copies; prefix, suffix and Advanced show but were not tried (patch 0059). Both dialogs follow the desktop's light or dark setting (patch 0060) |
| Measure tool | Works: the expand button shows the selection list and results (patches 0041, 0042). Minimizing it with the title bar button no longer hides it for good (0039, 0040) |
| Large assemblies | Works (tested with the ShellEco car assembly, copy route) |
| Drawings | Works |
| Graphics | Works with SOLIDWORKS' newer renderer ("Use Performance Pipeline 2020") since patch 0062 (checked on Intel and on an AMD Ryzen 5 5625U), and with the older one. RealView works; it needs the GPU identity the launcher sets, see [FIXES.md](FIXES.md) |
| Simulation, Toolbox, Flow Simulation, Plastics | Work or load, see [Add-ins](#add-ins-installer-route-2026-12-09) |
| 3DEXPERIENCE | Signing in works (Arch/AMD, 2026-12-23), and SOLIDWORKS starts afterwards since patch 0090. With patches 0102 to 0109, the PDM connector (Design with SOLIDWORKS, installed by the 3DEXPERIENCE Launcher) connects, MySession shows the structure, revisions and locks, and an assembly with 44 files opened from the platform twice in a row (Arch/AMD, 2026-12-24). `install.sh` offers to set it up; afterwards SOLIDWORKS connects by itself at a normal start. Saving to the platform, locking and new revisions are not tested |
| Several open documents | Each has its own entry in Alt+Tab and the taskbar on KDE Plasma, with a preview picture. On Windows, SOLIDWORKS has one entry for all. `SWL_DOCUMENT_WINDOWS=0` or `1` turns this off or on; other desktops are not tested ([#63](https://github.com/DavidsPaics/solidworks-linux/issues/63)) |

## Known problems

### Open

| Problem | What is known |
|---|---|
| SOLIDWORKS stayed in memory after it was closed | Seen twice on 2026-12-23. The second time the wineserver was in an endless loop, which patch 0089 fixes. The first time threads of .NET waited for each other, and nobody looked at the wineserver, so please report it if it happens again ([#52](https://github.com/DavidsPaics/solidworks-linux/issues/52)) |
| The menu bar sometimes shows a cropped second copy of the ribbon | Seen on the Arch/AMD computer. Not reproduced on the Fedora/Intel laptop, or on Arch/AMD on 2026-12-23 while switching documents, tabs and menus |
| A sketch kept its old proportions after its dimensions were changed (a 2:1 rectangle drawn about 3:4), or turned black but did not change until an edge was dragged | Reported by a user. Patch 0088 fixes one cause of wrong proportions, which happened with about one in ten first dimensions. The reported cases were never reproduced exactly, so please report it if you still see this ([#59](https://github.com/DavidsPaics/solidworks-linux/issues/59)) |
| Sketch dimensions could not be picked after a long screen lock and a suspend | Seen once (2026-12-22); restarting SOLIDWORKS helped. Not reproduced with a short suspend, with the screen turned off and on, by minimizing, or by changing the refresh rate |
| Simulation: the first Save as AVI in a new Animation PropertyManager wrote nothing | Seen twice, not in two later first runs. Press Stop, then Play again |
| The Installation Manager crashed at about 65 % of the download | Seen once. `scripts/03a` retries, and the download resumes |
| The whole computer froze during an API test (2026-12-09) | Seen once. The system log shows nothing from Wine or the GPU drivers |
| The Toolbox updater (`sldtoolboxupdater.exe`) never exits | It finishes its work, then waits in a window that is never shown. `scripts/03b` stops it once its output is complete |

### Not bugs

- SOLIDWORKS 2026 starts in the Simplified Interface. "Simplified Interface" in the status bar switches it
  (registry: `HKCU\Software\SolidWorks\SOLIDWORKS 2026\General\Use Simplified Interface`).
- The preview of a Dome is a translucent yellow surface. Seen face-on it only tints the selected face green,
  which can look like no preview.

### Fixed

| Problem | Fix |
|---|---|
| The first document of a session took 11 seconds to open, now 6 | Patches 0071, 0072 and 0077; the launcher removes icons that crashed sessions left behind |
| The first short click on a button did nothing, and the next right-click in the feature tree opened the menu of the window | Patch 0074 |
| Several menus opened on top of each other after a second right-click, and some stayed on the screen | Patch 0091 |
| The icons at the top of the Measure window were cut off | Patch 0092 |
| The mouse stopped working after a menu was closed, if SOLIDWORKS covered the whole screen | Patch 0093 |
| SOLIDWORKS could close without a message when a mouse was disconnected | Patch 0101 |
| The question "Save modified documents" had a button "See details" that showed nothing | Patches 0110 and 0111 |
| Escape did not close notices that only have an OK button | Patch 0114 |
| Notices were narrow and tall, and a long path made them wider than the screen | Patch 0116 |
| Hints in the status bar contained small boxes | Patch 0118 |
| The welcome window of the Design Checker had no links | Patch 0117 |
| The Learn Checks Wizard of the Design Checker did not learn any checks | Patch 0123 |
| A tooltip covered the menu of the unit system in the status bar | Patch 0124 |
| Crash in long sessions when SOLIDWORKS started the Design Checker | Patch 0122 |
| Compare Documents showed the document properties, but not the pages for features and geometry | Patch 0121 |
| Crash in *Tools > Defeature* with the silhouette method | Patch 0140 |
| The document window was too low and showed a title bar after Defeature | Patch 0141 |
| The shortcut bar (S key) had a white square after its last button | Patch 0142 |
| The names in the tree of Appearances, Scenes, and Decals had gray boxes behind them | Patch 0150 |
| On desktops without a compositor, menus and dialogs left copies of themselves in the model view | Patch 0151 |
| Without a visible panel, dialogs couldn't be moved by their title bar while SOLIDWORKS was maximized (X11) | Patch 0152 |
| The list of the *Appearances* button opened under the button's tooltip | Patches 0153, 0154 |
| Without a visible panel, the list of variables and functions after `=` opened behind the main window | Patch 0155 |
| Dimensions driven by an equation showed a red "S" instead of Σ | Patch 0156 |
| SOLIDWORKS closed without a message when Wine's desktop process had ended | Patch 0157 |
| The scroll bar of the Plane page, and other controls made with WPF, looked like Windows 95 | Patch 0158 |
| The text of a table cell vanished when the cell was opened for editing | Patch 0159 |
| Ctrl+A did nothing in tables such as *File > Properties > Custom* | Patch 0160 |
| Buttons were cut off after resizing *File > Properties* | Patch 0161 |
| Backspace, Space, Ctrl+A and Left did not work in the command search while its list was open | Patch 0162 |
| A letter that several menu entries share always ran the first one | Patch 0163 |
| The wrong menu entry stayed highlighted after a quick pointer movement | Patch 0164 |
| Submenus disappeared on the diagonal way into them | Patch 0165 |
| SOLIDWORKS hung in the macro editor when a parameter tip should appear | Patch 0166 |
| In forms of macros, Tab and Enter did not leave a text box, and selected text was not highlighted | Patch 0167 |
| Forms of macros ignored bold text, sizes, colors, alignment and the disabled look | Patch 0168 |
| In forms of macros, the arrow keys did not go to the next control | Patch 0169 |
| Closing the macro editor asked *Save changes to apc?* instead of naming the file | Patch 0170 |
| *Print3D* offered the paper printer as a 3D printer | Patch 0171 |
| Passing the pointer over an open list and pressing Esc or Tab changed the chosen entry, without telling SOLIDWORKS | Patch 0172 |
| Fields with a list: typed text was added to the old text, and could be ignored | Patch 0172 |
| Open and Save did not accept Linux paths such as `/home/user/part.sldprt` | Patch 0120 |
| The file dialog of DriveWorksXpress had an empty title bar | Patch 0112 |
| Part Reviewer lost the pictures of its buttons after the first click | Patch 0113 |
| SOLIDWORKS took 1.5 GB more memory than it needs | Patch 0125 keeps copies of the large libraries on the disk (about 1.7 GB) |
| Starting SOLIDWORKS took 44 seconds, now 29 | Patches 0126 to 0129; the launcher removes the icons of crashed sessions sooner |
| Windows without a position, such as File → Share, opened in the corner of the screen | Patch 0094 |
| The Measure and Add-Ins windows had an old-fashioned title bar instead of the desktop's | Patches 0075 and 0076 |
| File → Send To: the mail program said that the file does not exist | Patch 0078 |
| Draft Analysis left the part grey, and SOLIDWORKS could stop responding after it (Mesa drivers) | A Mesa option in `lib/common.sh` |
| Esc answered "Yes, No" questions with an answer that applications don't expect | Patch 0079 |
| SOLIDWORKS often ignored Esc and other keys after switching to another window and back | Patches 0095 and 0096 |
| The Modify box lost the keyboard after switching to another program and back | Patch 0099 |
| Programs that use the SOLIDWORKS API from outside were very slow | Patch 0097 |
| A dome on several faces got a rebuild error | Patch 0098 |
| Appearances couldn't be dragged onto the model | Patch 0100 |
| .NET windows, such as File → Share, drew a box instead of "-" | Patch 0080 and a font setting; `./update.sh` applies both |
| File → Share opened nothing on installations from before 10 December 2026 | `./update.sh` adds a missing .NET file |
| Web pages in the Task Pane were drawn over the other tabs | Patch 0081 |
| SOLIDWORKS CAM reported "an issue with SQLite Database Engine" | Patches 0083 and 0084 |
| SOLIDWORKS CAM: the simulation of a toolpath showed neither the tool nor the removed material | Patch 0085 |
| The panel of the 3DEXPERIENCE Marketplace stayed white | Patch 0086 |
| SOLIDWORKS Resources: the entry in "Subscription Services" had no text | Patch 0087 |
| The 3DEXPERIENCE Marketplace could not be installed (msiexec 1627) | Patch 0082 and a change in `scripts/03b` |
| Page Setup said "Invalid parameter." and had no paper sizes | Patch 0073 |
| SOLIDWORKS froze for good when a part file was dropped on an open part | Patch 0070 |
| Text was measured wider than it was drawn: gaps in values, labels off center, wrong underlines | Patches 0066 and 0067 |
| A black line beside the arrow of the large tooltips | Patch 0068 |
| Enter did nothing in the Animation Wizard | Patch 0069 |
| SOLIDWORKS sometimes froze for good while opening a document | Patch 0065 |
| Moving the mouse over a model kept one processor core busy | Patch 0064 more than halves the processor time |
| Threads and file descriptors piled up in a long session | Patch 0063 |
| "Use Performance Pipeline 2020" showed an empty graphics area | Patch 0062, checked on Intel and on an AMD Ryzen 5 5625U. `SWL_PERF_PIPELINE=0` turns the renderer off |
| Cylinders were shaded in light and dark streaks | The newer renderer (patch 0062). The older one still shows them |
| Windows vanished, landed off-screen or stayed black after the monitors slept or were disconnected | Patches 0013 and 0034. `bin/sw-recover` brings windows back, see [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| Simulation: New Study crashed SOLIDWORKS (`mshtml:00053f15`) | Patch 0044 |
| Simulation: Run This Study hung SOLIDWORKS | Patch 0047 |
| Simulation: Save As while an animation played ended SOLIDWORKS (GLX `BadAccess`) | Patch 0048 |
| Simulation: Save as AVI failed with "Write Error" or wrote a black video | Patches 0049 and 0050; the frames were checked by eye |
| Material dialog: the first selection showed no properties; black bar under the search box | Patches 0046 and 0057 |

## Add-ins (installer route, 2026-12-09)

The installer includes Flow Simulation and Plastics by default since 2026-12-22, and CAM and the
3DEXPERIENCE Marketplace since 2026-12-23. The default selection was tested with mocked packages; the
packages themselves were installed by name, not yet in a full fresh install.
`scripts/swregister.py` (run by 03b) redoes SOLIDWORKS' COM registrations: regsvr32, RegAsm (64-bit,
and 32-bit for x86-only assemblies), type libraries (the MSI registered them for win32 only) and
Simulation's add-in entry. On Arch with SP5.4 (2026-12-23) all 113 registrations of installed files
succeeded; log in `$SWL_DATA/logs/swregister.log`.

*Tools > Add-ins* lists the same Premium add-ins as the registry of a Windows installation, each once. On
2026-12-22 all twelve were switched on together in that dialog and loaded. Loading is not a test of
every function; the table says what was used.

| Add-in | Install | In SOLIDWORKS |
|---|---|---|
| Simulation | (core) | works: loads at startup; a static study (material, fixture, force) meshes, solves and reports stresses, through the API (`tests/dotnet/simtest.cs`) and through the UI (Run This Study, patch 0047) |
| Motion, Routing, FeatureWorks, MBD, Utilities, Toolbox Utilities, CircuitWorks | (core) | load (not used yet) |
| Toolbox Library | (core) | works: 19 standards installed (1,844 parts in `C:\SOLIDWORKS Data\browser`); Toolbox parts open |
| Flow Simulation | yes | works: the ball valve tutorial project meshes, solves on all cores (47 iterations in 2 s) and shows a pressure cut plot (2026-12-23) |
| Plastics | yes | loads (not used yet) |
| TolAnalyst, ScanTo3D, Design Checker, Autotrace, Presentation Manager | (core) | load |
| Costing, Sustainability | (core) | work: Costing estimates a milled part, Sustainability shows its four charts (2026-12-23) |
| CAM | yes | works since patches 0083 and 0084: in its milling example `mill2ax_1` it recognises five pockets and a hole group, plans 17 operations with tools from its database, generates the toolpaths and writes G-code; the Technology Database opens; the simulation shows the tool and the removed material since patch 0085 (2026-12-23). Turning and changing the database were not tried |
| 3DEXPERIENCE Exchange | yes | registered, not tested |
| 3DEXPERIENCE Marketplace | yes, since patch 0082 | loads, and its panel in the Task Pane works since patch 0086: it shows its update notice, and "Install Later" opens the 3DEXPERIENCE sign-in. Not tested while signed in (2026-12-23) |

Notes: `LoadAddIn` on an add-in that is already loaded unloads it here (on Windows it returns 2);
right after startup the first `LoadAddIn` can fail (−1) until SOLIDWORKS has finished starting.

## API feature sweep

`tests/api/feature_sweep.vbs` drives the running SOLIDWORKS through its COM API. On the installer-route
install all 59 checks passed (2026-12-09, Intel). To run it, start SOLIDWORKS with `bin/solidworks`, wait
for its main window, then run:

```bash
tests/run-api-sweep.sh [output parent]
```

It needs patch 0019. Each run prints the folder with its `sweep-results.txt` and the saved and exported
files, and exits with status 1 if checks fail or 2 if the sweep cannot finish. Only one sweep can run per
Wine prefix, and not during a media install or an Installation Manager download, because it changes
SOLIDWORKS preferences while it runs and restores them afterwards. Existing reports and exports are kept;
use a new output folder if you run the script directly.

Passing:

- sketch: line, centerline, corner/center/3-point rectangle, parallelogram, circle, center arc, 3-point
  arc, ellipse, spline, polygon, slot, point, text, sketch fillet, sketch chamfer, trim
- features: extruded boss, extruded cut, cut through all, fillet, chamfer, simple hole, shell, draft,
  dome, revolved boss, revolved cut, mirror, reference axis, circular pattern, linear pattern, sweep,
  offset plane, loft, helix, extruded sketch text, sheet-metal base flange
- save/export: SLDPRT, STEP, IGES, X_T, X_B, STL, 3MF, SAT, EPRT, PDF
- drawings: new, standard 3 views, isometric view, save as PDF/DXF/DWG/SLDDRW; View Palette thumbnails
  (patches 0035, 0036; before them it showed only the view names)
- assemblies: new, insert two components, save, export STEP

Checked by hand on 2026-12-22:

- drawings: Smart Dimension on view edges and sheet sketch lines: the preview follows the cursor and the
  text lands at the click. An earlier report that it landed at the window corner came from the test
  pointer's jumps; see [DEVELOPMENT.md](DEVELOPMENT.md)
- text entry: Modify box, renaming in the feature tree (F2, slow double-click, Esc) and Save As behave as
  on Windows: name filled in and selected, Ctrl+A, Ctrl+Left/Right, Ctrl+Backspace (patches 0052 to 0055)

Mistakes found in the scripts themselves are described in [DEVELOPMENT.md](DEVELOPMENT.md#scripting-solidworks-through-its-api).

## Simulation check (installer route, 2026-12-22)

New Study, Run This Study, the stress, displacement and strain plots, Probe with its chart, Animate, and
Save as AVI work. The stress plot of the test plate appears after about 6 s.

The result agrees with beam theory. The plate (120 × 75 × 30 mm, AISI 1020) is fixed at one end, with
1000 N spread over a face. SOLIDWORKS reports a deflection of 6.785e-3 mm. Euler-Bernoulli gives
6.40e-3 mm, plus 0.42e-3 mm for shear: about 6.82e-3 mm.
