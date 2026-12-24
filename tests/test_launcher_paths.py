"""Exercise launcher argument conversion and DPI handling without SOLIDWORKS or Wine."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest

REPO = Path(__file__).resolve().parents[1]
os.environ["SWL_DOCUMENT_WINDOWS"] = "0"     # else the result depends on the desktop the tests run on


class LauncherPathsTests(unittest.TestCase):
    def test_stuck_sessions_are_found_through_a_live_thread(self):
        # The main thread ends and a worker lives on: Linux shows the process as a zombie with
        # threads, as SOLIDWORKS looked after crashing while exiting.
        script = ("import ctypes, threading, time\n"
                  "threading.Thread(target=time.sleep, args=(60,), daemon=True).start()\n"
                  "time.sleep(0.2)\n"
                  "ctypes.CDLL(None).pthread_exit(None)\n")
        with tempfile.TemporaryDirectory() as tmp:
            prefix, other = Path(tmp) / "prefix", Path(tmp) / "other"
            prefix.mkdir()
            other.mkdir()
            procs = []
            try:
                for name, wineprefix in (("SLDWORKS.exe", prefix), ("notepad.exe", prefix), ("SLDWORKS.exe", other)):
                    procs.append(subprocess.Popen(
                        ["bash", "-c", r'exec -a "C:\\Program Files\\$2" "$0" -c "$1"', sys.executable, script, name],
                        env=os.environ | {"WINEPREFIX": str(wineprefix)}))
                deadline = time.monotonic() + 10
                while not all(Path(f"/proc/{p.pid}/stat").read_text().split()[2] == "Z" for p in procs):
                    self.assertLess(time.monotonic(), deadline, "test processes did not reach the zombie state")
                    time.sleep(0.05)
                found = subprocess.run(["bash", "-ec", "source lib/common.sh; swl_stuck_processes sldworks.exe"],
                                       cwd=REPO, env=os.environ | {"WINEPREFIX": str(prefix)},
                                       capture_output=True, text=True, check=True).stdout.split()
                self.assertEqual(found, [str(procs[0].pid)])
            finally:
                for proc in procs:
                    proc.kill()
                    proc.wait()

    def test_mesa_accepts_the_draft_analysis_shader(self):
        name = "allow_glsl_120_subset_in_110"
        env = {key: value for key, value in os.environ.items() if key != name}
        with tempfile.TemporaryDirectory() as tmp:
            for own, expected in (({}, "true"), ({name: "false"}, "false")):
                shown = subprocess.run(["bash", "-ec", f"source lib/common.sh; bash -c 'echo ${name}'"], cwd=REPO,
                                       env=env | own | {"WINEPREFIX": tmp}, capture_output=True, text=True, check=True)
                self.assertEqual(shown.stdout.strip(), expected)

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

    def test_new_renderer_is_turned_on_once_and_only_with_the_wine_fix(self):
        script = r'''
source lib/common.sh
wine() { printf '%s\n' "${*: -2:1}" >> "$TRACE"; }
swl_sw_settings
'''
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dll = root / "wine/lib/wine/x86_64-windows/opengl32.dll"
            dll.parent.mkdir(parents=True)
            trace = root / "trace"
            fixed = b"MZ searching without one\0"
            # Wine build, SWL_PERF_PIPELINE, value written (None = SOLIDWORKS' own option decides)
            for wine, setting, written in (
                (b"MZ", "", "0"), (fixed, "", "1"), (fixed, "", None), (fixed, "0", "0"), (fixed, "", None),
                (b"MZ", "", "0"), (fixed, "", "1"), (b"MZ", "1", "1"), (fixed, "yes", None),
            ):
                with self.subTest(wine=wine, setting=setting):
                    dll.write_bytes(wine)
                    trace.unlink(missing_ok=True)
                    subprocess.run(["bash", "-ec", script], cwd=REPO, capture_output=True, check=True,
                                   env=os.environ | {"WINEPREFIX": tmp, "SWL_WINE_DIR": str(root / "wine"),
                                                     "TRACE": str(trace), "SWL_GPU": "all",
                                                     "SWL_PERF_PIPELINE": setting})
                    self.assertEqual(trace.read_text().split() if trace.exists() else [],
                                     [] if written is None else [written])

    def test_file_dialogs_follow_the_desktop_theme(self):
        script = r'''
source lib/common.sh
timeout() { [[ -n "$PORTAL" ]] && printf 'v v u %s\n' "$PORTAL"; }
wine() { printf '%s\n' "$*" >> "$TRACE"; }
swl_sync_theme
'''
        dark = '[Software\\\\Wine\\\\File Dialogs] 1\n#time=1\n"DarkMode"=dword:00000001\n'
        # desktop answer, SWL_THEME, registry, value written (None = left alone)
        for portal, theme, registry, written in (
            ("1", "", "", "1"), ("1", "", dark, None), ("2", "", dark, "0"), ("0", "", "", None),
            ("", "", dark, None), ("1", "light", dark, "0"), ("", "dark", "", "1"), ("1", "blue", "", None),
        ):
            with self.subTest(portal=portal, theme=theme, registry=registry), tempfile.TemporaryDirectory() as tmp:
                (Path(tmp) / "user.reg").write_text(registry)
                trace = Path(tmp) / "trace"
                subprocess.run(["bash", "-ec", script], cwd=REPO, capture_output=True, check=True,
                               env=os.environ | {"WINEPREFIX": tmp, "TRACE": str(trace), "SWL_GPU": "all",
                                                 "PORTAL": portal, "SWL_THEME": theme})
                commands = trace.read_text().splitlines() if trace.exists() else []
                self.assertEqual(commands, [] if written is None else [
                    rf"reg add HKCU\Software\Wine\File Dialogs /v DarkMode /t REG_DWORD /d {written} /f"])

    def test_second_start_uses_the_open_session(self):
        # A stand-in for SOLIDWORKS runs in the prefix. The helper finds it (0), or it has just been closed (2).
        for status in (0, 2):
            with self.subTest(status=status), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                tools, app = root / "data/tools", root / "prefix/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
                for directory in (root / "bin", root / "lib", root / "fakebin", tools, app):
                    directory.mkdir(parents=True)
                (app / "SLDWORKS.exe").touch()
                shutil.copy2(REPO / "bin/solidworks", root / "bin/solidworks")
                stubs = "".join(f"{name}() {{ :; }}\n" for name in (
                    "swl_use_wine", "swl_check_screen_layout", "swl_sync_dpi", "swl_sync_theme", "swl_check_wine_build",
                    "swl_prepare_webview2_runtime", "swl_gl_identity", "swl_gst_registry", "swl_realview",
                    "swl_sw_settings", "swl_remove_old_icons", "swl_remove_old_image_copies",
                    "swl_end_background_when_closed"))
                (root / "lib/common.sh").write_text(f"source '{REPO}/lib/common.sh'\n{stubs}")
                for name, body in {
                    "winepath": 'printf "WIN:%s\\n" "$2"',
                    "wine": 'printf "%s\\n" "$*" >> "$CALLS"\n'
                            f'[[ "$1" != *open-in-running.exe ]] || {{ [[ {status} == 0 ]] || kill "$SESSION"; exit {status}; }}',
                }.items():
                    (root / "fakebin" / name).write_text("#!/usr/bin/env bash\n" + body + "\n")
                    (root / "fakebin" / name).chmod(0o755)
                helper = tools / "open-in-running.exe"
                helper.write_text("built")
                os.utime(helper, (time.time() + 60,) * 2)
                part = root / "a part.SLDPRT"
                part.touch()
                env = os.environ | {"WINEPREFIX": str(root / "prefix"), "SWL_DATA": str(root / "data"),
                                    "SWL_LOGS": str(root / "logs"), "CALLS": str(root / "calls"), "DISPLAY": "",
                                    "PATH": f"{root}/fakebin:{os.environ['PATH']}"}
                session = subprocess.Popen(["C:\\Program Files\\SLDWORKS.exe", "30"],
                                           executable=shutil.which("sleep"), env=env)
                reaper = threading.Thread(target=session.wait)
                reaper.start()
                try:
                    result = subprocess.run([root / "bin/solidworks", part], env=env | {"SESSION": str(session.pid)},
                                            capture_output=True, text=True, timeout=20)
                finally:
                    session.kill()
                    reaper.join()
                self.assertEqual(result.returncode, 0, result.stderr)
                calls = (root / "calls").read_text().splitlines()
                self.assertEqual(calls[0], f"{helper} WIN:{part}")
                started = [f"C:\\Program Files\\SOLIDWORKS Corp\\SOLIDWORKS\\SLDWORKS.exe WIN:{part}"]
                self.assertEqual(calls[1:], started if status == 2 else [])

    def test_document_windows_are_on_for_plasma_and_can_be_chosen(self):
        launcher = (REPO / "bin/solidworks").read_text()
        start = launcher.index('document_windows="${SWL_DOCUMENT_WINDOWS:-auto}"')
        block = launcher[start:launcher.index("# In a detached process, so that it outlives", start)]
        # The platform can start SOLIDWORKS again, so there the helper runs as long as the browser is open: once here.
        script = ('set -euo pipefail; app=$1; log=/dev/null; build_helper() { echo "$1.exe"; }\n'
                  'n=0; swl_claimed() { ((n++ < 1)); }\n'
                  'wine() { echo "wine $*" >&3; }; swl_warn() { echo "$*" >&3; }; exec 3>&1\n'
                  + block.replace("exec wine", "wine") + "wait\n")
        for app, desktop, choice, expected in (
                ("solidworks", "KDE", None, True), ("solidworks", "GNOME", None, False), ("solidworks", None, None, False),
                ("solidworks", "sway", "1", True), ("solidworks", "KDE", "0", False), ("edrawings", "KDE", "1", False),
                ("3dexperience", "KDE", None, True)):
            with self.subTest(app=app, desktop=desktop, choice=choice):
                env = {"PATH": os.environ["PATH"]}
                if desktop: env["XDG_CURRENT_DESKTOP"] = desktop
                if choice: env["SWL_DOCUMENT_WINDOWS"] = choice
                result = subprocess.run(["bash", "-c", script, "launcher", app], env=env, check=True,
                                        capture_output=True, text=True, timeout=10)
                self.assertEqual(result.stdout, "wine document-windows.exe\n" if expected else "")

    def test_3dexperience_launcher_is_installed_when_the_browser_has_downloaded_it(self):
        # Firefox downloads a file while the script waits. Only the complete 3DEXPERIENCE Launcher is installed.
        script = r"""
