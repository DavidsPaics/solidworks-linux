"""Exercise the removal of icons that crashed SOLIDWORKS sessions left in the Temp folder."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import time
import unittest


REPO = Path(__file__).resolve().parents[1]
PNG = b"\x89PNG\r\n\x1a\nicon"


class OldIconTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        self.temp = self.root / "prefix/drive_c/users/John Doe/AppData/Local/Temp"
        self.temp.mkdir(parents=True)

    def add(self, name, content=PNG, hours=48):
        path = self.temp / name
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(content)
        then = time.time() - hours * 3600
        os.utime(path, (then, then))

    def clean(self, busy="return 1"):
        env = os.environ | {
            "SWL_DATA": str(self.root), "SWL_LOGS": str(self.root / "logs"),
            "SWL_WINE_DIR": str(self.root / "wine"), "WINEPREFIX": str(self.root / "prefix"),
        }
        script = f'set -euo pipefail; source "{REPO}/lib/common.sh"; swl_prefix_busy() {{ {busy}; }}; swl_remove_old_icons'
        subprocess.run(["bash", "-c", script], env=env, check=True)
        return sorted(str(p.relative_to(self.temp)) for p in self.temp.rglob("*") if p.is_file())

    def test_only_old_icons_are_removed(self):
        self.add("swtE3B0.tmp")
        self.add("swt7.tmp")
        self.add("swpt_072ecc6d-fb96-4c98-bd5c-ac69dd7e3c4c.tmp")
        keep = {
            "swt1234.tmp": dict(hours=0.5),                  # may belong to a session that just crashed
            "swt4321.tmp": dict(content=b"SldPart\n" + PNG[1:]),
            "swt12345.tmp": {}, "xswt1234.tmp": {}, "swt1234.tmp.SLDPRT": {}, "swpt_notes.tmp": {},
            "swx680/swtE3B0.tmp": {},                        # auto-recovery folder
        }
        for name, options in keep.items():
            self.add(name, **options)
        self.assertEqual(self.clean(), sorted(keep))

    def test_nothing_is_removed_while_a_program_runs(self):
        self.add("swtE3B0.tmp")
        self.assertEqual(self.clean(busy="return 0"), ["swtE3B0.tmp"])

    def test_empty_folder(self):
        self.assertEqual(self.clean(), [])


if __name__ == "__main__":
    unittest.main()
