"""Exercise the GUI helpers without moving the real pointer."""

import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time
import unittest


REPO = Path(__file__).resolve().parents[1]


class UIHelpersTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        directory = Path(tmp.name)
        fixture = subprocess.Popen(["ui-probe.exe", "30"], executable=shutil.which("sleep"))
        self.addCleanup(fixture.wait)
        self.addCleanup(fixture.terminate)
        xdotool = directory / "xdotool"
        xdotool.write_text(
            """#!/bin/bash
case "$1" in
    search)
        case "$VISIBILITY" in
            hidden) printf '%s\\n' 10 20 30 45 50 ;;
            empty|disconnected) exit 1 ;;
            *) printf '%s\\n' 10 20 30 40 45 50 ;;
        esac ;;
    getdisplaygeometry) [[ "$VISIBILITY" != disconnected ]] ;;
    getwindowpid) printf '%s\\n' "$FIXTURE_PID" ;;
    getwindowgeometry)
        case "${@: -1}" in
            10|20) printf 'X=-10\\nY=20\\nWIDTH=640\\nHEIGHT=480\\n' ;;
            30) exit 1 ;; # The window closed after search.
            40) printf 'X=5\\nY=12\\nWIDTH=1280\\nHEIGHT=800\\n' ;;
            45|50) printf 'X=100\\nY=200\\nWIDTH=320\\nHEIGHT=220\\n' ;;
            *) exit 1 ;;
        esac ;;
    getwindowname)
        case "$2" in
            10) exit 1 ;; # The title disappeared after geometry was read.
            20) echo 'SOLIDWORKS Design secondary window' ;;
            30) echo 'SOLIDWORKS Design stale window' ;;
            40) echo 'SOLIDWORKS Design' ;;
            45) echo 'SOLIDWORKS Open partxsldprt' ;;
            50) echo 'SOLIDWORKS Open part.sldprt' ;;
            *) exit 1 ;;
        esac ;;
    windowactivate)
        case "$ACTIVATION" in
            hang) exec sleep 30 ;;
            denied) echo 20 ;;
            *) echo "$3" ;;
        esac ;;
    key) printf 'keys: %s\\n' "$*" ;;
    type) printf '%s\\n' "$@" ;;
esac
"""
        )
        xdotool.chmod(0o755)
        self.fifo = directory / "pointer"
        os.mkfifo(self.fifo)
        self.env = os.environ | {
            "FIXTURE_PID": str(fixture.pid),
            "PATH": f"{directory}:{os.environ['PATH']}",
            "SWL_VP_FIFO": str(self.fifo),
            "SWUI_SHOTS": str(directory / "shots"),
            "SWUI_WINDOW": "",
        }

    def run_helper(self, command, *args, **env):
        return subprocess.run(
            ["bash", "-c", "source tests/swui.sh; " + command, "bash", *args],
            cwd=REPO, env=self.env | env, text=True, capture_output=True, timeout=6,
        )

    def test_selects_largest_live_window_at_normal_resolution(self):
        result = self.run_helper("tests/xwin.sh list; sw_main; sw_title; wait_win '^SOLIDWORKS Open part\\.sldprt$' 1")
        self.assertEqual(result.returncode, 0, result.stderr)
        *listing, main, title, dialog = result.stdout.splitlines()
        self.assertEqual([line.split()[0] for line in listing], ["20", "40", "45", "50"])
        self.assertEqual((main, title, dialog), ("40", "SOLIDWORKS Design", "50"))

    def test_wait_win_excludes_selected_window(self):
        result = self.run_helper("sw_main; wait_win '^SOLIDWORKS' 1", SWUI_WINDOW="0x14")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), ["20", "40"])

    def test_wait_gone_accepts_hidden_windows_without_treating_display_errors_as_success(self):
        for state, expected in [("hidden", 0), ("empty", 0), ("disconnected", 2), ("visible", 1)]:
            with self.subTest(state=state):
                result = self.run_helper("wait_gone 0x28 1", VISIBILITY=state)
                self.assertEqual(result.returncode, expected, result.stderr)

    def test_type_accepts_text_starting_with_a_dash(self):
        result = self.run_helper("sw_type '--part A'")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), ["type", "--delay", "80", "--", "--part A"])

    def test_double_click_uses_the_selected_window_origin(self):
        reader = os.open(self.fifo, os.O_RDONLY | os.O_NONBLOCK)
        self.addCleanup(os.close, reader)
        result = self.run_helper("sw_dclick 5 15", SWUI_WINDOW="20")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(os.read(reader, 100), b"dclick -5 35\n")

    def test_pointer_without_a_reader_fails_within_timeout(self):
        result = self.run_helper("sw_move 5 15")
        self.assertEqual(result.returncode, 1)
        self.assertIn("check that vpointer is running", result.stderr)

    def test_sends_keys_only_after_activation_is_confirmed(self):
        result = self.run_helper("sw_key Return")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), "keys: key Return")

        result = self.run_helper("tests/xwin.sh activate 0x28")
        self.assertEqual(result.returncode, 0, result.stderr)

        result = self.run_helper("tests/xwin.sh key '^SOLIDWORKS Design$' Return", ACTIVATION="denied")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertIn("window manager did not activate window 40", result.stderr)

    def test_activation_wait_is_bounded(self):
        result = self.run_helper("sw_key Return", ACTIVATION="hang")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertIn("window manager did not activate window 40", result.stderr)


