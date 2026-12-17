"""Exercise launcher argument conversion and DPI handling without SOLIDWORKS or Wine."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]


class LauncherPathsTests(unittest.TestCase):
    def test_graphics_cache_is_cleared_on_native_gpu_change_and_failed_delete_retries(self):
        with tempfile.TemporaryDirectory() as tmp:
            prefix = Path(tmp)
            stamp = prefix / ".swl-gl-identity"
            stamp.write_text("ATI Technologies Inc.|AMD Radeon RX 9060 XT|4.6\n")
            env = os.environ | {"WINEPREFIX": str(prefix), "SWL_GL_IDENTITY": "1", "SWL_GPU": "all"}
            cmd = ["bash", "-ec", r'''
unset WINE_GL_RENDERER WINE_GL_VENDOR WINE_GL_VERSION
source lib/common.sh
swl_display_probe() { "$@"; }
glxinfo() { printf '%s\n' 'OpenGL vendor string: NVIDIA Corporation' 'OpenGL renderer string: GeForce RTX'; }
wine() {
    printf '%s\n' "$2" >> "$WINEPREFIX/wine-calls"
    [[ "$2" != delete || "$FAIL_DELETE" == 0 ]]
}
swl_gl_identity
''']
            failed = subprocess.run(cmd, cwd=REPO, env=env | {"FAIL_DELETE": "1"},
                                    capture_output=True, text=True, check=True)
            self.assertIn("will retry next launch", failed.stderr)
            self.assertTrue(stamp.read_text().startswith("ATI Technologies Inc.|"))
            for _ in range(2):
                subprocess.run(cmd, cwd=REPO, env=env | {"FAIL_DELETE": "0"},
                               capture_output=True, check=True)
            self.assertEqual(stamp.read_text(), "NVIDIA Corporation|GeForce RTX|\n")
            self.assertEqual((prefix / "wine-calls").read_text().splitlines(),
                             ["add", "delete", "add", "delete"])

    def test_graphics_cache_follows_manual_identity_and_disabling_auto(self):
        with tempfile.TemporaryDirectory() as tmp:
            prefix = Path(tmp)
            stamp = prefix / ".swl-gl-identity"
            stamp.write_text("ATI Technologies Inc.|AMD Radeon RX 9060 XT|4.6\n")
            env = {key: value for key, value in os.environ.items() if not key.startswith("WINE_GL_")}
            env |= {"WINEPREFIX": str(prefix), "SWL_GL_IDENTITY": "0", "SWL_GPU": "all"}
            cmd = ["bash", "-ec", r'''
source lib/common.sh
swl_display_probe() { "$@"; }
glxinfo() {
    printf '%s\n' 'OpenGL vendor string: AMD' \
        'OpenGL renderer string: AMD Radeon RX 9060 XT (radeonsi)' \
        'OpenGL version string: 4.6 Mesa'
}
wine() { printf '%s\n' "$2" >> "$WINEPREFIX/wine-calls"; }
swl_gl_identity
''']
            manual = env | {"SWL_GL_IDENTITY": "1", "WINE_GL_RENDERER": "Radeon Pro"}
            for _ in range(2):
                subprocess.run(cmd, cwd=REPO, env=manual, capture_output=True, check=True)
            self.assertEqual(stamp.read_text(), "AMD|Radeon Pro|4.6 Mesa\n")
            for _ in range(2):
                subprocess.run(cmd, cwd=REPO, env=env, capture_output=True, check=True)
            self.assertEqual(stamp.read_text(), "AMD|AMD Radeon RX 9060 XT (radeonsi)|4.6 Mesa\n")
            self.assertEqual((prefix / "wine-calls").read_text().splitlines(),
                             ["add", "delete", "add", "delete"])

    def test_idle_wine_restarts_for_dpi_but_active_prefix_alias_is_preserved(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "prefix"
            prefix.mkdir()
            alias = root / "prefix alias"
            alias.symlink_to(prefix)
            (prefix / "user.reg").write_text('[Control Panel\\\\Desktop]\n"LogPixels"=dword:00000090\n')
            trace = root / "trace"
            env = os.environ | {"WINEPREFIX": str(alias), "SWL_DPI": "120",
                                "SWL_GPU": "all", "TRACE": str(trace)}
            cmd = ["bash", "-ec", r'''
source lib/common.sh
swl_wineserver_running() { return 0; }
pgrep() { printf '%s\n' "${TEST_APP_PID:-}"; }
wine() { printf '%s\n' "${*: -2:1}" >> "$TRACE"; }
wineserver() { printf '%s\n' "$*" >> "$TRACE"; }
swl_sync_dpi
''']
            app = subprocess.Popen(
                [r"C:\Program Files\fixture.exe", "30"], executable=shutil.which("sleep"),
                env=os.environ | {"WINEPREFIX": str(prefix)},
            )
            try:
                running = subprocess.run(cmd, cwd=REPO, env=env | {"TEST_APP_PID": str(app.pid)},
                                         capture_output=True, text=True, check=True)
                self.assertIn("desktop DPI is 120 but Wine uses 144", running.stderr)
                self.assertFalse(trace.exists())
            finally:
                app.terminate()
                app.wait()
            subprocess.run(cmd, cwd=REPO, env=env, capture_output=True, check=True)
            self.assertEqual(trace.read_text().splitlines(), ["120", "120", "-k", "-w"])

    def test_winepath_failure_stops_launch_and_success_preserves_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "bin").mkdir()
            (root / "lib").mkdir()
            shutil.copy2(REPO / "bin/solidworks", root / "bin/solidworks")
            (root / "lib/common.sh").write_text('''
swl_use_wine() { :; }
swl_check_screen_layout() { echo layout >> "$ORDER"; }
swl_sync_dpi() { echo dpi >> "$ORDER"; }
swl_gl_identity() { :; }
swl_realview() { :; }
swl_sw_settings() { :; }
swl_log() { :; }
swl_die() { echo "$*" >&2; exit 1; }
''')
            winebin = root / "fakebin"
            winebin.mkdir()
            for name, body in {
                "winepath": 'echo winepath >> "$ORDER"\n[[ "${FAIL_PATH:-0}" != 1 ]] || exit 7\n[[ "${FAIL_PATH:-0}" != empty ]] || exit 0\nprintf "WIN:%s\\n" "$2"',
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
            order = root / "order"
            env = os.environ | {"PATH": f"{winebin}:/usr/bin:/bin", "WINEPREFIX": str(prefix),
                                "SWL_DATA": str(root / "data"), "SWL_LOGS": str(root / "logs"),
                                "TRACE": str(trace),
                                "ORDER": str(order)}
            cmd = [root / "bin/solidworks", part.name, "--flag", "C:\\other.sldprt"]
            for failure in ("1", "empty"):
                failed = subprocess.run(cmd, cwd=root, env=env | {"FAIL_PATH": failure},
                                        capture_output=True, text=True)
                self.assertNotEqual(failed.returncode, 0)
                self.assertIn("could not convert file path for Wine: " + part.name, failed.stderr)
                self.assertFalse(trace.exists())
            order.unlink()
            subprocess.run(cmd, cwd=root, env=env, check=True)
            self.assertEqual(order.read_text().splitlines(), ["layout", "dpi", "winepath"])
            self.assertEqual(trace.read_text().splitlines()[1:],
                             [f"WIN:{part}", "--flag", "C:\\other.sldprt"])

    def test_same_second_launches_keep_separate_logs_with_an_external_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "prefix"
            app = prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
            app.mkdir(parents=True)
            (app / "SLDWORKS.exe").touch()
            winebin = root / "wine/bin"
            winebin.mkdir(parents=True)
            for name, body in {
                "wine": 'printf "%s\\n" "${@: -1}"',
                "xrandr": 'printf "Monitors: 1\\n 0: +screen 1280/339x800/212+0+0 screen\\n"',
                "xrdb": 'exit 1',
                "wineserver": 'exit 1',
                "date": 'echo 20261216-192700',
            }.items():
                script = winebin / name
                script.write_text("#!/usr/bin/env bash\n" + body + "\n")
                script.chmod(0o755)
            data = root / "new data"
            logs = data / "logs"
            env = os.environ | {
                "PATH": "/usr/bin:/bin", "WINEPREFIX": str(prefix),
                "SWL_WINE_DIR": str(winebin.parent), "SWL_DATA": str(data),
                "SWL_LOGS": str(logs), "SWL_DPI": "", "SWL_GPU": "all",
                "SWL_GL_IDENTITY": "0", "SWL_REALVIEW": "0", "SWL_PERF_PIPELINE": "1",
            }
            latest = logs / "solidworks-latest.log"
            previous = set()
            for label in ("first", "second"):
                subprocess.run([REPO / "bin/solidworks", label], env=env, check=True, capture_output=True)
                self.assertFalse(latest.readlink().is_absolute())
                current = latest.resolve()
                self.assertNotIn(current, previous)
                self.assertEqual(current.read_text(), label + "\n")
                previous.add(current)
            self.assertEqual(set(logs.glob("solidworks-20261216-192700-*.log")), previous)
            latest.unlink()
            latest.mkdir()
            result = subprocess.run([REPO / "bin/solidworks", "third"], env=env, check=True,
                                    capture_output=True, text=True)
            self.assertIn("could not update", result.stderr)
            self.assertEqual(list(latest.iterdir()), [])

    def test_stalled_display_probe_stops_before_wine_or_layout_changes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / "prefix"
            app = prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
            app.mkdir(parents=True)
            (app / "SLDWORKS.exe").touch()
            layout = prefix / ".swl-screen-layout"
            layout.write_text("previous layout\n")
            winebin = root / "wine/bin"
            winebin.mkdir(parents=True)
            for name, body in {
                "wine": 'touch "$WINEPREFIX/launched"',
                "xrandr": "printf 'Monitors: 1\\n 0: +screen 640x480+0+0 screen\\n'\ntrap '' TERM\nexec sleep 60",
            }.items():
                script = winebin / name
                script.write_text("#!/usr/bin/env bash\n" + body + "\n")
                script.chmod(0o755)
            env = os.environ | {"WINEPREFIX": str(prefix), "SWL_WINE_DIR": str(winebin.parent),
                                "SWL_DATA": str(root / "data"), "SWL_GPU": "all"}
            result = subprocess.run([REPO / "bin/solidworks"], env=env, capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 1, result.stderr)
            self.assertIn("xrandr did not complete", result.stderr)
            self.assertEqual(layout.read_text(), "previous layout\n")
            self.assertFalse((prefix / "launched").exists())


if __name__ == "__main__":
    unittest.main()
