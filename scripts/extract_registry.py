#!/usr/bin/env python3
"""Extract SOLIDWORKS-related registry keys from offline Windows hives into .reg files
that can be imported into a Wine prefix with `wine regedit /S`.

Usage: extract_registry.py <hives dir (SOFTWARE, SYSTEM, NTUSER.DAT)> <windows user> <outdir>

- Whole vendor trees (SolidWorks, FLEXlm, WebView2 client keys) are exported as-is.
- COM registrations (CLSID / TypeLib / Interface / AppID / ProgID / file types) are
  harvested by scanning for references to SOLIDWORKS install folders.
- Add-in registrations whose DLL is not present in the copied install are dropped.
- Licensing service definitions (FlexNet, SolidWorks Licensing Service) come from SYSTEM.

The output contains the SOLIDWORKS serial number: keep it out of version control.
"""
import os
import re
import sys
from regipy.registry import RegistryHive

HIVES, WINUSER, OUT = sys.argv[1:4]
SOFTWARE = os.path.join(HIVES, "SOFTWARE")
SYSTEM = os.path.join(HIVES, "SYSTEM")
NTUSER = os.path.join(HIVES, "NTUSER.DAT")

SW_PATH_RE = re.compile(
    r"(solidworks corp|solidworks shared|solidworks data|\\edrawings|macrovision shared|sldworks|swdocumentmgr)",
    re.I)

# Product folders that were NOT copied: anything referencing them is skipped.
MISSING_DIRS = ["solidworks cam", "solidworks flow simulation", "solidworks plastics",
                "solidworks visualize", "solidworks pdm", "solidworks manage", "solidworks electrical",
                "solidworks composer", "solidworks inspection", "circuitworks"]

REGTYPE = {"REG_NONE": 0, "REG_SZ": 1, "REG_EXPAND_SZ": 2, "REG_BINARY": 3, "REG_DWORD": 4,
           "REG_DWORD_BIG_ENDIAN": 5, "REG_LINK": 6, "REG_MULTI_SZ": 7, "REG_RESOURCE_LIST": 8,
           "REG_FULL_RESOURCE_DESCRIPTOR": 9, "REG_RESOURCE_REQUIREMENTS_LIST": 10, "REG_QWORD": 11}