source lib/common.sh; source lib/3dexperience.sh
sleep() { command sleep 0.05; }
swl_notify() { echo "notify $2"; }
winepath() { echo "WIN:${2##*/}"; }
msiinfo() { printf 'Property\tValue\r\nProductName\t%s\r\n' "$(cat "$2")"; }
export SWL_3DX_LAUNCHER
swl_run_3dx "$@"
"""
        # A program and not a function: the script also uses `exec wine`, which would start the real one.
        wine = r"""#!/usr/bin/env bash
echo "wine $*"
[[ "$*" != msiexec* ]] || { mkdir -p "${SWL_3DX_LAUNCHER%/*}"; touch "$SWL_3DX_LAUNCHER"; }
"""
        firefox = r"""#!/usr/bin/env bash
[[ "$1" != --version ]] || { echo "Mozilla Firefox 162.0.1"; exit; }
echo "firefox $*" >&2
for i in "$@"; do [[ ! -d "$i" ]] || d="$i/downloads"; done
[[ "$PARTIAL" == 0 ]] || touch "$d/a file.msi.part"
printf '%s' "$NAME" > "$d/a file.msi"
sleep 0.6
"""
        for product, partial, installed, expected in (
                ("3DEXPERIENCE Launcher", 0, False, True), ("3DEXPERIENCE Launcher", 1, False, False),
                ("Another program", 0, False, False), ("3DEXPERIENCE Launcher", 0, True, False)):
            with self.subTest(product=product, partial=partial, installed=installed), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                (root / "bin").mkdir()
                for name, text in (("firefox", firefox), ("wine", wine)):
                    (root / "bin" / name).write_text(text)
                    (root / "bin" / name).chmod(0o755)
                launcher = root / ("prefix/drive_c/Program Files/Dassault Systemes/3DEXPERIENCE Launcher/"
                                   "3DEXPERIENCELauncherSysTray.exe")
                if installed:
                    launcher.parent.mkdir(parents=True)
                    launcher.touch()
                result = subprocess.run(
                    ["bash", "-euo", "pipefail", "-c", script, "launcher", "https://platform.example"], cwd=REPO,
                    env=os.environ | {"PATH": f"{root}/bin:{os.environ['PATH']}", "WINEPREFIX": str(root / "prefix"),
                                      "SWL_DATA": str(root / "data"), "SWL_LOGS": str(root / "logs"), "SWL_GPU": "all",
                                      "NAME": product, "PARTIAL": str(partial)},
                    capture_output=True, text=True, timeout=20)
                self.assertEqual(result.returncode, 0, result.stderr)
                log = root / "logs/3dexperience-launcher.log"
                calls = log.read_text() if log.exists() else ""
                self.assertEqual("msiexec /i WIN:a file.msi /qn" in calls, expected)
                self.assertEqual("Go on in the browser" in result.stdout, expected)
                profile = root / "data/3dexperience-browser"
                self.assertEqual(profile.stat().st_mode & 0o777, 0o700)
                self.assertIn("Windows NT 10.0; Win64; x64; rv:162.0) Gecko/20100101 Firefox/162.0",
                              (profile / "user.js").read_text())

    def test_winepath_failure_stops_launch_and_success_preserves_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "bin").mkdir()
            (root / "lib").mkdir()
            shutil.copy2(REPO / "bin/solidworks", root / "bin/solidworks")
            (root / "lib/common.sh").write_text('''
swl_use_wine() { :; }
swl_claim_prefix() { :; }
swl_end_background_when_closed() { :; }
swl_check_screen_layout() { echo layout >> "$ORDER"; }
swl_sync_dpi() { echo dpi >> "$ORDER"; }
swl_sync_theme() { :; }
swl_check_wine_build() { :; }
swl_stuck_processes() { :; }
swl_prepare_webview2_runtime() { :; }
swl_gl_identity() { :; }
swl_gst_registry() { :; }
swl_realview() { :; }
swl_sw_settings() { :; }
swl_remove_old_icons() { :; }
swl_remove_old_image_copies() { :; }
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

    def test_fixed_webview2_runtime_survives_setup_and_reaches_the_launcher(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        prefix = root / "prefix"
        app = prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS"
        app.mkdir(parents=True)
        (app / "SLDWORKS.exe").touch()
        runtime = root / "fixed browser runtime"
        runtime.mkdir()
        (runtime / "msedgewebview2.exe").write_bytes(b"fixture browser")

        winebin = root / "wine/bin"
        winebin.mkdir(parents=True)
        for name, body in {
            "wine": r'printf "%s\n" "${WEBVIEW2_BROWSER_EXECUTABLE_FOLDER:-default}" "$@"',
            "winepath": r'printf "WIN:%s\n" "$2"',
            "xrandr": "exit 1",
            "xrdb": "exit 1",
            "x86_64-w64-mingw32-gcc": r'''
[[ ${FAIL_COMPILER:-0} == 0 ]] || exit 1
while [[ "$1" != -o ]]; do shift; done
printf 'viewer helper fixture\n' > "$2"
printf 'compiled\n' >> "$SWL_DATA/viewer-builds"
''',
        }.items():
            path = winebin / name
            path.write_text("#!/usr/bin/env bash\n" + body + "\n")
            path.chmod(0o755)
        env = os.environ | {
            "PATH": "/usr/bin:/bin", "WINEPREFIX": str(prefix), "SWL_DATA": str(root / "data"),
            "SWL_WINE_DIR": str(winebin.parent), "SWL_GPU": "all", "SWL_DPI": "",
            "SWL_GL_IDENTITY": "0", "SWL_REALVIEW": "0", "SWL_PERF_PIPELINE": "1",
        }
        for key in ("SWL_WEBVIEW2_DIR", "WEBVIEW2_BROWSER_EXECUTABLE_FOLDER"):
            env.pop(key, None)

        subprocess.run(["bash", "-ec", "source lib/common.sh; swl_use_wine; swl_prepare_webview2_runtime 1"],
                       cwd=REPO, env=env | {"SWL_WEBVIEW2_DIR": str(runtime)}, check=True, timeout=10)
        selection = prefix / ".swl-webview2-directory"
        self.assertEqual(selection.read_bytes(), os.fsencode(runtime) + b"\0")

        launch = [REPO / "bin/solidworks"]
        log = root / "data/logs/solidworks-latest.log"
        subprocess.run(launch, env=env, check=True, capture_output=True, timeout=10)
        core = r"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\SLDWORKS.exe"
        self.assertEqual(log.read_text().splitlines(), [f"WIN:{runtime}", core])

        model = root / "part with spaces.SLDPRT"
        model.touch()
        viewer = launch + ["--edrawings", model]
        viewer_log = root / "data/logs/edrawings-latest.log"
        missing_viewer = subprocess.run(viewer, env=env, capture_output=True, text=True, timeout=10)
        self.assertEqual(missing_viewer.returncode, 1)
        self.assertIn("eDrawings not found", missing_viewer.stderr)
        legacy = prefix / "drive_c/Program Files/SOLIDWORKS Corp/eDrawings/eDrawings.exe"
        legacy.parent.mkdir(parents=True)
        legacy.touch()
        direct = subprocess.run(viewer, env=env | {"FAIL_COMPILER": "1"}, check=True, capture_output=True,
                                text=True, timeout=10)
        self.assertIn("could not build the eDrawings startup repaint helper", direct.stderr)
        self.assertEqual(viewer_log.read_text().splitlines(),
                         [f"WIN:{runtime}", r"C:\Program Files\SOLIDWORKS Corp\eDrawings\eDrawings.exe", f"WIN:{model}"])

        helper = root / "data/tools/edrawings-startup.exe"
        for install_dir in (r"Program Files\SOLIDWORKS Corp\eDrawings", r"Program Files\Common Files\eDrawings2026"):
            exe = prefix / "drive_c" / install_dir.replace("\\", "/") / "eDrawings.exe"
            exe.parent.mkdir(parents=True, exist_ok=True)
            exe.touch()
            subprocess.run(viewer, env=env, check=True, capture_output=True, timeout=10)
            expected_exe = rf"C:\{install_dir}\eDrawings.exe"
            self.assertEqual(viewer_log.read_text().splitlines(),
                             [f"WIN:{runtime}", str(helper), expected_exe, f"WIN:{model}"])
        self.assertEqual((root / "data/viewer-builds").read_text(), "compiled\n")
        self.assertEqual(list(helper.parent.iterdir()), [helper])
        self.assertEqual(log.read_text().splitlines(), [f"WIN:{runtime}", core])

        invalid = subprocess.run(launch, env=env | {"SWL_WEBVIEW2_DIR": str(root / "missing")},
                                 capture_output=True, text=True, timeout=10)
        self.assertNotEqual(invalid.returncode, 0)
        self.assertIn("WebView2 runtime executable not found", invalid.stderr)
        self.assertEqual(selection.read_bytes(), os.fsencode(runtime) + b"\0")

        (runtime / "msedgewebview2.exe").unlink()
        missing = subprocess.run(launch, env=env, check=True, capture_output=True, text=True, timeout=10)
        self.assertIn("saved WebView2 runtime directory is unavailable", missing.stderr)
        self.assertEqual(log.read_text().splitlines(), ["default", core])

    def test_webview2_install_timeout_reports_the_missing_runtime(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        tools = root / "tools"
        tools.mkdir()
        wine = tools / "wine"
        wine.write_text('''#!/bin/sh
printf '%s\n' "$*" >> "$TEST_CALLS"
[ "$1" != sc ] || exit 1
exec sleep 30
''')
        wine.chmod(0o755)
        calls = root / "calls"
        env = os.environ | {
            "PATH": f"{tools}:/usr/bin:/bin", "WINEPREFIX": str(root / "test prefix"),
            "SWL_GPU": "all", "SWL_WEBVIEW2_INSTALL_TIMEOUT": "0.1s", "TEST_CALLS": str(calls),
        }
        env.pop("swl_fixed_webview2", None)
        result = subprocess.run(
            ["bash", "-ec", 'source lib/common.sh; swl_fixed_webview2="$WINEPREFIX"; '
                            'swl_install_webview2_runtime fixture.exe'],
            cwd=REPO, env=env, capture_output=True, text=True, timeout=5,
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("WebView2 runtime was not found after the installer exited (124)", result.stderr)
        self.assertEqual(calls.read_text().splitlines(), ["sc start Schedule", "fixture.exe /silent /install"])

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
