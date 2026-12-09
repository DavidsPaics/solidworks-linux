# solidworks-linux

Run **SOLIDWORKS 2026** on Linux with Wine: no VM, the GPU used directly through Mesa/OpenGL.

`install.sh` takes Dassault's own installer (`SolidWorksSetup2026.exe`), builds a Wine with the
fixes SOLIDWORKS needs, runs the SOLIDWORKS Installation Manager under it to download the
installation files, installs them, and adds a menu entry. No Windows installation is needed.
A second route copies SOLIDWORKS from a Windows partition on the same machine instead.

> Not affiliated with or endorsed by Dassault Systèmes. SOLIDWORKS is a trademark of Dassault Systèmes.
> You need your own valid SOLIDWORKS licence; nothing here bypasses or alters licensing.
> Running SOLIDWORKS under Wine is not a supported configuration.

## Status

**Work in progress.** SOLIDWORKS 2026 SP5.4 installs from Dassault's installer with `install.sh`
and runs: parts, sketches, the main features, assemblies, drawings, RealView, and saving or exporting
to the Linux file system work. 54 of 56 scripted feature checks pass on a fresh install
(`tests/run-api-sweep.sh`). Open problems include **cuts involving revolved bodies** (revolved cut,
cuts into a revolved part fail with "geometric condition"), ignored fast clicks on the ribbon, a black
background behind the right-click menu, and a crash on Simulation > New Study
(see [docs/STATUS.md](docs/STATUS.md)).
3DEXPERIENCE is not started yet.

Priorities, in order:

1. **Installer route**: clone the repo, run the scripts (installing from media), SOLIDWORKS works.
2. **Core functions**: the UI and the everyday modelling tools, without bugs.
3. **3DEXPERIENCE**: a major requirement.
4. **Other functions and bug checking**: Simulation, add-ins, everything else.

- [docs/STATUS.md](docs/STATUS.md): what works, how it was tested, known problems
- [docs/HANDOFF.md](docs/HANDOFF.md): where development stopped and what to do next
- [docs/FIXES.md](docs/FIXES.md): every Wine patch and setting, and why
- [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md): common problems and debugging
- [docs/APPROACH.md](docs/APPROACH.md): options considered and design decisions

## Requirements

- x86-64 Linux, **Fedora** or **Arch Linux** (or a distribution based on them), with an X11 or
  Wayland (XWayland) desktop. `install.sh` was tested end to end on Fedora 45 (KDE, Intel + NVIDIA
  laptop); on Arch its package installation and the Wine build were tested in a clean Arch
  container, and SOLIDWORKS itself has run on Arch (KDE, AMD) through the copy route.
