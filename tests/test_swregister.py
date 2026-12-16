"""Check registration lookup when an MSI uses distinct source and target names."""

import os
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch


class RegistrationPathTests(unittest.TestCase):
    def test_prefers_the_installed_directory_for_a_duplicate_dll(self):
        script = Path(__file__).resolve().parents[1] / "scripts/swregister.py"
        with patch.dict(os.environ, {"WINEPREFIX": "/unused/wine-prefix"}):
            register = runpy.run_path(str(script))

        directories = {
            "TARGETDIR": {"DefaultDir": "SourceDir"},
            "Company": {"DefaultDir": "SOLIDW~1|SOLIDWORKS Corp", "Directory_Parent": "TARGETDIR"},
            "Payload": {"DefaultDir": ".:SETUP~1|Setup", "Directory_Parent": "Company"},
            "Installed": {"DefaultDir": "SW~1|SOLIDWORKS:MEDIA~1|Media", "Directory_Parent": "Payload"},
        }
        company = "/unused/wine-prefix/drive_c/Program Files/SOLIDWORKS Corp"
        source = f"{company}/Setup/Media/Registration Probe.dll"
        target = f"{company}/SOLIDWORKS/Registration Probe.dll"

        chain = register["dir_chain"](directories, "Installed")
        self.assertEqual(chain, ["SOLIDWORKS Corp", "SOLIDWORKS"])
        self.assertEqual(register["pick"]([source, target], chain), target)
        self.assertEqual(register["long_name"]("PROBE~1.DLL|Registration Probe.dll"), "Registration Probe.dll")