class EndBackgroundTests(unittest.TestCase):
    """The watcher that ends Wine's leftover services after SOLIDWORKS has closed, with stand-in programs."""

    WATCH = """
source lib/common.sh
swl_wineserver_running() { [[ -n $(swl_prefix_processes) ]]; }
sleep() { command sleep 0.05; }
"""

    def setUp(self):
        self.prefix = tempfile.TemporaryDirectory()
        self.addCleanup(self.prefix.cleanup)
        tools = tempfile.TemporaryDirectory()   # never the real Wine: it would create a prefix here
        self.addCleanup(tools.cleanup)
        wine = Path(tools.name) / "wine"
        wine.write_text('#!/bin/sh\necho "$*" >> "$WINEPREFIX/wine-calls"\n'
                        'pkill -f "^C:.remotesolverdispatcherservice.exe 30$"\n')
        wine.chmod(0o755)
        self.env = os.environ | {"WINEPREFIX": self.prefix.name, "PATH": f"{tools.name}:{os.environ['PATH']}"}
        self.programs = []
        self.addCleanup(lambda: [(p.kill(), p.wait()) for p in self.programs])

    def program(self, name):
        proc = subprocess.Popen([f"C:\\{name}", "30"], executable=shutil.which("sleep"), env=self.env)
        self.programs.append(proc)
        return proc

    def watcher(self, script="swl_end_background_when_closed"):
        proc = subprocess.Popen(["bash", "-euo", "pipefail", "-c", self.WATCH + script], cwd=REPO, env=self.env,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.programs.append(proc)
        self.addCleanup(proc.stdout.close)
        return proc

    def test_services_end_only_after_the_last_program(self):
        solidworks, notepad = self.program("SLDWORKS.exe"), self.program("notepad.exe")
        services = [self.program(name) for name in (
            "remotesolverdispatcherservice.exe", "MicrosoftEdgeUpdate.exe", "3DEXPERIENCELauncherSysTray.exe",
            "3DEXPERIENCELauncherBackbone.exe", "EdmServerV6.exe")]
        watcher = self.watcher()
        for proc in (solidworks, notepad):
            time.sleep(0.5)
            self.assertEqual({p.poll() for p in services}, {None})
            proc.kill()
            proc.wait()
        for proc in services:
            proc.wait(timeout=5)
        output, _ = watcher.communicate(timeout=5)
        self.assertEqual(watcher.returncode, 0, output)
        self.assertEqual((Path(self.prefix.name) / "wine-calls").read_text(), "net stop RemoteSolverDispatcher\n")

    def test_program_path_that_is_split_at_its_spaces(self):
        # The 3DEXPERIENCE connector starts EdmServerV6.exe without quotes around the path.
        os.mkfifo(Path(self.prefix.name) / "Files\\EdmServerV6.exe")
        server = subprocess.Popen(["C:\\Program", "Files\\EdmServerV6.exe"], executable=shutil.which("cat"),
                                  cwd=self.prefix.name, env=self.env)   # waits for the other end of the pipe
        self.programs.append(server)
        output, _ = self.watcher().communicate(timeout=5)
        self.assertIn("ending the background services", output)
        self.assertNotIn("still running", output)
        self.assertEqual(server.wait(timeout=5), -signal.SIGTERM)

    def test_connector_program_without_a_name_gets_more_time(self):
        # The 3DEXPERIENCE connector starts ENOPLMCSAClient.exe with an empty name. It may be transferring something.
        client = Path(self.prefix.name) / "ENOPLMCSAClient.exe"
        shutil.copy2(shutil.which("sleep"), client)
        nameless = subprocess.Popen(["bash", "-c", 'exec -a "" "$0" 60', client], env=self.env)
        self.programs.append(nameless)
        watcher = self.watcher("swl_end_background() { :; }; sleep() { command sleep 0.02; echo tick; }; "
                               "swl_end_background_when_closed")
        output, _ = watcher.communicate(timeout=60)
        self.assertEqual(nameless.wait(timeout=5), -signal.SIGKILL)
        before = output[:output.index("ending what SOLIDWORKS left running")]
        self.assertEqual(before.count("tick"), 60)   # checks every two seconds

    def test_helpers_of_a_crashed_session_are_ended(self):
        helper = self.program("sldProcMon.exe")
        watcher = self.watcher()
        helper.wait(timeout=10)
        output, _ = watcher.communicate(timeout=5)
        self.assertEqual(watcher.returncode, 0, output)
        self.assertIn("ending what SOLIDWORKS left running", output)

    def test_a_claim_holds_the_watcher_back_and_ends_with_the_process(self):
        # `exec` as in bin/solidworks: the claim must stay valid for the program that replaces the shell.
        service = self.program("MicrosoftEdgeUpdate.exe")
        launcher = subprocess.Popen(["bash", "-c", "source lib/common.sh; swl_claim_prefix solidworks; exec sleep 30"],
                                    cwd=REPO, env=self.env)
        self.programs.append(launcher)
        deadline = time.monotonic() + 5
        while not (Path(self.prefix.name) / ".swl-in-use.solidworks").exists():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.02)
        watcher = self.watcher()
        time.sleep(0.7)
        self.assertIsNone(service.poll())
        launcher.kill()
        launcher.wait()
        service.wait(timeout=5)
        self.assertEqual(watcher.wait(timeout=5), 0)

    def test_a_start_waits_for_a_cleanup_in_progress(self):
        with subprocess.Popen(["flock", str(Path(self.prefix.name) / ".swl-closing"), "sleep", "1"]):
            time.sleep(0.2)
            begin = time.monotonic()
            result = subprocess.run(["bash", "-c", "source lib/common.sh; swl_claim_prefix update; swl_prefix_claimed"],
                                    cwd=REPO, env=self.env, text=True, capture_output=True, timeout=5)
            self.assertGreater(time.monotonic() - begin, 0.5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("waiting for the previous session", result.stderr)


class ScreenLayoutTests(unittest.TestCase):
    def test_running_program_is_detected_through_a_prefix_alias(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            prefix = path / "prefix"
            prefix.mkdir()
            alias = path / "prefix [alias]"
            alias.symlink_to(prefix)
            other_prefix = path / "other prefix"
            other_prefix.mkdir()
            with subprocess.Popen(
                ["prefix-probe.exe", "30"], executable=shutil.which("sleep"),
                env=os.environ | {"WINEPREFIX": str(prefix)},
            ) as fixture:
                try:
                    result = subprocess.run(
                        ["bash", "-ec", """
source lib/common.sh
swl_prefix_busy
WINEPREFIX=$1
if swl_prefix_busy; then exit 1; fi
""", "bash", str(other_prefix)], cwd=REPO,
                        env=os.environ | {"WINEPREFIX": str(alias)}, text=True,
                        capture_output=True, timeout=5,
                    )
                finally:
                    fixture.terminate()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_background_services_do_not_count_as_running_programs(self):
        # .NET's optimizer service stays idle after SOLIDWORKS has closed; ./update.sh must not wait for it.
        with tempfile.TemporaryDirectory() as prefix:
            env = os.environ | {"WINEPREFIX": prefix}
            for name, expected in (
                (r"C:\windows\Microsoft.NET\Framework64\v4.0.30319\mscorsvw.exe", 1),
                (r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\SLDWORKS.exe", 0),
            ):
                with self.subTest(name=name), subprocess.Popen(
                    [name, "30"], executable=shutil.which("sleep"), env=env,
                ) as fixture:
                    try:
                        result = subprocess.run(
                            ["bash", "-c", "source lib/common.sh; swl_prefix_busy"], cwd=REPO, env=env,
                            text=True, capture_output=True, timeout=5,
                        )
                    finally:
                        fixture.terminate()
                    self.assertEqual(result.returncode, expected, result.stderr)

    def test_idle_prefix_uses_its_own_previous_layout(self):
        with tempfile.TemporaryDirectory() as directory:
            result = subprocess.run(
                ["bash", "-ec", """
source lib/common.sh
mkdir -p "$SWL_DATA/prefix-a" "$SWL_DATA/prefix-b"
swl_display_probe() { "$@"; }
xrandr() {
    printf 'Monitors: 1\n 0: +*screen %s/300x800/200+0+0  screen\n' "$width"
}
swl_wineserver_running() { [[ -f "$WINEPREFIX/running" ]]; }
swl_prefix_busy() { [[ -f "$WINEPREFIX/busy" ]]; }
wineserver() { echo "$WINEPREFIX"; rm "$WINEPREFIX/running"; }
sleep() { :; }

width=1280
WINEPREFIX="$SWL_DATA/prefix-a"
swl_check_screen_layout
touch "$WINEPREFIX/running"

width=1024
WINEPREFIX="$SWL_DATA/prefix-b"
swl_check_screen_layout
touch "$WINEPREFIX/running"

WINEPREFIX="$SWL_DATA/prefix-a"
touch "$WINEPREFIX/busy"
swl_check_screen_layout
test -f "$WINEPREFIX/running"
rm "$WINEPREFIX/busy"
swl_check_screen_layout
test ! -e "$WINEPREFIX/running"

WINEPREFIX="$SWL_DATA/prefix-b"
swl_check_screen_layout
test -f "$WINEPREFIX/running"
"""], cwd=REPO, env=os.environ | {"SWL_DATA": directory}, text=True,
                capture_output=True, timeout=5,
            )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), f"{directory}/prefix-a")


if __name__ == "__main__":
    unittest.main()
