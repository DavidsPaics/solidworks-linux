"""DrawCompare setup with stand-ins for Wine and winetricks."""

import fcntl
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[1]
SCRIPT = REPO / "scripts/setup-drawcompare.sh"
KEY = r"HKCR\CLSID\{e8b4a7f7-f2cf-413b-aba0-22648eafc93a}\LocalServer32"


class DrawCompareTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.prefix = root / "test prefix"
        drive = self.prefix / "drive_c"
        self.runtime = drive / "windows/syswow64/MSVBVM60.DLL"
        self.runtime.parent.mkdir(parents=True)
        self.exe = drive / "Program Files/SOLIDWORKS Corp/SOLIDWORKS/SwVBAServer/DrawCompare.EXE"
        self.exe.parent.mkdir(parents=True)
        self.exe.touch()
        self.app = self.exe.parents[1] / "SLDWORKS.exe"
        self.app.touch()
        self.winpath = "C:\\" + str(self.exe.relative_to(drive)).replace("/", "\\")
        self.trace = root / "calls"
        tools = root / "wine/bin"
        tools.mkdir(parents=True)
        self.env = os.environ | {
            "SWL_DATA": str(root), "WINEPREFIX": str(self.prefix), "SWL_WINE_DIR": str(tools.parent),
            "TRACE": str(self.trace), "RUNTIME": str(self.runtime), "SERVER": str(self.exe),
            "REG32": self.winpath, "REG64": "", "KEY": KEY, "PATH": f"{tools}:/usr/bin:/bin",
            "LONG_PATH": self.winpath, "REG_STATUS": "0", "QUERY_STATUS": "0", "INSTALL": "",
            "VALUE_TYPE": "REG_SZ", "PATH_STATUS": "0",
        }
        for name, body in {
            "winetricks": r'''
                echo "winetricks $*" >> "$TRACE"
                case "$INSTALL" in fail) exit 1 ;; partial) exit 0 ;; esac
                echo dll > "$RUNTIME"''',
            "wine": r'''
                if [ "$1" = "$SERVER" ] && [ "$2" = /RegServer ]; then
                    echo register >> "$TRACE"
                    [ "$REG_STATUS" != 53 ] || echo "WINEDEBUG=$WINEDEBUG" >> "$TRACE"
                    exit "$REG_STATUS"
                fi
                [ "$1 $2 $3 $4" = "reg query $KEY /ve" ] || exit 2
                echo "$5" >> "$TRACE"
                [ "$QUERY_STATUS" = 0 ] || exit "$QUERY_STATUS"
                case "$5" in /reg:64) value=$REG64 ;; /reg:32) value=$REG32 ;; *) exit 2 ;; esac
                [ -n "$value" ] || exit 1
                printf '    (Standard)    %s    %s\r\n' "$VALUE_TYPE" "$value"''',
            "winepath": r'''
                [ "$1" = -u ] || exit 2
                [ "$PATH_STATUS" = 0 ] || exit "$PATH_STATUS"
                case "$2" in "$LONG_PATH"|C:\\SHORT.EXE) echo "$SERVER" ;; *) echo /wrong ;; esac''',
        }.items():
            (tools / name).write_text("#!/bin/sh\n" + body + "\n")
            (tools / name).chmod(0o755)

    def setup_drawcompare(self, *args, error=None, **env):
        self.trace.write_text("")
        result = subprocess.run([SCRIPT, *args], cwd=REPO, env=self.env | env,
                                capture_output=True, text=True, timeout=10)
        if error is None:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stderr)
            self.assertIn(error, result.stderr)
        return self.trace.read_text().splitlines()

    def test_help_and_invalid_arguments_do_not_change_the_prefix(self):
        self.assertEqual(self.setup_drawcompare("--help"), [])
        self.assertEqual(self.setup_drawcompare("--install-vb6", "extra", error="Usage"), [])
        self.assertFalse(self.runtime.exists())

    def test_requires_finished_install_and_one_server(self):
        pending = self.prefix / ".swl-media-install-pending"
        pending.touch()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="install.sh"), [])
        pending.unlink()
        self.app.unlink()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="install.sh"), [])
        self.app.touch()
        duplicate = self.exe.with_name("drawcompare.exe")
        duplicate.touch()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="expected one"), [])
        duplicate.unlink()
        self.exe.unlink()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="expected one"), [])

    def test_locked_prefix_is_left_alone(self):
        fd = os.open(self.prefix, os.O_RDONLY)
        self.addCleanup(os.close, fd)
        fcntl.flock(fd, fcntl.LOCK_EX)
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="another operation"), [])

    def test_cannot_install_without_the_session_lock(self):
        (self.prefix / ".swl-closing").mkdir()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="could not lock"), [])

    def test_live_update_claim_is_respected_but_stale_claim_is_ignored(self):
        claim = self.prefix / ".swl-in-use.update"
        start = Path("/proc/self/stat").read_text().rsplit(") ", 1)[1].split()[19]
        claim.write_text(f"{os.getpid()} {start}\n")
        self.assertEqual(self.setup_drawcompare("--install-vb6", error="prefix is in use"), [])
        self.assertEqual(claim.read_text(), f"{os.getpid()} {start}\n")
        claim.write_text(f"{os.getpid()} 0\n")
        self.runtime.write_text("dll")
        self.setup_drawcompare()

    def test_running_solidworks_without_a_launcher_claim_blocks_setup(self):
        with subprocess.Popen(["SLDWORKS.exe", "15"], executable="/usr/bin/sleep", env=self.env) as app:
            try:
                self.assertEqual(self.setup_drawcompare("--install-vb6", error="SOLIDWORKS is open"), [])
            finally:
                app.terminate()

    def test_launch_and_update_cannot_start_during_runtime_install(self):
        # Attempt the same claims as the launchers while Winetricks is still running.
        tools = Path(self.env["SWL_WINE_DIR"]) / "bin"
        (tools / "winetricks").write_text("""#!/bin/bash
            for app in solidworks edrawings 3dexperience update; do
                message=$(bash -ec 'source lib/common.sh; swl_claim_prefix "$1"' bash "$app" 2>&1) && exit 1
                [[ $message == *"DrawCompare setup is still running"* ]] || exit 1
            done
            echo dll > "$RUNTIME"
        """)
        self.assertEqual(self.setup_drawcompare("--install-vb6"), ["register", "/reg:64", "/reg:32"])
        subprocess.run(["bash", "-ec", "source lib/common.sh; swl_claim_prefix solidworks"],
                       cwd=REPO, env=self.env, check=True, timeout=5)

    def test_no_download_without_consent_or_when_already_installed(self):
        system32 = self.runtime.parents[1] / "system32"
        system32.mkdir()
        (system32 / self.runtime.name).write_text("64-bit")
        self.assertEqual(self.setup_drawcompare(error="--install-vb6"), [])
        calls = ["register", "/reg:64", "/reg:32"]
        self.assertEqual(self.setup_drawcompare("--install-vb6"), ["winetricks -q vb6run", *calls])
        self.assertEqual(self.setup_drawcompare("--install-vb6"), calls)
        self.runtime.rename(self.exe.with_name("msvbvm60.dll"))
        self.assertEqual(self.setup_drawcompare(), calls)

    def test_bad_runtime_is_reported_before_install_or_registration(self):
        self.runtime.touch()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error=str(self.runtime)), [])
        self.assertEqual(self.runtime.read_bytes(), b"")
        self.runtime.write_text("dll")
        local = self.exe.with_name("msvbvm60.dll")
        local.touch()
        self.assertEqual(self.setup_drawcompare("--install-vb6", error=str(local)), [])
        self.assertEqual(local.read_bytes(), b"")
        local.unlink()
        self.runtime.with_name("msvbvm60.dll").write_text("other")
        self.assertEqual(self.setup_drawcompare(error="multiple copies"), [])

    def test_failed_or_incomplete_runtime_install_stops_before_registration(self):
        for status, error in (("fail", "could not install"), ("partial", "still missing")):
            calls = self.setup_drawcompare("--install-vb6", INSTALL=status, error=error)
            self.assertEqual(calls, ["winetricks -q vb6run"])

    def test_loader_errors_are_visible_unless_silenced(self):
        self.runtime.write_text("dll")
        for setting in ("", "-all", "+loaddll"):
            calls = self.setup_drawcompare(REG_STATUS="53", WINEDEBUG=setting, error="exit 53")
            self.assertEqual(calls, ["register", "WINEDEBUG=" + (setting or "-all,err+module")])

    def test_checks_registration_even_after_successful_exit(self):
        self.runtime.write_text("dll")
        self.assertEqual(self.setup_drawcompare(REG_STATUS="1", error="/RegServer failed"), ["register"])
        self.assertEqual(self.setup_drawcompare(REG_STATUS="124", error="/RegServer timed out"), ["register"])
        self.setup_drawcompare(REG32="", error="did not register")
        self.setup_drawcompare(REG32=r"C:\Other\drawcompare.exe", error="32-bit")
        self.setup_drawcompare(REG64=r"C:\Old\drawcompare.exe", error="64-bit")
        self.setup_drawcompare(REG64=f'"{self.winpath}', error="64-bit")
        self.setup_drawcompare(REG32=f'{self.winpath}.bak', error="32-bit")
        self.assertEqual(self.setup_drawcompare(QUERY_STATUS="124", error="could not query"),
                         ["register", "/reg:64"])

    def test_accepts_quoted_names_and_short_names(self):
        self.runtime.write_text("dll")
        self.setup_drawcompare(REG32=f'"{self.winpath}" /Embedding')
        self.assertEqual(self.setup_drawcompare(REG64=r"C:\SHORT.EXE"), ["register", "/reg:64"])

    def test_path_lookup_failure_is_not_a_registration_conflict(self):
        self.runtime.write_text("dll")
        self.setup_drawcompare(PATH_STATUS="124", error="could not resolve the 32-bit")
        self.assertEqual(self.setup_drawcompare(REG64=self.winpath, PATH_STATUS="1",
                                                error="could not resolve the 64-bit"),
                         ["register", "/reg:64"])

    def test_expandable_values_must_already_contain_a_literal_path(self):
        self.runtime.write_text("dll")
        self.setup_drawcompare(REG64=self.winpath, VALUE_TYPE="REG_EXPAND_SZ")
        variable = self.winpath.replace(r"C:\Program Files", "%ProgramFiles%")
        self.setup_drawcompare(REG64=variable, VALUE_TYPE="REG_EXPAND_SZ", error="64-bit")
        self.setup_drawcompare(REG64=self.winpath, VALUE_TYPE="REG_MULTI_SZ", error="64-bit")


if __name__ == "__main__":
    unittest.main()
