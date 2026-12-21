#!/usr/bin/env python3
"""Redo SOLIDWORKS' COM registrations after an install from media under Wine.

SOLIDWORKS MSIs (SOLIDWORKS, Flow Simulation, Plastics, CAM, ...) list the components to register in
SWRegSvr (regsvr32), SWRegAsm (RegAsm /codebase, .NET), and SWRegTlb (type libraries). SWRegistration runs
them; under Wine it fails part-way (scripts/03b lets it continue so the install completes), and add-ins
such as Simulation and Motion are then missing from Tools > Add-Ins. This script runs the same
registrations itself, in the tables' order.

  swregister.py <msi> [<msi> ...]      (run with the SOLIDWORKS Wine environment: bin/sw-wine python3 ...)

Windows Installer supplies the installed paths for registered component IDs. Packages without
component information use the MSI Directory table to look up installed files by name. Prints one
line per registration.
"""
import ntpath
import os, re, subprocess, sys, tempfile
from collections import defaultdict
from contextlib import ExitStack
from functools import cache

PREFIX = os.environ["WINEPREFIX"]
WINE = os.environ.get("WINE", "wine")
REGASM = r"C:\windows\Microsoft.NET\Framework64\v4.0.30319\RegAsm.exe"
REGASM32 = r"C:\windows\Microsoft.NET\Framework\v4.0.30319\RegAsm.exe"   # x86-only assemblies (CAM's TechDB)
ROOTS = ["Program Files", "Program Files (x86)", "SOLIDWORKS Data", "ProgramData"]
GUID = re.compile(r"\{[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\}", re.IGNORECASE)


def build_registration_tool(resources):
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "swregister-helper.c")
    try:
        # Use the prefix's C: drive so the helper can run without a Z: mapping.
        work = resources.enter_context(tempfile.TemporaryDirectory(
            dir=os.path.join(PREFIX, "drive_c"), prefix=".swl-register-"
        ))
        out = os.path.join(work, "swregister-helper.exe")
        subprocess.run(["x86_64-w64-mingw32-gcc", "-municode", "-O2", "-o", out,
                        source, "-lmsi", "-loleaut32", "-lole32"], check=True, timeout=60)
    except (OSError, subprocess.SubprocessError) as exc:
        print(f"cannot build the Windows registration helper: {exc}", file=sys.stderr)
        return None
    return winpath(out)


def installed_component_paths(tool, product, components):
    if not tool:
        raise RuntimeError("component lookup requires the Windows registration helper")

    paths = {}
    # Keep each call comfortably below the Win32 command line length limit.
    for start in range(0, len(components), 200):
        batch = components[start:start + 200]
        try:
            result = subprocess.run([WINE, tool, "--components", product, *batch],
                                    capture_output=True, check=True, encoding="utf-8", timeout=60)
        except subprocess.CalledProcessError as exc:
            detail = exc.stderr.strip()
            raise RuntimeError(f"Windows Installer component lookup failed ({exc.returncode})"
                               + (f": {detail}" if detail else "")) from exc
        except (OSError, subprocess.SubprocessError, UnicodeError) as exc:
            raise RuntimeError(f"Windows Installer component lookup failed: {exc}") from exc
        for line in result.stdout.split("\n"):
            if not line:
                continue
            component, separator, path = line.partition("\t")
            if not separator or component not in batch or not ntpath.isabs(path):
                raise RuntimeError("unexpected Windows Installer component lookup result")
            paths[component] = path
    return paths


def read_msi(msi, command, *args):
    try:
        return subprocess.run(
            ["msiinfo", command, msi, *args], check=True, capture_output=True
        ).stdout.decode("utf-8")
    except subprocess.CalledProcessError as exc:
        operation = " ".join((command, *args))
        detail = (exc.stderr or b"").decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"msiinfo {operation} failed ({exc.returncode})"
                           + (f": {detail}" if detail else "")) from exc


def table(msi, name, *required):
    exported = read_msi(msi, "export", name)
    # msiinfo uses CRLF between rows, but a text field can contain bare line feeds.
    row_end = "\r\n" if exported.partition("\n")[0].endswith("\r") else "\n"
    lines = exported.removesuffix(row_end).split(row_end)
    if len(lines) < 3:
        raise RuntimeError(f"incomplete {name} table")
    cols = lines[0].split("\t")
    missing = set(required).difference(cols)
    if missing:
        raise RuntimeError(f"{name} table missing columns {', '.join(sorted(missing))}")
    rows = []
    for line in lines[3:]:
        if not line:
            continue
        values = line.split("\t")
        if len(values) != len(cols):
            raise RuntimeError(f"malformed row in {name} table")
        rows.append(dict(zip(cols, values)))
    return rows


def long_name(n):
    return n.rsplit("|", 1)[-1]   # short|long


