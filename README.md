# solidworks-linux

Run an existing **SOLIDWORKS 2026** installation on Linux with Wine: no VM, the GPU used directly
through Mesa/OpenGL.

Instead of fighting the SOLIDWORKS installer under Wine, this project takes SOLIDWORKS that is already
installed on a Windows partition on the same machine, copies it into a Wine prefix, rebuilds its
registry state from the offline Windows registry hives, and runs it with a Wine build carrying a small
set of fixes for bugs that SOLIDWORKS hits (see [docs/FIXES.md](docs/FIXES.md)).

> Not affiliated with or endorsed by Dassault Systèmes. SOLIDWORKS is a trademark of Dassault Systèmes.
> You need your own valid SOLIDWORKS licence; nothing here bypasses or alters licensing.
> Running SOLIDWORKS under Wine is not a supported configuration.

## Status

See [docs/STATUS.md](docs/STATUS.md) for what has been tested and how.

## Requirements

- x86-64 Linux with an X11 or Wayland (XWayland) session. Developed on Arch Linux, KDE Plasma 6 (Wayland), AMD Radeon (Mesa radeonsi).
- A Windows partition with SOLIDWORKS 2026 installed and activated or activatable (serial-number licence).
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
| `tests/` | helpers for scripted UI testing (window screenshots, input) |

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
