"""Check the desktop entry with a real desktop parser, without Wine."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest


REPO = Path(__file__).resolve().parents[1]


@unittest.skipUnless(shutil.which("gio") and shutil.which("desktop-file-validate"),
                     "GIO and desktop-file-validate are required")
class DesktopLauncherTests(unittest.TestCase):
    def test_special_characters_and_file_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            checkout = root / 'space $d `tick` "quote" \\slash %f =equal'
            (checkout / "bin").mkdir(parents=True)
            (checkout / "lib").mkdir()
            launcher = checkout / "bin/solidworks"
            shutil.copy2(REPO / "bin/solidworks", launcher)
            shutil.copy2(REPO / "lib/common.sh", checkout / "lib/common.sh")
            trace = root / "trace"
            env = os.environ | {"XDG_DATA_HOME": str(root / "xdg"), "TRACE": str(trace)}
            subprocess.run([launcher, "--install-desktop"], env=env, check=True,
                           capture_output=True)
            desktop = root / "xdg/applications/solidworks-linux.desktop"
            subprocess.run(["desktop-file-validate", desktop], check=True, capture_output=True)
            self.assertIn("\nIcon=applications-engineering\n", desktop.read_text())   # no SLDWORKS.exe here

            launcher.write_text(
                '#!/bin/sh\nprintf "%s\\n" "$0" "$@" > "$TRACE.tmp"\n'
                'mv -- "$TRACE.tmp" "$TRACE"\n'
            )
            launcher.chmod(0o755)
            files = [root / "a part.SLDPRT", root / "another part.SLDASM"]
            for file in files:
                file.touch()
            subprocess.run(["gio", "launch", desktop, *files], env=env, check=True,
                           capture_output=True, timeout=10)
            for _ in range(50):
                if trace.exists():
                    break
                time.sleep(0.1)
            self.assertEqual(trace.read_text().splitlines(), list(map(str, [launcher, *files])))


if __name__ == "__main__":
    unittest.main()
