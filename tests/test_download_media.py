"""Exercise Installation Manager archive caching without Wine or a download."""

import fcntl
import hashlib
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest


REPO = Path(__file__).resolve().parents[1]


class DownloadMediaTests(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        self.data = root / "data"
        self.setup = root / "Setup fixture.exe"
        payload = b"fixture setup"
        self.setup.write_bytes(payload)
        self.cache = self.data / f"im-{hashlib.sha256(payload).hexdigest()[:12]}"
        self.exe = self.cache / "sldim/sldIM.exe"
        self.trace = root / "trace"
        prefix = root / "prefix"
        (prefix / "drive_c/windows").mkdir(parents=True)
        webview = prefix / "drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application/1.0"
        webview.mkdir(parents=True)
        self.webview = webview / "msedgewebview2.exe"
        self.webview.write_bytes(b"fixture browser executable")
        tools = root / "wine/bin"
        self.script(tools / "wine", ":")
        self.script(tools / "wineserver", ":")
        self.script(tools / "python3", '[[ $* == "-I - 9222 "* ]] && exit "${PORT_RC:-0}"')
        self.script(tools / "7z", r'''
printf 'extract\n' >> "$TRACE"
printf 'fixture program' > "${3#-o}/sldim\\sldIM.exe"
exit "$EXTRACT_RC"
''')
        self.script(self.data / "venv/bin/python", '[[ $1 == -c ]] || { printf "driver\\n" >> "$TRACE"; exit "${DRIVER_RC:-0}"; }')
        serial = root / "serial"
        serial.write_text("0" * 24)
        self.env = os.environ | {
            "PATH": "/usr/bin:/bin",
            "SWL_DATA": str(self.data),
            "SWL_WINE_DIR": str(tools.parent),
            "SWL_GPU": "all",
            "SWL_WEBVIEW2_DEBUG_PORT": "9222",
            "SW_SERIAL_FILE": str(serial),
            "TRACE": str(self.trace),
            "WINEPREFIX": str(prefix),
        }

    def script(self, path, body):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body + "\n")
        path.chmod(0o755)

    def run_downloader(self, extract_rc, status=0):
        self.trace.write_text("")
        result = subprocess.run(
            [REPO / "scripts/03a-download-media.sh", self.setup],
            env=self.env | {"EXTRACT_RC": str(extract_rc)},
            stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=10,
        )
        self.assertEqual(result.returncode, status, result.stderr)
        return self.trace.read_text().splitlines(), result.stderr

    def test_partial_extraction_is_discarded_and_retry_accepts_archive_warning(self):
        calls, error = self.run_downloader(2, status=1)
        self.assertEqual(calls, ["extract"])
        self.assertIn("7z exit 2", error)
        self.assertFalse(list(self.data.glob("im-*")))

        calls, _ = self.run_downloader(1)
        self.assertEqual(calls, ["extract", "driver"])
        self.assertEqual(self.exe.read_text(), "fixture program")
        self.assertEqual(self.run_downloader(2)[0], ["driver"])

    def test_extraction_replaces_unverified_cache_from_older_releases(self):
        self.exe.parent.mkdir(parents=True)
        self.exe.write_text("old partial program")
        self.assertEqual(self.run_downloader(0)[0], ["extract", "driver"])
        self.assertEqual(self.exe.read_text(), "fixture program")

    def test_partial_warning_result_does_not_cache_when_webview2_is_needed(self):
        self.webview.unlink()
        calls, error = self.run_downloader(1, status=1)
        self.assertEqual(calls, ["extract"])
        self.assertIn("MicrosoftEdgeWebView2RuntimeInstallerX64.exe not found", error)
        self.assertFalse(list(self.data.glob("im-*")))

    def test_fixed_runtime_does_not_replace_the_installation_manager_prerequisite(self):
        self.webview.unlink()
        fixed = self.data.parent / "fixed runtime"
        fixed.mkdir()
        (fixed / "msedgewebview2.exe").write_bytes(b"fixed browser fixture")
        self.script(Path(self.env["SWL_WINE_DIR"]) / "bin/winepath", 'printf "%s\\n" "$2"')
        self.env["SWL_WEBVIEW2_DIR"] = str(fixed)
        calls, error = self.run_downloader(0, status=1)
        self.assertEqual(calls, ["extract"])
        self.assertIn("MicrosoftEdgeWebView2RuntimeInstallerX64.exe not found", error)

    def test_refused_serial_number_from_a_file_is_reported_without_a_retry(self):
        self.env |= {"DRIVER_RC": "4", "SWL_SERIAL_ASKED": "1"}
        calls, error = self.run_downloader(0, status=1)
        self.assertEqual(calls, ["extract", "driver"])
        self.assertIn("the Installation Manager refused the serial number", error)

    def test_crashed_manager_is_restarted_up_to_four_times(self):
        self.env["DRIVER_RC"] = "3"
        self.assertEqual(self.run_downloader(0, status=1)[0], ["extract"] + ["driver"] * 4)

    def test_unavailable_devtools_port_stops_before_unpacking(self):
        self.env["PORT_RC"] = "1"
        self.assertEqual(self.run_downloader(0, status=1)[0], [])
        self.assertFalse(self.cache.exists())

    def test_prefix_lock_stops_download_using_a_prefix_alias(self):
        prefix = Path(self.env["WINEPREFIX"])
        alias = prefix.with_name("prefix alias")
        alias.symlink_to(prefix)
        self.env["WINEPREFIX"] = str(alias)
        lock = os.open(prefix, os.O_RDONLY)
        self.addCleanup(os.close, lock)
        fcntl.flock(lock, fcntl.LOCK_EX)
        calls, error = self.run_downloader(0, status=1)
        self.assertIn("another media download is using", error)
        self.assertEqual(calls, [])


if __name__ == "__main__":
    unittest.main()
