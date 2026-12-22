# solidworks-linux

**Run SOLIDWORKS 2026 natively on Linux with a patched build of Wine** — no virtual machine and no
GPU passthrough. SOLIDWORKS draws with your GPU through the normal Linux OpenGL driver; this project
carries the Wine source patches it needs to install and run.

[![License: MIT / LGPL-2.1](https://img.shields.io/badge/license-MIT%20%2F%20LGPL--2.1-blue.svg)](#license)
&nbsp;·&nbsp; Wine 11.23 &nbsp;·&nbsp; tested on Fedora 45 and Arch Linux

`install.sh` takes the SOLIDWORKS installer (`SolidWorksSetup2026.exe`) and your serial number,
builds the patched Wine, downloads and installs SOLIDWORKS with it, and adds a menu entry — no
Windows required. If SOLIDWORKS is already installed on a Windows partition of the same computer,
it can be copied from there instead.

> Not affiliated with or endorsed by Dassault Systèmes. SOLIDWORKS is a trademark of Dassault Systèmes.
> You need your own SOLIDWORKS licence; nothing here bypasses or changes licensing.
> SOLIDWORKS does not support running under Wine.

## Contents

- [Status](#status) — what works, and the known problems
- [Requirements](#requirements)
- [Getting the installer](#getting-the-installer)
- [Install](#install) (or [install by copying from a Windows partition](#install-by-copying-from-a-windows-partition))
- [Options](#options) and [Troubleshooting](docs/TROUBLESHOOTING.md)
- [How it works](docs/APPROACH.md) and the [full list of changes](docs/FIXES.md)

## Status

SOLIDWORKS 2026 SP5 installs and runs. Parts, sketches, features, assemblies, drawings,
RealView, Simulation (static studies), Toolbox, and saving or exporting to the Linux file system
work. All 59 scripted feature checks pass (`tests/run-api-sweep.sh`).

Known problems (details in [docs/STATUS.md](docs/STATUS.md)):

- Very short clicks on ribbon buttons were sometimes ignored on the Arch Linux/AMD computer; not seen on the Fedora/Intel laptop.
- SOLIDWORKS CAM and the 3DEXPERIENCE Marketplace don't work. The 3DEXPERIENCE sign-in page opens, but signing in and the PDM connector haven't been tested.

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
- **Students**: enter your serial number at
  [my.solidworks.com/account/student-access](https://my.solidworks.com/account/student-access).
  If your school provides SOLIDWORKS, ask it for the serial number and the download.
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
   `--no-deps` if the required packages are already installed. A new install then asks for your
   serial number before building Wine.
2. Wine is built with this project's patches into `~/.local/share/solidworks-linux`. Nothing is
   installed system-wide.
3. A Wine prefix is created with .NET Framework 4.8, the Visual C++ runtime and MSXML.
4. The script starts the SOLIDWORKS Installation Manager and fills in its pages ("Download only",
   your serial). On the summary page, read the licence agreement in
   the Installation Manager window, tick "I accept" and press "Download Now". `--accept-eula`
   skips this stop if you accept the agreement. The download then runs by itself.
5. Enter the folder for the downloaded SOLIDWORKS version. The installer lists complete media
   folders it finds in the usual download locations. It installs SOLIDWORKS, eDrawings, VBA,
   Toolbox and the sign-in components from the folder you select.
6. The script applies Wine settings, sets up the licensing folder and configures fonts.
7. A SOLIDWORKS entry is added to your application menu. It also opens `.sldprt`, `.sldasm` and
   `.slddrw` files.

If a step fails, fix the cause and run the same command again. The installer reuses the built Wine,
prepared prefix and selected media when they still match the installation.

### Install from downloaded media

If you already have the installation files, pass the media folder directly. This works with
Installation Manager downloads (`swwi/data/solidworks.msi`) and offline media
(`SOLIDWORKS/SolidWorks.Msi`, including under `64bit/`). You can also run this without a terminal.
Set `SW_SERIAL_FILE` to a private file containing your serial number for a noninteractive install.

```bash
./install.sh --media "$HOME/Downloads/SOLIDWORKS Downloads/SOLIDWORKS 2026 SP05.4"
```

Pass the setup executable as well to remember this media folder for retries with that executable.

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
Utilities, CircuitWorks, Design Checker, ScanTo3D and TolAnalyst come with SOLIDWORKS; Flow Simulation
and Plastics are installed after it (`--no-addins` leaves these two out). Turn add-ins on or off in
*Tools > Add-ins*. SOLIDWORKS CAM does not work yet.

If you installed before Flow Simulation and Plastics were included, add them with

```bash
scripts/03b-install-from-media.sh ~/Downloads/"SOLIDWORKS Downloads"/"SOLIDWORKS 2026 SP05.4" flow plastics
```

### View a part or drawing in eDrawings

Open the installed eDrawings Viewer through the same Wine prefix and WebView2 configuration.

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

## Uninstall

Deactivate the licence first (*Help > Licenses > Deactivate*), then:

```bash
rm -rf ~/.local/share/solidworks-linux ~/.local/share/applications/solidworks-linux.desktop \
       ~/.local/share/mime/packages/solidworks-linux.xml
```

The downloaded installation files are in `~/Downloads/SOLIDWORKS Downloads/`.

## Options

| Variable | Effect |
|---|---|
| `SWL_DATA` | where Wine, the prefix and the logs go (default `~/.local/share/solidworks-linux`) |
| `SWL_GPU=nvidia` | on a laptop with an integrated GPU and an NVIDIA GPU, draw on the NVIDIA GPU. By default the integrated GPU is used so the NVIDIA GPU can sleep |
| `SWL_DPI=144` | set the UI scale (default: your desktop's `Xft.dpi`) |
| `SWL_DEBUG=1` | write a detailed Wine log to `$SWL_DATA/logs` |
| `SWL_WEBVIEW2_DIR` | use an unpacked x64 WebView2 runtime directory containing `msedgewebview2.exe` |

Problems and fixes: [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md).

## Repository

| Path | Contents |
|---|---|
| `install.sh` | the whole installation from the SOLIDWORKS installer |
| `bin/solidworks` | launcher; converts Linux paths to Windows paths, logs to `$SWL_DATA/logs` |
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