- A GPU with a working OpenGL driver (Mesa for Intel/AMD, or NVIDIA's driver).
- The SOLIDWORKS installer and a serial number: `SolidWorksSetup2026.exe` from your
  SOLIDWORKS account or reseller (Student, Education and commercial serials work the same way).
- ~45 GB free disk space: Wine build ~4 GB, prefix ~3 GB, downloaded installation files ~11 GB,
  installed SOLIDWORKS ~10 GB, plus temporary space.
- 1.5–2 hours, mostly compiling Wine, installing .NET and downloading.

## Install (from the SOLIDWORKS installer)

Copy and paste, with the path to your installer:

```bash
git clone https://github.com/DavidsPaics/solidworks-linux.git
cd solidworks-linux
./install.sh ~/Downloads/SolidWorksSetup2026.exe
```

What happens:

1. `sudo` installs the build dependencies and tools (`scripts/00-install-deps.sh`: `dnf` on Fedora,
   `pacman` on Arch). Pass `--no-deps` to skip this if you install them yourself.
2. The patched Wine is built into `~/.local/share/solidworks-linux` (nothing system-wide).
3. A Wine prefix is created with .NET Framework 4.8, the VC++ runtime and MSXML.
4. The script asks for your **serial number**, then starts the SOLIDWORKS Installation Manager and
   fills in its pages for you ("Download only", your serial). When it reaches the summary page,
   **read the licence agreement in the Installation Manager window, tick "I accept" and press
   "Download Now"**. (Or pass `--accept-eula` to `install.sh` if you accept the licence agreement
   and want no stop.) The download (~10 GB) then runs on its own.
5. SOLIDWORKS, eDrawings, VBA and the sign-in components are installed from the downloaded files.
6. The prefix is finished (licensing folder, Wine settings, fonts) and a **SOLIDWORKS** entry is
   added to your application menu, which also opens `.sldprt`/`.sldasm`/`.slddrw` files.

If anything fails, fix the cause and run `./install.sh …` again: finished steps are skipped.

### First start

Start **SOLIDWORKS** from the menu (or `bin/solidworks`). On the first start:

- **SOLIDWORKS License Agreement**: read it and press *Accept* (SOLIDWORKS itself asks once).
- **Product Activation**: activate the licence over the internet. The Wine prefix counts as a new
  computer, so this uses one activation of your licence. Before deleting the prefix, release it
  with *Help > Licenses > Deactivate*. You can also choose "activate later" (30-day grace period).
- **Units and Dimension Standard** (first new document): choose e.g. MMGS / ISO. SOLIDWORKS
  creates its default templates from this.
- SOLIDWORKS 2026 starts in the new **Simplified Interface**. Click "Simplified Interface" in
  the status bar to switch to the full interface.

Add-ins are downloaded but not installed by default. Flow Simulation and Plastics install and load;
CAM installs but does not start yet, and SOLIDWORKS Simulation/Motion are not registered yet on this
route (see [docs/STATUS.md](docs/STATUS.md)):

```bash
scripts/03b-install-from-media.sh ~/Downloads/"SOLIDWORKS Downloads"/"SOLIDWORKS 2026 SP05.4" flow plastics
```

## Install (copying from a Windows partition)

If SOLIDWORKS is installed on a Windows partition of the same machine:

```bash
udisksctl mount -b /dev/nvme0n1pX -o ro   # the Windows partition, read-only is enough
scripts/00-install-deps.sh
scripts/01-copy-from-windows.sh            # SOLIDWORKS, WebView2, fonts, registry hives (~5 min)
scripts/02-build-wine.sh                   # patched Wine (~20 min)
scripts/03-setup-prefix.sh                 # prefix + .NET 4.8 etc. (~20 min)
scripts/04-populate-prefix.sh              # program files and registry into the prefix (~5 min)
bin/solidworks --install-desktop
bin/solidworks
```

## Uninstall

Deactivate the licence first (*Help > Licenses > Deactivate* in SOLIDWORKS), then:

```bash
rm -rf ~/.local/share/solidworks-linux ~/.local/share/applications/solidworks-linux.desktop \
       ~/.local/share/mime/packages/solidworks-linux.xml
```

The downloaded installation files are in `~/Downloads/SOLIDWORKS Downloads/`.

### Options

| Variable | Effect |
|---|---|
| `SWL_DATA` | where Wine, the prefix and logs live (default `~/.local/share/solidworks-linux`) |
| `SWL_GPU=nvidia` | on a laptop with NVIDIA + integrated GPU, render on the NVIDIA GPU (default: the integrated GPU, so the NVIDIA GPU can sleep) |
| `SWL_DPI=144` | force the UI scale (default: your desktop's `Xft.dpi`) |
| `SWL_DEBUG=1` | verbose Wine log in `$SWL_DATA/logs` |

## Layout

| Path | What |
|---|---|
| `bin/solidworks` | launcher; converts Linux paths to Windows paths, logs to `$SWL_DATA/logs` |
| `bin/sw-wine` | run any command in the SOLIDWORKS Wine environment (`sw-wine winecfg`, `sw-wine wineserver -k`) |
| `install.sh` | the whole installation from the SOLIDWORKS installer, start to finish |
| `scripts/` | the individual steps, in order (`00` packages, `02` Wine, `03` prefix, `03a` download with the Installation Manager, `03b` install from the downloaded files, `04` finish the prefix; `01` copies from Windows instead of `03a`/`03b`) |
| `wine/patches/` | patches applied to upstream Wine (LGPL-2.1-or-later, like Wine) |
| `config/` | registry tweaks applied to the prefix |
| `docs/` | design notes, fix list, status, troubleshooting |
| `bin/sw-recover` | bring SOLIDWORKS windows back after a display change left them hidden or off-screen |
| `tests/` | API feature sweep (`tests/run-api-sweep.sh`), WebView2 control over DevTools (`tests/cdp.py`), Win32 dialog control without the mouse (`tests/native/dlgctl.c`), API signature lookup (`tests/dotnet/apisig.cs`), probe programs, UI test helpers |

All machine-specific data lives outside the repository in `$SWL_DATA`
(default `~/.local/share/solidworks-linux`): Wine source/build, the prefix, the unpacked
Installation Manager or the copied Windows install, extracted registry data (contains your serial
number) and logs. The serial number is never written to the repository.

## Acknowledgements

The analysis of several Wine bugs SOLIDWORKS triggers was first published by
[ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine), which patches Wine
binaries at runtime. This project re-implements the relevant fixes as Wine source patches, takes a
different route to installation (reusing an existing Windows install), and targets Arch/KDE/AMD.

## License

Scripts and documentation: MIT (see `LICENSE`). Wine patches in `wine/patches/`: LGPL-2.1-or-later,
the license of the Wine code they modify.
