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
        result = subprocess.CompletedProcess([], 0, stdout="File\nFeature\n")
        with patch("subprocess.run", return_value=result) as run:
            self.assertEqual(self.register["registration_jobs"]("viewer.msi", {}), [])
        run.assert_called_once_with(["msiinfo", "tables", "viewer.msi"],
                                    check=True, capture_output=True, text=True)

    def test_unreadable_package_is_reported_without_skipping_other_packages(self):
        def msiinfo(args, **kwargs):
            if args[2] == "broken.msi":
                raise subprocess.CalledProcessError(1, args, stderr="unable to open package\n")
            return subprocess.CompletedProcess(args, 0, stdout="Feature\n")

        stdout, stderr = io.StringIO(), io.StringIO()
        with (patch("subprocess.run", side_effect=msiinfo) as run,
              patch.object(sys, "argv", ["swregister.py", "broken.msi", "viewer.msi"]),
              patch.dict(os.environ, {}),
              contextlib.redirect_stdout(stdout),
              contextlib.redirect_stderr(stderr)):
            self.assertEqual(self.register["main"](), 1)
        self.assertIn("broken.msi: msiinfo tables failed (1)", stderr.getvalue())
        self.assertIn("unreadable packages 1", stdout.getvalue())
        self.assertEqual([call.args[0][2] for call in run.call_args_list], ["broken.msi", "viewer.msi"])

    def test_present_registration_table_requires_component_column(self):
        listing = subprocess.CompletedProcess([], 0, stdout="SWRegSvr\n")
        export = subprocess.CompletedProcess([], 0, stdout="Order\ni2\nSWRegSvr\tOrder\n1\n")
        with patch("subprocess.run", side_effect=[listing, export]):
            with self.assertRaisesRegex(RuntimeError, "SWRegSvr table missing columns Component_"):
                self.register["registration_jobs"]("invalid.msi", {})

    def test_missing_type_library_helper_does_not_skip_dll_registration(self):
        root = "/unused/wine-prefix/drive_c/Program Files"
        jobs = [
            (1, "regtlb", "probe.tlb", f"{root}/probe.tlb", ""),
            (2, "regsvr32", "probe.dll", f"{root}/probe.dll", ""),
        ]
        main = self.register["main"]
        stdout = io.StringIO()
        with (patch.dict(main.__globals__, {"index_files": lambda: {},
                                           "registration_jobs": lambda *_: jobs,
                                           "build_tlb_tool": lambda _: None}),
              patch.object(sys, "argv", ["swregister.py", "registration.msi"]),
              patch.dict(os.environ, {}),
              patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0)) as run,
              contextlib.redirect_stdout(stdout)):
            self.assertEqual(main(), 1)
        self.assertIn("FAIL helper unavailable", stdout.getvalue())
        self.assertIn("registered 1, failed 1", stdout.getvalue())
        run.assert_called_once()
        self.assertEqual(run.call_args.args[0][1:], ["regsvr32", "/s", r"C:\Program Files\probe.dll"])
