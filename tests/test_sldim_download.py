"""Run with python3 -B tests/test_sldim_download.py. Wine and SOLIDWORKS are not needed."""

import importlib.util
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import ModuleType, SimpleNamespace
import unittest
from unittest.mock import Mock, patch


driver_path = Path(__file__).resolve().parents[1] / "scripts" / "sldim_driver.py"
spec = importlib.util.spec_from_file_location("sldim_driver", driver_path)
driver = importlib.util.module_from_spec(spec)
with patch.dict(sys.modules, {"cdp": ModuleType("cdp")}):
    spec.loader.exec_module(driver)

COMPLETION = "Successfully downloaded all files\r\n"


class DownloadCompletionTests(unittest.TestCase):
    def setUp(self):
        directory = Path(self.enterContext(TemporaryDirectory()))
        self.log = directory / "sldIMLog_test.txt"
        self.log.write_text(COMPLETION, encoding="utf-16-le")
        self.args = SimpleNamespace(im_log_dir=directory, log_baseline=driver.log_baseline(directory))

    def test_reconnect_after_unrelated_append_retries(self):
        with self.log.open("a", encoding="utf-16-le") as file:
            file.write("Retry started\r\n")
        manager = Mock()
        manager.text.side_effect = SystemExit("sldIM page not reachable")
        with patch.object(driver.time, "sleep"), patch.object(driver, "log"):
            self.assertEqual(driver.watch(manager, self.args), 3)

    def test_reconnect_after_new_completion_succeeds(self):
        with self.log.open("a", encoding="utf-16-le") as file:
            file.write(COMPLETION)
        manager = Mock()
        manager.text.side_effect = SystemExit("sldIM page not reachable")
        with patch.object(driver.time, "sleep"), patch.object(driver, "log"):
            self.assertEqual(driver.watch(manager, self.args), 0)

    def test_new_log_can_confirm_completion(self):
        log = self.log.with_name("sldIMLog_new.txt")
        log.write_text(COMPLETION, encoding="utf-16-le")
        self.assertTrue(driver.im_log_says_done(self.args))

    def test_transient_error_waits_for_current_success(self):
        manager = Mock()
        manager.text.side_effect = ["An internal error with the download", "Download Complete"]
        with patch.object(driver.time, "sleep"), patch.object(driver, "log"):
            self.assertEqual(driver.watch(manager, self.args), 0)
        self.assertEqual(manager.text.call_count, 2)


if __name__ == "__main__":
    unittest.main()
