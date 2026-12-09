#!/usr/bin/env python3
"""Redo SOLIDWORKS' COM registrations after an install from media under Wine.

SOLIDWORKS MSIs (SOLIDWORKS, Flow Simulation, Plastics, CAM, ...) list the DLLs to register in their own
tables: SWRegSvr (regsvr32), SWRegAsm (RegAsm /codebase, .NET). Their SWRegistration custom action runs
them; under Wine it fails part-way (scripts/03b lets it continue so the install completes), and add-ins
such as Simulation and Motion are then missing from Tools > Add-Ins. This script runs the same
registrations itself, in the tables' order.

  swregister.py <msi> [<msi> ...]      (run with the SOLIDWORKS Wine environment: bin/sw-wine python3 ...)

Files are found by name under the prefix's Program Files folders; when a name occurs more than once the
candidate whose folders match the MSI's Directory table best wins. Prints one line per registration.
"""
import os, subprocess, sys
from collections import defaultdict

PREFIX = os.environ["WINEPREFIX"]
WINE = os.environ.get("WINE", "wine")
REGASM = r"C:\windows\Microsoft.NET\Framework64\v4.0.30319\RegAsm.exe"
ROOTS = ["Program Files", "Program Files (x86)", "SOLIDWORKS Data", "ProgramData"]


def table(msi, name):
    out = subprocess.run(["msiinfo", "export", msi, name], capture_output=True, text=True)
    if out.returncode != 0:
        return []
    lines = out.stdout.replace("\r", "").split("\n")
    if len(lines) < 3:
        return []
    cols = lines[0].split("\t")
    return [dict(zip(cols, l.split("\t"))) for l in lines[3:] if l]


def long_name(n):
    n = n.split(":")[-1]          # target:source
    return n.split("|")[-1]       # short|long


def dir_chain(dirs, d):
    """long folder names from the MSI root down to directory d (without '.' entries)"""
    out = []
    seen = set()
    while d and d in dirs and d not in seen:
        seen.add(d)
        n = long_name(dirs[d]["DefaultDir"])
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


def main():
    # the add-ins import SOLIDWORKS' own DLLs (sldappu.dll, ...) from the SOLIDWORKS folder: put it on
    # the DLL search path, as the installer's SWRegistration does
    sw = r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS"
    os.environ["WINEPATH"] = sw + (";" + os.environ["WINEPATH"] if os.environ.get("WINEPATH") else "")
    idx = index_files()
    jobs = []
    for msi in sys.argv[1:]:
        comps = {r["Component"]: r for r in table(msi, "Component")}
        files = {r["File"]: r for r in table(msi, "File")}
        dirs = {r["Directory"]: r for r in table(msi, "Directory")}
        for kind, t in (("regsvr32", "SWRegSvr"), ("regasm", "SWRegAsm")):
            for r in table(msi, t):
                c = comps.get(r["Component_"])
                if not c or c.get("KeyPath") not in files:
                    continue
                name = long_name(files[c["KeyPath"]]["FileName"])
                path = pick(idx.get(name.lower(), []), dir_chain(dirs, c["Directory_"]))
                order = int(r.get("Order") or 0)
                jobs.append((order, kind, name, path, r.get("Arguments", "")))
    ok = fail = missing = 0
    for order, kind, name, path, args in sorted(jobs, key=lambda j: j[0]):
        if not path:
            print(f"missing   {name}")
            missing += 1
            continue
        if kind == "regsvr32":
            cmd = [WINE, "regsvr32", "/s"] + ([args] if args else []) + [winpath(path)]
        else:
            cmd = [WINE, REGASM, "/codebase", "/silent", winpath(path)]
        try:
            rc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=180).returncode
        except subprocess.TimeoutExpired:
            rc = "timeout"
        print(f"{'ok' if rc == 0 else 'FAIL ' + str(rc):12} {kind:8} {winpath(path)}")
        if rc == 0:
            ok += 1
        else:
            fail += 1
    print(f"registered {ok}, failed {fail}, not installed {missing}")


if __name__ == "__main__":
    main()
