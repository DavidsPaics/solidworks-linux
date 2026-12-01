# Approach and design decisions

## Options considered (December 2026)

| Option | Verdict |
|---|---|
| **Windows VM with GPU passthrough** (KVM/VFIO + Looking Glass) | Best fidelity in general, but SOLIDWORKS Student/Education licences refuse to run in virtual machines, passthrough needs a second GPU and re-cabled monitors, and it is a whole second OS to maintain. Rejected. |
| **Windows VM without passthrough** (WinApps, WinBoat, plain QEMU/VirtualBox) | No usable OpenGL acceleration for SOLIDWORKS (software OpenGL only); same VM licence problem. Rejected. |
| **Proton / umu-launcher** | Tuned for games (DXVK/VKD3D); SOLIDWORKS is OpenGL + .NET. Community reports dotnet48 failing under Proton prefixes. No advantage over Wine here. |
| **Run Dassault's installer under Wine** | Works with considerable effort (MSI table patching, installer stubs, custom-action failures: see ezeren76neptune/solidworks-wine). Heavy and fragile. |
| **Wine + copy of an existing Windows installation** | **Chosen.** No installer to fight; the copy is exactly what Windows runs. The missing parts (registry, COM registrations, services, runtimes) are reconstructed deterministically. |

## How the copy approach works

1. **Files**: the SOLIDWORKS program folders, Common Files (SOLIDWORKS Shared, FlexNet), the WebView2 runtime,
   ProgramData, the Toolbox data folder and the user's SOLIDWORKS AppData are copied from the Windows partition.
2. **Registry**: `scripts/extract_registry.py` reads the offline hives (`SOFTWARE`, `SYSTEM`, `NTUSER.DAT`) with
   [regipy](https://github.com/mkorman90/regipy) and writes `.reg` files:
   - the vendor trees (`HKLM\Software\SolidWorks`, FLEXlm, WebView2 client registration),
   - every COM registration (CLSID, TypeLib, Interface, AppID, ProgID, file types) that points into the
     SOLIDWORKS folders (≈700 classes, ≈1300 interfaces), skipping products that were not copied,
   - the user's SOLIDWORKS settings (`HKCU\Software\SolidWorks`),
   - the licensing service definitions (FlexNet Licensing Service, SolidWorks Licensing Service).
3. **Runtimes**: .NET Framework 4.8, VC++ 2015-2022, MSXML 6 via winetricks. SOLIDWORKS keeps its .NET
   assemblies next to its binaries (nothing in the GAC).
4. **Fonts**: Segoe UI / Tahoma / Consolas copied from the same Windows installation for correct UI metrics.
5. **Wine**: upstream Wine built from source with the patches in `wine/patches/`, installed privately; the
   system Wine is untouched.

## Licensing

A serial-number (standalone) licence is activated per machine through FlexNet trusted storage. The Wine
prefix is a different "machine" from the Windows install, so it is activated separately with the normal
SOLIDWORKS activation wizard (one activation of the licence's allowance; it can be transferred back with
Help > Licenses > Deactivate). Nothing in this project touches license checks.

## Graphics

SOLIDWORKS renders with OpenGL. Under Wine, OpenGL calls go straight to the host Mesa driver (radeonsi here):
no translation layer. Wine's X11 driver is used (XWayland on Wayland sessions), with GLX rather than EGL.