def esc(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')


def hexdump(prefix, data):
    return prefix + ",".join(f"{b:02x}" for b in data)


def to_bytes(v):
    if isinstance(v, (bytes, bytearray)):
        return bytes(v)
    if isinstance(v, str):
        # regipy may return hex strings for binary data
        try:
            return bytes.fromhex(v)
        except ValueError:
            return v.encode("utf-16-le")
    if v is None:
        return b""
    return bytes(str(v), "utf-8")


def fmt_value(v):
    name = v.name
    namefmt = "@" if name in ("(default)", "") else f'"{esc(name)}"'
    t = v.value_type
    val = v.value
    try:
        if t == "REG_SZ":
            if val is None:
                val = ""
            if isinstance(val, bytes):
                val = val.decode("utf-16-le", "ignore")
            val = str(val).split("\x00")[0]
            return f'{namefmt}="{esc(val)}"'
        if t == "REG_EXPAND_SZ":
            s = val if isinstance(val, str) else to_bytes(val).decode("utf-16-le", "ignore")
            s = (s or "").split("\x00")[0]
            return f"{namefmt}=" + hexdump("hex(2):", (s + "\x00").encode("utf-16-le"))
        if t == "REG_MULTI_SZ":
            items = val if isinstance(val, list) else ([] if val is None else [str(val)])
            data = "".join(str(i) + "\x00" for i in items) + "\x00"
            return f"{namefmt}=" + hexdump("hex(7):", data.encode("utf-16-le"))
        if t == "REG_DWORD":
            return f"{namefmt}=dword:{int(val) & 0xffffffff:08x}"
        if t == "REG_QWORD":
            return f"{namefmt}=" + hexdump("hex(b):", int(val).to_bytes(8, "little", signed=False))
        code = REGTYPE.get(t, 0)
        data = to_bytes(val)
        return f"{namefmt}=" + hexdump("hex:" if code == 3 else f"hex({code:x}):", data)
    except Exception as e:  # never abort the whole export on one odd value
        sys.stderr.write(f"warn: value {name!r} type {t}: {e}\n")
        return None


def key_text(key, regpath):
    lines = [f"[{regpath}]"]
    for v in key.iter_values(trim_values=False):
        s = fmt_value(v)
        if s:
            lines.append(s)
    return lines


def walk(hive, hpath, regpath, out, skip=None):
    try:
        key = hive.get_key(hpath)
    except Exception:
        return False
    _walk_key(key, regpath, out, skip)
    return True


def _walk_key(key, regpath, out, skip):
    if skip and skip(regpath, key):
        return
    out.extend(key_text(key, regpath))
    out.append("")
    for sk in key.iter_subkeys():
        _walk_key(sk, f"{regpath}\\{sk.name}", out, skip)


def subtree_strings(key, depth=0):
    """All value strings in a key subtree (for reference scanning)."""
    res = []
    for v in key.iter_values(trim_values=False):
        if isinstance(v.value, str):
            res.append(v.value)
        elif isinstance(v.value, list):
            res.extend(str(x) for x in v.value)
    if depth < 4:
        for sk in key.iter_subkeys():
            res.append(sk.name)
            res.extend(subtree_strings(sk, depth + 1))
    return res


def refs_missing(strings):
    low = " ".join(strings).lower()
    return any(d in low for d in MISSING_DIRS)


def write_reg(path, lines):
    with open(path, "w", encoding="utf-16") as f:  # regedit expects UTF-16 LE BOM for v5
        f.write("Windows Registry Editor Version 5.00\r\n\r\n")
        f.write("\r\n".join(lines) + "\r\n")
    print(f"wrote {path}: {sum(1 for l in lines if l.startswith('['))} keys")


def main():
    os.makedirs(OUT, exist_ok=True)
    sw = RegistryHive(SOFTWARE)
    nt = RegistryHive(NTUSER)

    # 1) Vendor trees in HKLM
    def addin_skip(regpath, key):
        # Drop AddIns entries pointing at products we did not copy
        if re.search(r"\\AddIns\\\{", regpath, re.I):
            return refs_missing(subtree_strings(key))
        return False

    hklm = []
    for hp, rp in [
        (r"\SolidWorks", r"HKEY_LOCAL_MACHINE\Software\SolidWorks"),
        (r"\WOW6432Node\SolidWorks", r"HKEY_LOCAL_MACHINE\Software\Wow6432Node\SolidWorks"),
        (r"\FLEXlm License Manager", r"HKEY_LOCAL_MACHINE\Software\FLEXlm License Manager"),
        (r"\WOW6432Node\FLEXlm License Manager", r"HKEY_LOCAL_MACHINE\Software\Wow6432Node\FLEXlm License Manager"),
        (r"\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
         r"HKEY_LOCAL_MACHINE\Software\Wow6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"),
        (r"\WOW6432Node\Microsoft\EdgeUpdate\ClientState\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
         r"HKEY_LOCAL_MACHINE\Software\Wow6432Node\Microsoft\EdgeUpdate\ClientState\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"),
    ]:
        ok = walk(sw, hp, rp, hklm, addin_skip)
        print(("ok   " if ok else "miss ") + hp)
    write_reg(os.path.join(OUT, "10-hklm-vendor.reg"), hklm)

    # 2) COM registrations
    com = []
    clsids, typelibs, appids = set(), set(), set()
    for view, prefix in [("", ""), (r"\WOW6432Node", r"\Wow6432Node")]:
        try:
            ck = sw.get_key(rf"\Classes{view}\CLSID")
        except Exception:
            continue
        n = 0
        for c in ck.iter_subkeys():
            strs = subtree_strings(c)
            joined = " ".join(strs)
            if SW_PATH_RE.search(joined) and not refs_missing(strs):
                clsids.add(c.name.upper())
                _walk_key(c, rf"HKEY_LOCAL_MACHINE\Software\Classes{prefix}\CLSID\{c.name}", com, None)
                for v in c.iter_values(trim_values=False):
                    if v.name == "AppID" and isinstance(v.value, str):
                        appids.add(v.value.upper())
                n += 1
        print(f"CLSID{view}: {n}")
    for view, prefix in [("", ""), (r"\WOW6432Node", r"\Wow6432Node")]:
        try:
            tk = sw.get_key(rf"\Classes{view}\TypeLib")
        except Exception:
            continue
        n = 0
        for t in tk.iter_subkeys():
            strs = subtree_strings(t)
            if SW_PATH_RE.search(" ".join(strs)) and not refs_missing(strs):
                typelibs.add(t.name.upper())
                _walk_key(t, rf"HKEY_LOCAL_MACHINE\Software\Classes{prefix}\TypeLib\{t.name}", com, None)
                n += 1
        print(f"TypeLib{view}: {n}")
    for view, prefix in [("", ""), (r"\WOW6432Node", r"\Wow6432Node")]:
        try:
            ik = sw.get_key(rf"\Classes{view}\Interface")
        except Exception:
            continue
        n = 0
        for i in ik.iter_subkeys():
            hit = False
            for sk in i.iter_subkeys():
                if sk.name.lower() == "typelib":
                    for v in sk.iter_values(trim_values=False):
                        if v.name in ("(default)", "") and isinstance(v.value, str) and v.value.upper() in typelibs:
                            hit = True
            if hit:
                _walk_key(i, rf"HKEY_LOCAL_MACHINE\Software\Classes{prefix}\Interface\{i.name}", com, None)
                n += 1
        print(f"Interface{view}: {n}")
    try:
        ak = sw.get_key(r"\Classes\AppID")
        for a in ak.iter_subkeys():
            if a.name.upper() in appids:
                _walk_key(a, rf"HKEY_LOCAL_MACHINE\Software\Classes\AppID\{a.name}", com, None)
    except Exception:
        pass
    # ProgIDs + file extensions / file types
    ck = sw.get_key(r"\Classes")
    sw_ext = re.compile(r"^\.(sld|slddrw|sldprt|sldasm|sldlfp|sldblk|sldmat|sldstd|sldclr|slddrt|drwdot|prtdot|asmdot|easm|eprt|edrw|swb|swp|sldftp|sldreg|sldsffvt)", re.I)
    nprog = 0
    for k in ck.iter_subkeys():
        name = k.name
        if name.upper() in ("CLSID", "TYPELIB", "INTERFACE", "APPID", "WOW6432NODE", "INSTALLER"):
            continue
        take = False
        if sw_ext.match(name) or name.lower().startswith(("sldworks", "solidworks", "swdocumentmgr", "edrawings")):
            take = True
        else:
            # ProgID whose CLSID is one of ours
            for sk in k.iter_subkeys():
                if sk.name.upper() == "CLSID":
                    for v in sk.iter_values(trim_values=False):
                        if isinstance(v.value, str) and v.value.upper() in clsids:
                            take = True
        if take:
            strs = subtree_strings(k)
            if not refs_missing(strs):
                _walk_key(k, rf"HKEY_LOCAL_MACHINE\Software\Classes\{name}", com, None)
                nprog += 1
    print(f"ProgIDs/filetypes: {nprog}")
    write_reg(os.path.join(OUT, "20-hklm-com.reg"), com)

    # 3) User settings (HKCU)
    hkcu = []
    for hp, rp in [
        (r"\Software\SolidWorks", r"HKEY_CURRENT_USER\Software\SolidWorks"),
        (r"\Software\FLEXlm License Manager", r"HKEY_CURRENT_USER\Software\FLEXlm License Manager"),
    ]:
        ok = walk(nt, hp, rp, hkcu, addin_skip)
        print(("ok   " if ok else "miss ") + hp)
    write_reg(os.path.join(OUT, "30-hkcu-user.reg"), hkcu)

    # 4) Licensing services
    export_services(SYSTEM, OUT, ["FlexNet Licensing Service 64", "SolidWorks Licensing Service"])


def export_services(system_hive, outdir, names):
    """Export Windows service definitions (from the SYSTEM hive) for the given service names."""
    h = RegistryHive(system_hive)
    cur = [v.value for v in h.get_key(r"\Select").iter_values() if v.name == "Current"][0]
    lines = []
    for n in names:
        ok = walk(h, rf"\ControlSet{cur:03d}\Services\{n}",
                  rf"HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\{n}", lines)
        print(("ok   " if ok else "miss ") + n)
    write_reg(os.path.join(outdir, "40-hklm-services.reg"), lines)


if __name__ == "__main__":
    main()