def dir_chain(dirs, d):
    """long folder names from the MSI root down to directory d (without '.' entries)"""
    out = []
    seen = set()
    while d and d in dirs and d not in seen:
        seen.add(d)
        # DefaultDir is target:source. Candidates are already installed.
        n = long_name(dirs[d]["DefaultDir"].split(":", 1)[0])
        if n not in (".", "SourceDir", ""):
            out.append(n)
        d = dirs[d].get("Directory_Parent", "")
    return list(reversed(out))


def index_files():
    idx = defaultdict(list)
    c = os.path.join(PREFIX, "drive_c")
    for r in ROOTS:
        for root, _, files in os.walk(os.path.join(c, r)):
            for f in files:
                idx[f.lower()].append(os.path.join(root, f))
    return idx


def pick(cands, chain):
    def score(p):
        parts = [x.lower() for x in p.split(os.sep)[:-1]]
        s = 0
        for a, b in zip(reversed(parts), reversed([x.lower() for x in chain])):
            if a != b:
                break
            s += 1
        return s
    return max(cands, key=score) if cands else None


def winpath(p):
    rel = os.path.relpath(p, os.path.join(PREFIX, "drive_c"))
    return "C:\\" + rel.replace("/", "\\")


def component_guid(value):
    if value and not GUID.fullmatch(value):
        raise ValueError(f"invalid Windows Installer GUID {value!r}")
    return value.upper()


def registration_jobs(msi, legacy_files, get_tool):
    available = set(read_msi(msi, "tables").splitlines())
    registrations = []
    for kind, name in (("regsvr32", "SWRegSvr"), ("regasm", "SWRegAsm"), ("regtlb", "SWRegTlb")):
        if name in available:
            registrations.extend((kind, row) for row in table(msi, name, "Component_"))
    if not registrations:
        return []
    comps = {r["Component"]: r for r in table(msi, "Component", "Component", "KeyPath", "Directory_")}
    files = {r["File"]: r for r in table(msi, "File", "File", "FileName")}
    dirs = {r["Directory"]: r for r in table(msi, "Directory", "Directory", "DefaultDir")}
    product = ""
    if "Property" in available:
        props = {r["Property"]: r["Value"] for r in table(msi, "Property", "Property", "Value")}
        product = component_guid(props.get("ProductCode", ""))

    entries = []
    for kind, row in registrations:
        comp = comps.get(row["Component_"])
        if not comp or comp["KeyPath"] not in files:
            continue
        name = long_name(files[comp["KeyPath"]]["FileName"])
        entries.append((kind, row, name, comp["Directory_"], component_guid(comp.get("ComponentId", ""))))

    components = list(dict.fromkeys(component for _, _, _, _, component in entries if component))
    installed = installed_component_paths(get_tool(), product, components) if product and components else {}
    jobs = []
    for kind, row, name, directory, component in entries:
        if product and component:
            path = installed.get(component)
        else:
            local = pick(legacy_files().get(name.lower(), []), dir_chain(dirs, directory))
            path = winpath(local) if local else None
        order = int(row.get("Order") or 0)
        jobs.append((order, kind, name, path, row.get("Arguments", "")))
    return jobs


def run_registration(cmd, *, quiet=True):
    output = subprocess.DEVNULL if quiet else None
    try:
        return subprocess.run(cmd, stdout=output, stderr=output, timeout=180).returncode
    except subprocess.TimeoutExpired:
        return "timeout"


def register_components(jobs, tool):
    ok = fail = missing = 0
    for _, kind, name, windows_path, args in sorted(jobs, key=lambda j: j[0]):
        if not windows_path:
            print(f"missing   {name}")
            missing += 1
            continue
        if kind == "regtlb":
            rc = (run_registration([WINE, tool, "--register-tlb", windows_path], quiet=False)
                  if tool else "helper unavailable")
        elif kind == "regsvr32":
            args = args.strip()
            rc = run_registration([WINE, "regsvr32", "/s"] + ([args] if args else []) + [windows_path])
        else:
            rc = run_registration([WINE, REGASM, "/codebase", "/silent", windows_path])
            if rc == 100:   # "not a valid .NET assembly": built for x86 only
                rc = run_registration([WINE, REGASM32, "/codebase", "/silent", windows_path])
        print(f"{'ok' if rc == 0 else 'FAIL ' + str(rc):12} {kind:8} {windows_path}")
        if rc == 0:
            ok += 1
        else:
            fail += 1
    return ok, fail, missing


