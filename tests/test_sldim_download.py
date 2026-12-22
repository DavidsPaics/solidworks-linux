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


class SerialNumberTests(unittest.TestCase):
    SERIAL = "0000AAAA1111BBBB2222CCCC"
    REFUSED = f"This serial number might have been mistyped: {SERIAL}. Go back and check for typing mistakes.\n\nOK \xa0"

    def wait(self, *, messages=("",), pages=("Serial Number",), timeout=300):
        """Run wait_after_serial with a clock that moves 1 s per sleep. The last message and page repeat."""
        clock, printed = [0.0], []
        def following(values):
            values = list(values)
            return lambda *_: values.pop(0) if len(values) > 1 else values[0]
        manager = Mock()
        manager.text.side_effect = following(pages)
        with patch.object(driver.time, "sleep", lambda s: clock.__setitem__(0, clock[0] + s)), \
                patch.object(driver.time, "monotonic", lambda: clock[0]), \
                patch.object(driver, "message_box", following(messages)), \
                patch.object(driver, "log", lambda *a: printed.append(" ".join(a))):
            try:
                result = driver.wait_after_serial(manager, 1, self.SERIAL, timeout)
            except SystemExit as stop:
                result = stop.code
        self.assertNotIn(self.SERIAL, "".join(printed))
        return result, printed, clock[0]

    def test_refused_serial_number_stops_at_once_and_is_not_printed(self):
        result, printed, seconds = self.wait(messages=["", "", self.REFUSED])
        self.assertEqual(result, driver.SERIAL_REJECTED)
        self.assertLess(seconds, 5)
        self.assertEqual(printed, ["the Installation Manager says: This serial number might have been mistyped: "
                                   "(serial number). Go back and check for typing mistakes."])

    def test_server_problem_is_not_a_refused_serial_number(self):
        for message in (
            "A Serial number could not be verified because of a temporary problem connecting to the server.",
            "The serial number may be invalid, or too many connections to the server are open.",
        ):
            with self.subTest(message=message):
                self.assertEqual(self.wait(messages=[message])[0], 1)

    def test_waits_through_other_pages_and_shows_that_it_is_working(self):
        result, printed, _ = self.wait(pages=["Serial Number"] * 40 + ["Please wait"] * 25 + ["Summary"])
        self.assertEqual(result, "Summary")
        self.assertEqual(printed, ["still checking the serial number (30 s)", "still checking the serial number (60 s)"])

    def test_check_that_never_ends_is_reported(self):
        result, printed, _ = self.wait()
        self.assertEqual(result, 1)
        self.assertIn("did not finish (page: Serial Number)", printed[-1])

    def test_serial_number_is_removed_in_any_spelling(self):
        grouped = " ".join(self.SERIAL[i:i + 4] for i in range(0, 24, 4)).lower()
        self.assertEqual(driver.printable(f"Number\xa0{grouped} is\n wrong", self.SERIAL),
                         "Number (serial number) is wrong")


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
