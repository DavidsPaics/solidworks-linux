"""Check registration lookup and handling of missing or broken MSI tables."""

import contextlib
import io
import os
from pathlib import Path
import runpy
import subprocess
import sys
import unittest
from unittest.mock import patch


class RegistrationTests(unittest.TestCase):
    def setUp(self):
        script = Path(__file__).resolve().parents[1] / "scripts/swregister.py"
        with patch.dict(os.environ, {"WINEPREFIX": "/unused/wine-prefix"}):
            self.register = runpy.run_path(str(script))

    def test_prefers_the_installed_directory_for_a_duplicate_dll(self):
        directories = {
            "TARGETDIR": {"DefaultDir": "SourceDir"},
            "Company": {"DefaultDir": "SOLIDW~1|SOLIDWORKS Corp", "Directory_Parent": "TARGETDIR"},
            "Payload": {"DefaultDir": ".:SETUP~1|Setup", "Directory_Parent": "Company"},
            "Installed": {"DefaultDir": "SW~1|SOLIDWORKS:MEDIA~1|Media", "Directory_Parent": "Payload"},
        }
        company = "/unused/wine-prefix/drive_c/Program Files/SOLIDWORKS Corp"
        source = f"{company}/Setup/Media/Registration Probe.dll"
        target = f"{company}/SOLIDWORKS/Registration Probe.dll"

        chain = self.register["dir_chain"](directories, "Installed")
        self.assertEqual(chain, ["SOLIDWORKS Corp", "SOLIDWORKS"])
        self.assertEqual(self.register["pick"]([source, target], chain), target)
        self.assertEqual(self.register["long_name"]("PROBE~1.DLL|Registration Probe.dll"),
                         "Registration Probe.dll")

    def test_valid_package_without_registration_tables_has_no_jobs(self):
        result = subprocess.CompletedProcess([], 0, stdout=b"File\nFeature\n")
        with patch("subprocess.run", return_value=result) as run:
            self.assertEqual(self.register["registration_jobs"]("viewer.msi", None, None), [])
        run.assert_called_once_with(["msiinfo", "tables", "viewer.msi"],
                                    check=True, capture_output=True)

    def test_property_table_preserves_line_feeds_inside_crlf_rows(self):
        exported = (b"Property\tValue\r\ns72\tL0\r\nProperty\tProperty\r\n"
                    b"ProductDescription\tfirst line\nsecond line\r\nProductCode\tproduct-id\r\n")
        with patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0, stdout=exported)) as run:
            rows = self.register["table"]("fixture.msi", "Property", "Property", "Value")
        self.assertEqual(rows, [
            {"Property": "ProductDescription", "Value": "first line\nsecond line"},
            {"Property": "ProductCode", "Value": "product-id"},
        ])
        run.assert_called_once_with(["msiinfo", "export", "fixture.msi", "Property"],
                                    check=True, capture_output=True)

    def test_unreadable_package_is_reported_without_skipping_other_packages(self):
        def msiinfo(args, **kwargs):
            if args[2] == "broken.msi":
                raise subprocess.CalledProcessError(1, args, stderr=b"unable to open package\n")
            return subprocess.CompletedProcess(args, 0, stdout=b"Feature\n")

        stdout, stderr = io.StringIO(), io.StringIO()
        with (patch("subprocess.run", side_effect=msiinfo) as run,
              patch.object(sys, "argv", ["swregister.py", "broken.msi", "viewer.msi"]),
              patch.dict(os.environ, {}),
              contextlib.redirect_stdout(stdout),
              contextlib.redirect_stderr(stderr)):
            self.assertEqual(self.register["main"](), 1)
        self.assertIn("broken.msi: msiinfo tables failed (1)", stderr.getvalue())
        self.assertIn("failed packages 1", stdout.getvalue())
        self.assertEqual([call.args[0][2] for call in run.call_args_list], ["broken.msi", "viewer.msi"])

    def test_present_registration_table_requires_component_column(self):
        listing = subprocess.CompletedProcess([], 0, stdout=b"SWRegSvr\n")
        export = subprocess.CompletedProcess([], 0, stdout=b"Order\ni2\nSWRegSvr\tOrder\n1\n")
        with patch("subprocess.run", side_effect=[listing, export]):
            with self.assertRaisesRegex(RuntimeError, "SWRegSvr table missing columns Component_"):
                self.register["registration_jobs"]("invalid.msi", None, None)

    def test_prefers_registered_component_path_and_skips_uninstalled_component(self):
        product = "{C0FEE111-BD92-4C5B-B953-B032ABD74822}"
        required = "{BEA00000-FEE1-4EA1-AF15-60DF84647112}"
        optional = "{BEA00000-FEE1-4EA1-AF15-60DF84647113}"
        installed = r"C:\Custom Path\Installed.dll"
        tables = {
            "SWRegSvr": [{"Component_": "Core", "Order": "1"},
                         {"Component_": "Extra", "Order": "2"}],
            "Component": [{"Component": "Core", "ComponentId": required.lower(),
                           "KeyPath": "Installed", "Directory_": "INSTALLDIR"},
                          {"Component": "Extra", "ComponentId": optional,
                           "KeyPath": "Unselected", "Directory_": "INSTALLDIR"}],
            "File": [{"File": "Installed", "FileName": "Installed.dll"},
                     {"File": "Unselected", "FileName": "Unselected.dll"}],
            "Directory": [{"Directory": "INSTALLDIR", "DefaultDir": "SOLIDWORKS"}],
            "Property": [{"Property": "ProductCode", "Value": product}],
        }
        get_jobs = self.register["registration_jobs"]
        tool = r"C:\swregister-helper.exe"

        def unexpected_scan():
            self.fail("components with MSI identifiers should never use filename search")

        with (patch.dict(get_jobs.__globals__, {
                "read_msi": lambda *_: "\n".join(tables),
                "table": lambda _, name, *columns: tables[name],
        }), patch("subprocess.run", return_value=subprocess.CompletedProcess(
                [], 0, stdout=f"{required}\t{installed}\n")) as run):
            jobs = get_jobs("fixture.msi", unexpected_scan, lambda: tool)

        self.assertEqual(jobs, [(1, "regsvr32", "Installed.dll", installed, ""),
                                (2, "regsvr32", "Unselected.dll", None, "")])
        run.assert_called_once_with([self.register["WINE"], tool, "--components", product, required, optional],
                                    capture_output=True, check=True, encoding="utf-8", timeout=60)

    def test_regsvr32_ignores_blank_msi_arguments(self):
        path = r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\fixture.dll"
        register = self.register["register_components"]
        with (patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0)) as run,
              contextlib.redirect_stdout(io.StringIO())):
            self.assertEqual(register([(1, "regsvr32", "fixture.dll", path, " \t ")], None), (1, 0, 0))
        run.assert_called_once_with([self.register["WINE"], "regsvr32", "/s", path],
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=180)

    def test_motion_uses_the_live_64_bit_class_at_its_installed_path(self):
        root = r"HKEY_LOCAL_MACHINE\Software\Classes\CLSID"
        duplicate = "{00000000-AA00-4FFF-8000-72434F487331}"
        installed = "{FFFFFFFF-AA00-4FFF-8000-72434F487331}"
        result = subprocess.CompletedProcess([], 0, stdout=(
            f"{root}\\{duplicate}\\InprocServer32\n"
            r"    (Default)    REG_SZ    C:\Program Files\Other Product\cmotionsw.dll" "\n\n"
            f"{root}\\{installed}\\InprocServer32\n"
            r'    (Default)    REG_SZ    "\\?\c:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\CMOTIONSW.dll"' "\n"
        ))
        entries = self.register["addin_entries"]
        with (patch.dict(entries.__globals__, {"ADDINS": [("Motion", "cmotionsw.dll", None)]}),
              patch("os.path.exists", return_value=True),
              patch("subprocess.run", return_value=result) as run,
              contextlib.redirect_stdout(io.StringIO())):
            entries()
        commands = [call.args[0] for call in run.call_args_list]
        self.assertEqual(commands[0][1:], ["reg", "query", root, "/s", "/ve", "/reg:64"])
        self.assertIn(installed, commands[-1])
        self.assertTrue(all(duplicate not in " ".join(command) for command in commands))

    def test_repairs_the_msi_relative_toolbox_server_path(self):
        root = r"HKEY_LOCAL_MACHINE\Software\Classes\CLSID"
        clsid = "{ED783340-D5DB-11D4-BD5A-00C04F019809}"
        result = subprocess.CompletedProcess([], 0, stdout=(
            f"{root}\\{clsid}\\InprocServer32\n"
            r"    (Default)    REG_SZ    .\toolbox\swbrowser.dll" "\n"
        ))
        entries = self.register["addin_entries"]
        toolbox = self.register["ADDINS"][2]
        with (patch.dict(entries.__globals__, {"ADDINS": [toolbox]}),
              patch("os.path.exists", return_value=True),
              patch("subprocess.run", return_value=result) as run,
              contextlib.redirect_stdout(io.StringIO())):
            self.assertEqual(entries(), (1, 0))
        commands = [call.args[0] for call in run.call_args_list]
        self.assertEqual(commands[1][1:], [
            "reg", "add", rf"HKLM\Software\Classes\CLSID\{clsid}\InprocServer32", "/ve", "/t", "REG_SZ",
            "/d", r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\Toolbox\SwBrowser.dll", "/f",
        ])
        self.assertIn(clsid, commands[-1])

    def test_failed_addin_registry_write_is_reported_without_skipping_other_addins(self):
        simulation, motion, _ = self.register["ADDINS"]
        clsid = "{FFFFFFFF-AA00-4FFF-8000-72434F487331}"
        path = r"c:\program files\solidworks corp\solidworks\cmotionsw.dll"
        main = self.register["main"]
        stdout, stderr = io.StringIO(), io.StringIO()

        def registry(args, **kwargs):
            failed = simulation[2] in args[3] and args[3].endswith(r"\InprocServer32") and "/ve" in args
            return subprocess.CompletedProcess(args, int(failed))

        with (patch.dict(main.__globals__, {"ADDINS": [simulation, motion],
                                           "index_files": lambda: {},
                                           "registered_servers": lambda: {path: clsid}}),
              patch.object(sys, "argv", ["swregister.py"]),
              patch.dict(os.environ, {}),
              patch("os.path.exists", return_value=True),
              patch("subprocess.run", side_effect=registry) as run,
              contextlib.redirect_stdout(stdout),
              contextlib.redirect_stderr(stderr)):
            self.assertEqual(main(), 1)
        self.assertIn("reg add failed (1)", stderr.getvalue())
        self.assertNotIn("add-in entry: SOLIDWORKS Simulation", stdout.getvalue())
        self.assertIn("add-in entry: SOLIDWORKS Motion", stdout.getvalue())
        self.assertIn("add-ins 1, failed add-ins 1", stdout.getvalue())
        self.assertFalse(any(r"\AddIns" in call.args[0][3] and simulation[2] in call.args[0][3]
                             for call in run.call_args_list))

    def test_missing_type_library_helper_does_not_skip_dll_registration(self):
        root = r"C:\Program Files"
        jobs = [
            (1, "regtlb", "probe.tlb", root + r"\probe.tlb", ""),
            (2, "regsvr32", "probe.dll", root + r"\probe.dll", ""),
        ]
        main = self.register["main"]
        stdout = io.StringIO()
        with (patch.dict(main.__globals__, {"index_files": lambda: {},
                                           "registration_jobs": lambda *_: jobs,
                                           "build_registration_tool": lambda _: None}),
              patch.object(sys, "argv", ["swregister.py", "registration.msi"]),
              patch.dict(os.environ, {}),
              patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0)) as run,
              contextlib.redirect_stdout(stdout)):
            self.assertEqual(main(), 1)
        self.assertIn("FAIL helper unavailable", stdout.getvalue())
        self.assertIn("registered 1, failed 1", stdout.getvalue())
        run.assert_called_once()
        self.assertEqual(run.call_args.args[0][1:], ["regsvr32", "/s", r"C:\Program Files\probe.dll"])
