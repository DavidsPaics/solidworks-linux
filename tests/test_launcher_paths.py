"""Exercise launcher argument conversion without SOLIDWORKS or Wine."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]


class LauncherPathsTests(unittest.TestCase):
    def test_winepath_failure_stops_launch_and_success_preserves_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "bin").mkdir()
            (root / "lib").mkdir()
            shutil.copy2(REPO / "bin/solidworks", root / "bin/solidworks")
            (root / "lib/common.sh").write_text('''
swl_use_wine() { :; }
swl_check_screen_layout() { :; }
swl_sync_dpi() { :; }
swl_gl_identity() { :; }
swl_realview() { :; }
swl_sw_settings() { :; }
swl_log() { :; }
swl_die() { echo "$*" >&2; exit 1; }
''')
            winebin = root / "fakebin"
            winebin.mkdir()
            for name, body in {
                "winepath": '[[ "${FAIL_PATH:-0}" != 1 ]] || exit 7\n[[ "${FAIL_PATH:-0}" != empty ]] || exit 0\nprintf "WIN:%s\\n" "$2"',
                "wine": 'printf "%s\\n" "$@" > "$TRACE"',
            }.items():
                script = winebin / name
                script.write_text("#!/usr/bin/env bash\n" + body + "\n")
                script.chmod(0o755)
            prefix = root / "prefix"
            app = prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
            app.mkdir(parents=True)
            (app / "SLDWORKS.exe").touch()
            part = root / "part with spaces.SLDPRT"
            part.touch()
            trace = root / "trace"
            env = os.environ | {"PATH": f"{winebin}:/usr/bin:/bin", "WINEPREFIX": str(prefix),
                                "SWL_LOGS": str(root / "logs"), "TRACE": str(trace)}
            cmd = [root / "bin/solidworks", part.name, "--flag", "C:\\other.sldprt"]
            for failure in ("1", "empty"):
                failed = subprocess.run(cmd, cwd=root, env=env | {"FAIL_PATH": failure},
                                        capture_output=True, text=True)
                self.assertNotEqual(failed.returncode, 0)
                self.assertIn("could not convert file path for Wine: " + part.name, failed.stderr)
                self.assertFalse(trace.exists())
            subprocess.run(cmd, cwd=root, env=env, check=True)
            self.assertEqual(trace.read_text().splitlines()[1:],
                             [f"WIN:{part}", "--flag", "C:\\other.sldprt"])


if __name__ == "__main__":
    unittest.main()
