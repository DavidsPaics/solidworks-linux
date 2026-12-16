"""Check that searching a Wine prefix skips the drive mapped outside it."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[1]


@unittest.skipUnless(shutil.which("rg"), "ripgrep is required")
class WineSearchTests(unittest.TestCase):
    def test_launcher_ignores_z_drive_and_preserves_existing_rules(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "prefix"
            devices = prefix / "dosdevices"
            devices.mkdir(parents=True)
            ignore = devices / ".ignore"
            ignore.write_text("*.old")

            local = prefix / "drive_c"
            local.mkdir()
            (local / "inside.txt").touch()
            (local / "unused.old").touch()
            (devices / "c:").symlink_to(local, target_is_directory=True)
            outside = root / "mock_host"
            outside.mkdir()
            (outside / "outside.txt").touch()
            z_drive = devices / "z:"
            z_drive.symlink_to(outside, target_is_directory=True)

            wine = root / "wine/bin/wine"
            wine.parent.mkdir(parents=True)
            wine.write_text("#!/bin/sh\nexit 0\n")
            wine.chmod(0o755)
            env = os.environ | {"WINEPREFIX": str(prefix), "SWL_WINE_DIR": str(root / "wine")}
            for _ in range(2):
                subprocess.run([REPO / "bin/sw-wine", "wine"], env=env, check=True, timeout=5)

            self.assertEqual(z_drive.readlink(), outside)
            self.assertEqual(ignore.read_text().splitlines(), ["*.old", "/z:"])
            result = subprocess.run(
                ["rg", "--no-config", "--files", "--hidden", "--follow", "dosdevices"],
                cwd=prefix, capture_output=True, text=True, check=True, timeout=5,
            )
            files = result.stdout.splitlines()
            self.assertIn("dosdevices/c:/inside.txt", files)
            self.assertNotIn("dosdevices/c:/unused.old", files)
            self.assertNotIn("dosdevices/z:/outside.txt", files)
