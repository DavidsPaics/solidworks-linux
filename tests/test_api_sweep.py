"""Check the shell runner with canned Wine reports, without an installed application."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


RUNNER = Path(__file__).with_name("run-api-sweep.sh").resolve()


class APISweepTests(unittest.TestCase):
    def test_reports_are_fresh_and_determine_the_status(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        bin_dir = root / "wine/bin"
        bin_dir.mkdir(parents=True)
        for name, body in {
            "winepath": 'printf "%s\\n" "$2"\n',
            "wine": 'if [[ -n "$FIXTURE_REPORT" ]]; then\n'
                    '    printf "%s" "$FIXTURE_REPORT" > "$4/sweep-results.txt"\n'
                    'fi\n',
        }.items():
            tool = bin_dir / name
            tool.write_text("#!/usr/bin/env bash\nset -eu\n" + body)
            tool.chmod(0o700)

        parent = root / "output with spaces"
        parent.mkdir()
        old_report = parent / "sweep-results.txt"
        old_report.write_text("TOTAL pass 59 fail 0\n")
        cases = (
            ("PASS  sketch\r\nTOTAL pass 1 fail 0\r\n", 0),
            ("FAIL  sketch\r\nTOTAL pass 0 fail 1\r\n", 1),
            ("PASS  sketch\r\n", 2),
            ("TOTAL pass 0 fail 0\r\n", 2),
            ("", 2),
        )
        for report, expected in cases:
            with self.subTest(report=report):
                result = subprocess.run(
                    [RUNNER, parent],
                    env={**os.environ, "SWL_WINE_DIR": str(bin_dir.parent),
                         "SWL_GPU": "all", "FIXTURE_REPORT": report},
                    capture_output=True, text=True, timeout=5,
                )
                self.assertEqual(result.returncode, expected, result.stderr)

        self.assertEqual(old_report.read_text(), "TOTAL pass 59 fail 0\n")
        self.assertEqual(len(list(parent.glob("run-*"))), len(cases))


if __name__ == "__main__":
    unittest.main()
