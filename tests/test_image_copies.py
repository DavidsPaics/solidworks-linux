"""Exercise the removal of old page-aligned library copies (patch 0125)."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import time
import unittest


REPO = Path(__file__).resolve().parents[1]


class ImageCopyTests(unittest.TestCase):
    def setUp(self):
        self.prefix = Path(self.enterContext(TemporaryDirectory())) / "my prefix"
        self.prefix.mkdir()

    def clean(self):
        env = os.environ | {"SWL_DATA": str(self.prefix.parent), "WINEPREFIX": str(self.prefix)}
        script = f'set -euo pipefail; source "{REPO}/lib/common.sh"; swl_remove_old_image_copies'
        subprocess.run(["bash", "-c", script], env=env, check=True)

    def test_only_unused_copies_are_removed(self):
        copies = self.prefix / "aligned-images"
        copies.mkdir()
        # days since the last use and since writing; without access times both are the same
        for name, used, written in (("old", 40, 90), ("used", 1, 90), ("new", 2, 2), ("no-atime", 40, 40)):
            (copies / name).write_text(name)
            os.utime(copies / name, tuple(time.time() - days * 86400 for days in (used, written)))
        other = self.prefix / "system.reg"
        other.write_text("registry")
        os.utime(other, (0, 0))
        self.clean()
        self.assertEqual(sorted(p.name for p in copies.iterdir()), ["new", "used"])
        self.assertTrue(other.exists())

    def test_without_copies(self):
        self.clean()
        self.assertEqual(list(self.prefix.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