def main():
    # the add-ins import SOLIDWORKS' own DLLs (sldappu.dll, ...) from the SOLIDWORKS folder: put it on
    # the DLL search path, as the installer's SWRegistration does
    sw = r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS"
    os.environ["WINEPATH"] = sw + (";" + os.environ["WINEPATH"] if os.environ.get("WINEPATH") else "")
    legacy_files = cache(index_files)
    jobs = []
    failed_packages = 0
    with ExitStack() as resources:
        @cache
        def get_tool():
            return build_registration_tool(resources)

        for msi in sys.argv[1:]:
            try:
                jobs.extend(registration_jobs(msi, legacy_files, get_tool))
            except (OSError, RuntimeError, ValueError) as exc:
                print(f"cannot prepare registrations from {msi}: {exc}", file=sys.stderr)
                failed_packages += 1
        needs_tlb = any(kind == "regtlb" and path for _, kind, _, path, _ in jobs)
        tool = get_tool() if needs_tlb else None
        ok, fail, missing = register_components(jobs, tool)
    addins, failed_addins = addin_entries()
    print(f"registered {ok}, failed {fail}, not installed {missing}, failed packages {failed_packages}, "
          f"add-ins {addins}, failed add-ins {failed_addins}")
    return 1 if failed_packages or failed_addins or (needs_tlb and not tool) else 0


# Add-ins whose Tools > Add-Ins entry SOLIDWORKS' installer writes from values it is given (OEM registry
# rows with [CWCLSID], [CMCLSID]) or that SOLIDWORKS itself sets up. Simulation's DllRegisterServer cannot
# run outside SOLIDWORKS (it needs the application object), so its COM class is written here too.
# (title, DLL below the SOLIDWORKS folder, CLSID or None = find it from the DLL's registered class)
ADDINS = [
    ("SOLIDWORKS Simulation", r"Simulation\cosworks.dll", "{8E35F50D-F754-48C5-992C-1F4144A9E591}"),
    ("SOLIDWORKS Motion", "cmotionsw.dll", None),
    ("SOLIDWORKS Toolbox Library", r"Toolbox\SwBrowser.dll", None),
]


def reg_add(key, value, data, typ="REG_SZ"):
    args = [WINE, "reg", "add", key] + (["/ve"] if value is None else ["/v", value]) + \
           ["/t", typ, "/d", str(data), "/f"]
    rc = run_registration(args)
    if rc != 0:
        print(f"reg add failed ({rc}): {key} {value}", file=sys.stderr)
    return rc == 0


def registered_servers():
    """Map installed DLL paths to their CLSIDs in the live 64-bit registry."""
    root = r"HKEY_LOCAL_MACHINE\Software\Classes\CLSID"
    try:
        result = subprocess.run([WINE, "reg", "query", root, "/s", "/ve", "/reg:64"],
                                check=True, capture_output=True, text=True, errors="replace", timeout=60)
    except (OSError, subprocess.SubprocessError) as exc:
        print(f"cannot query 64-bit in-process COM servers: {exc}", file=sys.stderr)
        return {}
    inproc = re.compile(re.escape(root) + r"\\(\{[0-9A-F-]{36}\})\\InprocServer32\n"
                        r"[ \t]+[^\n]+?[ \t]+REG_SZ[ \t]+([^\n]+)", re.IGNORECASE)
    servers = {}
    for clsid, dll in inproc.findall(result.stdout):
        dll = dll.strip().strip('"').removeprefix("\\\\?\\")
        servers.setdefault(ntpath.normcase(ntpath.normpath(dll)), clsid)
    return servers


def addin_entries():
    sw = r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS"
    servers = None
    ok = fail = 0
    for title, rel, clsid in ADDINS:
        dll = sw + "\\" + rel
        if not os.path.exists(os.path.join(PREFIX, "drive_c", "Program Files", "SOLIDWORKS Corp", "SOLIDWORKS", *rel.split("\\"))):
            continue
        if clsid:
            key = r"HKLM\Software\Classes\CLSID" + "\\" + clsid
            server_key = key + r"\InprocServer32"
            if not (reg_add(key, None, title)
                    and reg_add(server_key, None, dll)
                    and reg_add(server_key, "ThreadingModel", "Apartment")):
                fail += 1
                continue
        else:
            if servers is None:
                servers = registered_servers()
            clsid = servers.get(ntpath.normcase(dll))
            if not clsid:
                # The core MSI registers the Toolbox server relative to INSTALLDIR.
                clsid = servers.get(ntpath.normcase(rel))
                if clsid:
                    server_key = rf"HKLM\Software\Classes\CLSID\{clsid}\InprocServer32"
                    if not reg_add(server_key, None, dll):
                        fail += 1
                        continue
        if not clsid:
            print(f"no class registered for {title} ({rel})", file=sys.stderr)
            fail += 1
            continue
        key = r"HKLM\Software\SolidWorks\AddIns" + "\\" + clsid
        application = r"HKLM\Software\SolidWorks\Applications" + "\\" + title
        if not (reg_add(key, None, 0, "REG_DWORD")
                and reg_add(key, "Title", title)
                and reg_add(key, "Description", title)
                and reg_add(application, "CLSID", clsid)):
            fail += 1
            continue
        print(f"add-in entry: {title} {clsid}")
        ok += 1
    return ok, fail


if __name__ == "__main__":
    sys.exit(main())
