# Approach and design decisions

Why this project runs SOLIDWORKS under Wine rather than in a virtual machine, how the two
installation routes work, and how licensing and graphics are handled.

## Why Wine

| Option | Why not |
|---|---|
| Windows VM with GPU passthrough (KVM/VFIO, Looking Glass) | SOLIDWORKS Student and Education licences refuse to run in a VM. Passthrough also needs a second GPU and a second OS to maintain |
| Windows VM without passthrough (WinApps, WinBoat, QEMU, VirtualBox) | Software OpenGL only, too slow for SOLIDWORKS; same licence problem |
| Proton | Built for games (DXVK, VKD3D). SOLIDWORKS uses OpenGL and .NET, so Proton adds nothing over Wine |

With Wine, SOLIDWORKS uses the host's OpenGL driver directly. The cost is fixing the Wine bugs SOLIDWORKS
hits, which this project does with patches to Wine's source ([FIXES.md](FIXES.md)).

## Two ways to install

**From the installer** (`install.sh`, the default). The SOLIDWORKS Installation Manager runs under Wine
only to download the installation files; `scripts/sldim_driver.py` fills in its pages through the
WebView2 DevTools protocol. The MSI packages are then installed by `msiexec` with a few table changes
that Wine's msi needs, and the registrations that SOLIDWORKS' own setup actions fail to make under
Wine are redone from the MSI tables (`scripts/swregister.py`). Details in [FIXES.md](FIXES.md).

**By copying a Windows install** (`scripts/01-copy-from-windows.sh`). For a computer that also runs
Windows with SOLIDWORKS installed:

1. Files: the SOLIDWORKS program folders, Common Files (SOLIDWORKS Shared, FlexNet), the WebView2
   runtime, ProgramData, the Toolbox data folder and the SOLIDWORKS AppData folder are copied.
2. Registry: `scripts/extract_registry.py` reads the offline hives (`SOFTWARE`, `SYSTEM`,
   `NTUSER.DAT`) with [regipy](https://github.com/mkorman90/regipy) and writes `.reg` files with the
   SOLIDWORKS and FlexNet keys, every COM registration that points into the SOLIDWORKS folders, the
   SOLIDWORKS user settings and the licensing services.
3. Fonts: Segoe UI, Tahoma and Consolas are copied from the same Windows install.

Both routes then use the same Wine build, prefix setup (.NET Framework 4.8, Visual C++ 2015–2022,
MSXML 6 through winetricks) and launcher. Wine is built from upstream source and installed in
`$SWL_DATA`; a system Wine is not used or changed.

## Licensing

A standalone (serial number) licence is activated per computer through FlexNet. The Wine prefix
counts as a different computer from Windows, so it is activated with SOLIDWORKS' normal activation
wizard and uses one activation; *Help > Licenses > Deactivate* gives it back. Nothing in this
project touches licence checks. Patch 0009 only makes Wine report the system disk's serial number
the way Windows does, which FlexNet needs to identify the computer at all.

## Graphics

SOLIDWORKS renders with OpenGL. Under Wine the calls go straight to the host's driver (Mesa or
NVIDIA), with no translation layer. Wine's X11 driver is used (XWayland on Wayland desktops), with
GLX rather than EGL. The launcher presents the GPU to SOLIDWORKS with the names the vendor's Windows
driver uses, so SOLIDWORKS accepts the card and enables RealView.
