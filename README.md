# solidworks-linux

Run **SOLIDWORKS 2026** on Linux with Wine: no VM, the GPU used directly through Mesa/OpenGL.

The main route takes SOLIDWORKS that is already installed on a Windows partition on the same machine,
copies it into a Wine prefix, rebuilds its registry state from the offline Windows registry hives, and
runs it with a Wine build carrying a set of fixes for bugs that SOLIDWORKS hits (see
[docs/FIXES.md](docs/FIXES.md)). A second route installs from SOLIDWORKS installation media instead
(experimental).

> Not affiliated with or endorsed by Dassault Systèmes. SOLIDWORKS is a trademark of Dassault Systèmes.
> You need your own valid SOLIDWORKS licence; nothing here bypasses or alters licensing.
> Running SOLIDWORKS under Wine is not a supported configuration.

## Status

**Work in progress, not ready for general use.** On the development machine (Arch, KDE Wayland, AMD)
SOLIDWORKS starts and renders correctly. Parts, sketches, the main features, large assemblies, RealView,
and saving or exporting to the Linux file system all work. 52 of 56 scripted feature checks pass.
Open problems include ignored fast clicks on the ribbon, a black background behind the right-click menu,
and a crash on Simulation > New Study. 3DEXPERIENCE is not started yet.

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

- x86-64 Linux with an X11 or Wayland (XWayland) session. Developed on Arch Linux, KDE Plasma 6 (Wayland), AMD Radeon (Mesa radeonsi).
- A Windows partition with SOLIDWORKS 2026 installed (serial-number licence), **or** SOLIDWORKS 2026
  installation media (experimental route, needs `msitools` and `7z`).
- ~25 GB free disk space (copied install ~12 GB, Wine build ~4 GB, prefix ~4 GB).
- Tools: `git`, `rsync`, `python3`, `winetricks`, `cabextract`, and Wine's build dependencies (see `scripts/02-build-wine.sh`).

## Quick start

```bash
# 0. mount the Windows partition read-only (nothing is ever written to it)
udisksctl mount -b /dev/nvme0n1pX -o ro

scripts/01-copy-from-windows.sh    # copy SOLIDWORKS, WebView2, fonts, registry hives   (~5 min)
scripts/02-build-wine.sh           # build the patched Wine into ~/.local/share/...     (~20 min)
scripts/03-setup-prefix.sh         # Wine prefix + .NET 4.8, VC++ runtime, MSXML       (~20 min)
scripts/04-populate-prefix.sh      # put SOLIDWORKS into the prefix, import registry    (~5 min)
bin/solidworks                     # start SOLIDWORKS
```

Without a Windows install (experimental), replace steps 01 and 04 with:

```bash
scripts/03b-install-from-media.sh /path/to/media   # admin image or extracted installation set
scripts/04-populate-prefix.sh --no-copy            # licensing folder, Wine settings, fonts
```

On first start SOLIDWORKS asks to activate the licence on "this computer" (the Wine prefix counts as a new
computer). Deactivate it before deleting the prefix (Help > Licenses > Deactivate).

## Layout

| Path | What |
|---|---|
| `bin/solidworks` | launcher; converts Linux paths to Windows paths, logs to `$SWL_DATA/logs` |
| `bin/sw-wine` | run any command in the SOLIDWORKS Wine environment (`sw-wine winecfg`, `sw-wine wineserver -k`) |
| `scripts/` | the setup steps, in order |
| `wine/patches/` | patches applied to upstream Wine (LGPL-2.1-or-later, like Wine) |
| `config/` | registry tweaks applied to the prefix |
| `docs/` | design notes, fix list, status, troubleshooting |
| `bin/sw-recover` | bring SOLIDWORKS windows back after a display change left them hidden or off-screen |
| `tests/` | scripted UI testing (window screenshots, virtual pointer), Win32 probe programs (`tests/native/`), API feature sweep (`tests/run-api-sweep.sh`) |

All machine-specific data lives outside the repository in `$SWL_DATA`
(default `~/.local/share/solidworks-linux`): the copied install, Wine source/build, the prefix,
extracted registry data (contains your serial number) and logs.

## Acknowledgements

The analysis of several Wine bugs SOLIDWORKS triggers was first published by
[ezeren76neptune/solidworks-wine](https://github.com/ezeren76neptune/solidworks-wine), which patches Wine
binaries at runtime. This project re-implements the relevant fixes as Wine source patches, takes a
different route to installation (reusing an existing Windows install), and targets Arch/KDE/AMD.

## License

Scripts and documentation: MIT (see `LICENSE`). Wine patches in `wine/patches/`: LGPL-2.1-or-later,
the license of the Wine code they modify.
