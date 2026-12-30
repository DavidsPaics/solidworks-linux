# solidworks-linux

Run SOLIDWORKS 2026 on Linux with a patched build of Wine. There is no virtual machine: SOLIDWORKS uses
your GPU through the normal Linux OpenGL driver.

[![License: MIT / LGPL-2.1](https://img.shields.io/badge/license-MIT%20%2F%20LGPL--2.1-blue.svg)](#license)

![A Simulation stress plot in SOLIDWORKS 2026 on Fedora](docs/images/solidworks.png)

`install.sh` needs the SOLIDWORKS installer (`SolidWorksSetup2026.exe`) and your serial number. It builds
the patched Wine, downloads and installs SOLIDWORKS, and adds it to your application menu. You don't need
Windows. If SOLIDWORKS is already installed on a Windows partition of the same computer, you can copy it
from there instead.

> Not affiliated with or endorsed by Dassault Systèmes. SOLIDWORKS is a trademark of Dassault Systèmes.
> You need your own SOLIDWORKS licence; nothing here bypasses or changes licensing.
> SOLIDWORKS does not support running under Wine.

## Contents

- [Status](#status): what works and what doesn't
- [Requirements](#requirements) and [getting the installer](#getting-the-installer)
- [Install](#install), or [copy from a Windows partition](#install-by-copying-from-a-windows-partition)
- [Updating](#updating), [options](#options), [uninstall](#uninstall) and [troubleshooting](docs/TROUBLESHOOTING.md)
- [How it works](docs/APPROACH.md) and [every change to Wine, with the reason](docs/FIXES.md)
- [Contributing](CONTRIBUTING.md): what a pull request needs

## Status

SOLIDWORKS 2026 SP5 installs and runs. Parts, sketches, features, assemblies, drawings,
RealView, Simulation (static studies), Toolbox, and saving or exporting to the Linux file system
work. All 59 scripted feature checks pass (`tests/run-api-sweep.sh`).

Known problems (details in [docs/STATUS.md](docs/STATUS.md)):

- The [3DEXPERIENCE](#3dexperience) connector opens assemblies from the platform. Saving to the platform hasn't been
  tested.
- On the Arch Linux computer, very short clicks on ribbon buttons were sometimes ignored. A cause was fixed
  on the Fedora laptop; the fix has not been checked on Arch yet.

Tested on Fedora 45 (KDE, Intel + NVIDIA laptop) with the installer, and on Arch Linux (KDE, AMD)
with a copy of a Windows install.

## Requirements

- 64-bit Linux with an X11 or Wayland desktop (Wayland through XWayland). `install.sh` installs
  packages with `dnf` (Fedora) or `pacman` (Arch and Arch-based distributions). On other
  distributions, install the packages yourself (see `scripts/00-install-deps.sh`) and run
  `install.sh --no-deps`.
- A GPU with a working OpenGL driver: Mesa for Intel and AMD, or NVIDIA's driver.
- The SOLIDWORKS installer and a serial number (see below).
- About 50 GB of free disk space and 1.5–2 hours. Most of the time goes into compiling Wine,
  installing .NET and downloading about 10 GB.

## Getting the installer

You need `SolidWorksSetup2026.exe` and a serial number for SOLIDWORKS 2026:

- **Commercial licences** (subscription customers): log in at
  [solidworks.com/support/downloads](https://www.solidworks.com/support/downloads) and use
  *Access Downloads*. Your reseller can also send it.
- **Students** with a serial number that starts with 9020: request the download at
  [solidworks.com/SEK](https://www.solidworks.com/SEK). Choose "Student" and version **2026**; the page
  preselects 2027. The serial number is in the confirmation email of your purchase. If your school
  provides SOLIDWORKS, ask it for the serial number.
- **Education and research licences**: your institution's SOLIDWORKS administrator.

Only the small installer is needed. `install.sh` uses it to download the rest.

## Install

```bash
git clone https://github.com/DavidsPaics/solidworks-linux.git
cd solidworks-linux
./install.sh ~/Downloads/SolidWorksSetup2026.exe
```

What happens:

1. `sudo` installs the build dependencies and tools (`scripts/00-install-deps.sh`). Pass
   `--no-deps` if the required packages are already installed. A new install then checks the setup
   file and the free disk space, and asks for your serial number before building Wine.
2. Wine is built with this project's patches into `~/.local/share/solidworks-linux`. Nothing is
   installed system-wide.
3. A Wine prefix is created with .NET Framework 4.8, the Visual C++ runtime and MSXML.
4. The script starts the SOLIDWORKS Installation Manager and fills in its pages ("Download only",
   your serial). If it refuses the serial number, you can enter it again. On the summary page, read
   the licence agreement, tick "I accept" and press "Download Now". If you accept the agreement,
   `--accept-eula` skips this stop. The download then runs by itself.
5. Enter the folder for the downloaded SOLIDWORKS version. The installer lists complete media
   folders it finds in the usual download locations. If there is only one, press Enter to use it. It
   installs SOLIDWORKS, eDrawings, VBA, Toolbox and the sign-in components from the folder you
   select.
6. The script applies Wine settings, sets up the licensing folder and configures fonts.
7. A SOLIDWORKS entry is added to your application menu. It also opens `.sldprt`, `.sldasm` and
   `.slddrw` files.

Long steps show the elapsed time and the disk space written, so you can see that they are still running.

If a step fails, fix the cause and run the same command again. The installer reuses the built Wine,
prepared prefix and selected media when they still match the installation.

### Install from downloaded media

If you already have the installation files, pass the media folder directly. This works with
Installation Manager downloads (`swwi/data/solidworks.msi`) and offline media
(`SOLIDWORKS/SolidWorks.Msi`, including under `64bit/`). To install without being asked for the serial
number, put it in a private file and set `SW_SERIAL_FILE` to its path. Nothing checks the number
before the first start: if SOLIDWORKS says that it is incorrect, enter it again with
`./install.sh --serial`.

```bash
./install.sh --media "$HOME/Downloads/SOLIDWORKS Downloads/SOLIDWORKS 2026 SP05.4"
```

If you also pass the setup executable, later runs with that executable use the same media folder.

### First start

Start SOLIDWORKS from the menu, or with `bin/solidworks`. The first time:

- Accept the SOLIDWORKS licence agreement.
- Activate your licence, or choose to activate later (30-day grace period). The Wine prefix counts
  as a new computer and uses one activation. Before you delete the prefix, release the activation
  with *Help > Licenses > Deactivate*.
- At the first new document, choose units and a dimension standard (for example MMGS and ISO).
  SOLIDWORKS creates its templates from this.
- SOLIDWORKS 2026 starts in the Simplified Interface. Click "Simplified Interface" in the status bar
  to get the full interface.

### Add-ins

The installer sets up the usual add-ins: Simulation, Motion, Toolbox, Routing, FeatureWorks, MBD,
Utilities, CircuitWorks, Design Checker, ScanTo3D and TolAnalyst come with SOLIDWORKS; Flow Simulation,
Plastics, CAM and the 3DEXPERIENCE Marketplace are installed after it (`--no-addins` leaves these four out).
Turn add-ins on or off in *Tools > Add-ins*.

If you installed before one of them was included, update with `./update.sh` and add it with

```bash
scripts/03b-install-from-media.sh ~/Downloads/"SOLIDWORKS Downloads"/"SOLIDWORKS 2026 SP05.4" flow plastics cam marketplace
```

If *Tools > Compare > DrawCompare* does nothing, see
[registering DrawCompare](docs/TROUBLESHOOTING.md#drawcompare-does-nothing).

### 3DEXPERIENCE

`install.sh` asks whether you want to use a 3DEXPERIENCE platform. To add it later, run
`./install.sh --3dexperience`. Compared with Windows:

- Set it up once with the menu entry "3DEXPERIENCE for SOLIDWORKS", not in your usual browser: it starts Firefox with
  a profile of its own, because the platform offers its programs only to browsers on Windows. Enter the address of
  your platform, sign in and start "Design with SOLIDWORKS". Download the 3DEXPERIENCE Launcher when the platform asks
  for it. It is installed by itself, and then installs the connector (700 MB); keep the folders it suggests.
- After that, SOLIDWORKS connects by itself when you start it as usual, and MySession is in the Task Pane.
- The connector's local files are in `drive_c/3DEXPERIENCE` in the Wine prefix.
- Plan for 16 GB of memory.

Opening works, with revisions and locks in MySession. Saving, locking and new revisions haven't been tested on Linux:
try them with a file that doesn't matter first.

### View a part or drawing in eDrawings

The eDrawings Viewer is installed with SOLIDWORKS and has its own command:

```bash
bin/solidworks --edrawings "$HOME/Documents/part.SLDPRT"
```

## Install by copying from a Windows partition

If SOLIDWORKS is installed and activated on a Windows partition of the same computer:

```bash
udisksctl mount -b /dev/nvme0n1pX -o ro   # the Windows partition; read-only is enough
scripts/00-install-deps.sh
scripts/01-copy-from-windows.sh            # SOLIDWORKS, WebView2, fonts, registry (~5 min)
scripts/02-build-wine.sh                   # Wine (~20 min)
scripts/03-setup-prefix.sh                 # prefix with .NET 4.8 and runtimes (~20 min)
scripts/04-populate-prefix.sh              # files and registry into the prefix (~5 min)
bin/solidworks --install-desktop
bin/solidworks
```

Set `SWL_WIN_USER` when copying if your Windows profile directory differs from your Linux username.
For example, run `SWL_WIN_USER='Jane Doe' scripts/01-copy-from-windows.sh`. Prefix setup uses the
profile recorded by the copy and refreshes the extracted registry when the copied hives change.
For older copies with multiple profile directories, pass the matching `SWL_WIN_USER` to
`scripts/04-populate-prefix.sh` or copy again.

## Updating

Close SOLIDWORKS, then run in the project folder:

```bash
./update.sh
```

It gets the newest version of this project, rebuilds the parts of Wine that changed, and applies new
settings. SOLIDWORKS, your licence and your files stay as they are. If the build fails, the installed Wine
is not touched. The launcher tells you when Wine is older than the project files.

If something works worse than before, go back to the previous Wine:

```bash
./update.sh --rollback
```

The previous Wine takes up to 2 GB. You can delete it: `~/.local/share/solidworks-linux/wine-install.previous`.

## Uninstall

Deactivate the licence first (*Help > Licenses > Deactivate*), then:

```bash
rm -rf ~/.local/share/solidworks-linux ~/.local/share/applications/solidworks-linux*.desktop \
       ~/.local/share/mime/packages/solidworks-linux.xml \
       ~/.local/share/icons/hicolor/*/apps/solidworks-linux.png
```

The downloaded installation files are in `~/Downloads/SOLIDWORKS Downloads/`.

## Options

| Variable | Effect |
|---|---|
| `SWL_DATA` | where Wine, the prefix and the logs go (default `~/.local/share/solidworks-linux`) |
| `SWL_GPU=nvidia` | on a laptop with an integrated GPU and an NVIDIA GPU, draw on the NVIDIA GPU. By default the integrated GPU is used so the NVIDIA GPU can sleep |
| `SWL_DPI=144` | set the UI scale (default: your desktop's `Xft.dpi`) |
| `SWL_THEME=light` or `dark` | set the theme of the Open and Save As dialogs (default: your desktop's) |
| `SWL_PERF_PIPELINE=0` or `1` | turn SOLIDWORKS' newer renderer off or on (default: on, then whatever is set in SOLIDWORKS' options) |
| `SWL_DOCUMENT_WINDOWS=0` or `1` | show one entry in Alt+Tab and the taskbar for all documents, or one for each (default: one for each on KDE Plasma) |
| `SWL_DEBUG=1` | write a detailed Wine log to `$SWL_DATA/logs` |
| `SWL_WEBVIEW2_DIR` | use an unpacked x64 WebView2 runtime directory containing `msedgewebview2.exe` |

Problems and fixes: [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md).

## Repository

| Path | Contents |
|---|---|
| `install.sh` | the whole installation from the SOLIDWORKS installer |
| `update.sh` | updates the project, Wine and the settings of an existing installation |
| `bin/solidworks` | launcher, also for 3DEXPERIENCE; converts Linux paths to Windows paths, logs to `$SWL_DATA/logs` |
| `bin/sw-wine` | runs a command in the SOLIDWORKS Wine environment (`bin/sw-wine winecfg`) |
| `bin/sw-recover` | brings SOLIDWORKS windows back after a display change hid them |
| `scripts/` | the installation steps, numbered in order; `01` is the Windows-copy route |
| `wine/patches/` | changes to Wine |
| `config/` | registry settings for the prefix |
| `tests/` | API test of the modelling features, and tools for debugging and scripting |
| `docs/` | [STATUS](docs/STATUS.md) (what works), [FIXES](docs/FIXES.md) (every change and why), [TROUBLESHOOTING](docs/TROUBLESHOOTING.md), [DEVELOPMENT](docs/DEVELOPMENT.md) (working on this project), [APPROACH](docs/APPROACH.md) (design choices) |

Keep your serial file and registry data private and outside the checkout.

## Credits

Several of the Wine problems SOLIDWORKS runs into were first analysed in
[ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine), which patches
Wine binaries at runtime. This project fixes them in Wine's source instead.

## License

Scripts and documentation: MIT (see `LICENSE`). Wine patches in `wine/patches/`: LGPL-2.1-or-later,
like Wine.
