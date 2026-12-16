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
transport = ModuleType("websocket")
transport.WebSocketException = type("WebSocketException", (Exception,), {})
cdp_spec = importlib.util.spec_from_file_location("cdp", driver_path.parents[1] / "tests/cdp.py")
cdp = importlib.util.module_from_spec(cdp_spec)
with patch.dict(sys.modules, {"cdp": cdp, "websocket": transport}):
    cdp_spec.loader.exec_module(cdp)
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
        manager.text.side_effect = TimeoutError("sldIM page not reachable")
        with patch.object(driver.time, "sleep"), patch.object(driver, "log"):
            self.assertEqual(driver.watch(manager, self.args), 3)

    def test_reconnect_after_new_completion_succeeds(self):
        with self.log.open("a", encoding="utf-16-le") as file:
            file.write(COMPLETION)
        manager = Mock()
        manager.text.side_effect = TimeoutError("sldIM page not reachable")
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

    def test_summary_that_never_starts_download_fails(self):
        manager = Mock()
        manager.text.return_value = "Summary\nDownload only"
        with patch.object(driver.time, "sleep"), patch.object(driver, "log"):
            self.assertEqual(driver.watch(manager, self.args, start_deadline=0), 1)


class DownloadSetupTests(unittest.TestCase):
    def setUp(self):
        self.args = SimpleNamespace(im_log_dir=None, port=9222, accept_eula=True)
        self.manager = Mock()
        self.manager.wait_heading.return_value = "Summary"

    def test_download_only_must_be_confirmed_before_pressing_download(self):
        self.manager.text.return_value = "Summary\nInstall on this computer"
        with patch.object(driver, "dismiss_reboot_warning"), patch.object(driver, "log"):
            self.assertEqual(driver.do_download(self.args, self.manager), 1)
        self.manager.button.assert_called_once_with(driver.BTN_BACK_TO_SUMMARY)

    def test_licence_must_be_checked_before_pressing_download(self):
        self.manager.text.return_value = "Summary\nDownload only"
        self.manager.read.return_value = False
        with patch.object(driver, "dismiss_reboot_warning"), patch.object(driver, "log"):
            self.assertEqual(driver.do_download(self.args, self.manager), 1)
        self.manager.checkbox.assert_called_once_with(driver.CHK_LICENSE, True)
        self.manager.button.assert_not_called()


class PageReplacementTests(unittest.TestCase):
    def test_navigation_is_not_replayed_when_webview_closes(self):
        previous, following = Mock(), Mock()
        previous.eval.side_effect = ConnectionError("page closed")
        following.eval.return_value = "Summary\nDownload only"
        manager = driver.IM(9222)
        manager.page = previous
        with patch.object(driver.time, "sleep"), patch.object(cdp, "pick"), \
                patch.object(cdp, "Page", return_value=following):
            manager.button(driver.BTN_NEXT)
            self.assertEqual(manager.wait_heading(r"Summary"), "Summary")
        previous.eval.assert_called_once()
        previous.close.assert_called_once()
        self.assertEqual(following.eval.call_args.args, (driver.TEXT,))


class DevToolsEndpointTests(unittest.TestCase):
    def test_websocket_stays_on_the_discovery_port(self):
        with patch.object(transport, "create_connection", create=True) as connect, \
             patch.object(cdp.socket, "create_connection") as connect_socket:
            for url in ("ws://127.0.0.1:9223/devtools/page/123",
                        "ws://192.0.2.1:9222/devtools/page/123",
                        "ws://user@127.0.0.1:9222/devtools/page/123"):
                with self.subTest(url=url), self.assertRaises(ConnectionError):
                    cdp.Page({"webSocketDebuggerUrl": url}, port=9222)
            connect.assert_not_called()
            connect_socket.assert_not_called()
            cdp.Page({"webSocketDebuggerUrl": "ws://localhost:9222/devtools/page/123"}, port=9222)
            connect_socket.assert_called_once_with(("127.0.0.1", 9222), timeout=cdp.DEFAULT_TIMEOUT)
            connect.assert_called_once_with("ws://127.0.0.1:9222/devtools/page/123",
                                            timeout=cdp.DEFAULT_TIMEOUT, suppress_origin=True,
                                            socket=connect_socket.return_value, redirect_limit=0)


if __name__ == "__main__":
    unittest.main()
