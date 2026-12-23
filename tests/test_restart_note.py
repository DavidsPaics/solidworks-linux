"""Check the note about a restart after a system update has replaced the running kernel."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[1]


class RestartNoteTests(unittest.TestCase):
    def note(self, modules):
        return subprocess.run(["bash", "-c", 'source "$1/lib/common.sh"; swl_note_restart "$2"', "bash", REPO, modules],
                              check=True, capture_output=True, text=True).stderr

    def test_only_a_missing_running_kernel_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            modules = Path(tmp, "modules")
            self.assertEqual(self.note(modules), "", "a container has no modules at all")
            (modules / "0.0.1-newer").mkdir(parents=True)
            self.assertIn("Restart the computer", self.note(modules))
            (modules / os.uname().release).mkdir()
            self.assertEqual(self.note(modules), "")


if __name__ == "__main__":
    unittest.main()
