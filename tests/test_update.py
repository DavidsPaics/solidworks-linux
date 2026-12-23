"""Exercise ./update.sh and the launcher's notice with stand-ins for the build and the prefix setup."""

import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import time
import unittest


REPO = Path(__file__).resolve().parents[1]
GIT = ["git", "-c", "user.name=Test", "-c", "user.email=test@example.invalid"]


def script(path, body):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body)
    path.chmod(0o755)


class UpdateTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        self.upstream = self.root / "upstream"
        for name in ("lib", "scripts", "bin", "config", "wine/patches"):
            (self.upstream / name).mkdir(parents=True)
        for name in ("update.sh", "install.sh", "lib/common.sh", "config/wine-tweaks.reg"):
            shutil.copy2(REPO / name, self.upstream / name)
        (self.upstream / "wine/patches/0001-first.patch").write_text("first\n")
        # The stand-in builds a complete Wine next to the installed one, as scripts/02 does.
        script(self.upstream / "scripts/02-build-wine.sh", '''
source "$(dirname "$0")/../lib/common.sh"
echo build >> "$TRACE"
[[ "${FAIL_BUILD:-0}" == 0 ]] || exit 1
new="$SWL_WINE_DIR.new"
mkdir -p "$new/bin" "$new/share/wine"
printf '#!/bin/sh\\n' > "$new/bin/wine"; chmod +x "$new/bin/wine"
echo inf > "$new/share/wine/wine.inf"; touch -d @1000 "$new/share/wine/wine.inf"
swl_wine_build_id > "$new/.swl-build"
swl_swap_wine "$new"
''')
        script(self.upstream / "scripts/04-populate-prefix.sh", '''
source "$(dirname "$0")/../lib/common.sh"
echo "settings $*" >> "$TRACE"
for dir in system32 syswow64; do
    mkdir -p "$WINEPREFIX/drive_c/windows/$dir/gecko/$SWL_GECKO_VERSION/wine_gecko"
    echo dll > "$WINEPREFIX/drive_c/windows/$dir/gecko/$SWL_GECKO_VERSION/wine_gecko/xul.dll"
done
swl_settings_id > "$WINEPREFIX/.swl-settings"
''')
        script(self.upstream / "scripts/00-install-deps.sh", 'echo deps >> "$TRACE"\n')
        script(self.upstream / "bin/solidworks", 'echo "launcher $*" >> "$TRACE"\n')
        self.git("init", "-q", "-b", "main")
        self.commit("Start")
        self.repo = self.root / "repo"
        subprocess.run(["git", "clone", "-q", self.upstream, self.repo], check=True)

        self.data = self.root / "data"
        self.wine = self.data / "wine-install"
        self.trace = self.root / "trace"
        self.prefix = self.data / "prefix"
        self.tools = self.root / "tools"
        script(self.tools / "notify-send", 'echo "notify ${*: -1}" >> "$TRACE"\n')
        # No Windows program belongs to this prefix unless a test says so.
        script(self.tools / "pgrep", "exit 1\n")
        self.env = os.environ | {
            "PATH": f"{self.tools}:/usr/bin:/bin", "HOME": str(self.root), "SWL_DATA": str(self.data),
            "XDG_DATA_HOME": str(self.root / "share"), "WINEPREFIX": str(self.prefix), "SWL_GPU": "all",
            "TRACE": str(self.trace),
        }
        for name in ("SWL_WINE_DIR", "SWL_WINE_TAG", "SWL_LOGS"):
            self.env.pop(name, None)

    def git(self, *args):
        return subprocess.run([*GIT, *args], cwd=self.upstream, check=True, capture_output=True, text=True).stdout

    def commit(self, message):
        self.git("add", ".")
        self.git("commit", "-qm", message)

    def install(self):
        """An installation that matches the checkout."""
        exe = self.prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
        exe.parent.mkdir(parents=True)
        exe.touch()
        subprocess.run([self.repo / "scripts/02-build-wine.sh"], env=self.env, check=True)
        (self.prefix / ".update-timestamp").write_bytes(b"1000\r\n")
        subprocess.run([self.repo / "scripts/04-populate-prefix.sh"], env=self.env, check=True)
        self.trace.unlink()

    def update(self, *args, expected=0, **overrides):
        result = subprocess.run([self.repo / "update.sh", *args], env=self.env | overrides, cwd=self.root,
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, expected, result.stderr)
        return result.stderr

    def traced(self):
        lines = self.trace.read_text().splitlines() if self.trace.exists() else []
        self.trace.unlink(missing_ok=True)
        return lines

    def test_only_what_changed_is_updated_and_rollback_can_be_undone(self):
        self.assertIn("run ./install.sh first", self.update(expected=1))
        self.install()
        self.assertIn("already the newest version", self.update())
        self.assertEqual(self.traced(), [])
        old_build = (self.wine / ".swl-build").read_text()

        (self.upstream / "wine/patches/0002-second.patch").write_text("second\n")
        self.commit("Fix something in Wine")
        self.assertIn("  - Fix something in Wine", self.update())
        self.assertEqual(self.traced(), ["build"])
        new_build = (self.wine / ".swl-build").read_text()
        self.assertNotEqual(old_build, new_build)

        self.assertIn("before the last update", self.update("--rollback"))
        self.assertEqual((self.wine / ".swl-build").read_text(), old_build)
        self.assertEqual(self.traced(), [])
        self.assertIn("newest Wine", self.update("--rollback"))
        self.assertEqual((self.wine / ".swl-build").read_text(), new_build)

        with (self.upstream / "config/wine-tweaks.reg").open("a") as tweaks:
            tweaks.write("; changed\n")
        script(self.upstream / "scripts/00-install-deps.sh", 'echo new deps >> "$TRACE"\n')
        self.commit("Change a setting and a package")
        self.update()
        self.assertEqual(self.traced(), ["new deps", "settings --no-copy"])

    def test_prefix_is_updated_only_for_a_changed_wine_inf(self):
        self.install()
        stamp = self.prefix / ".update-timestamp"

        def release(number, inf, time):
            (self.upstream / f"wine/patches/{number:04}-fix.patch").write_text(f"{number}\n")
            build = self.upstream / "scripts/02-build-wine.sh"
            lines = [l if not l.startswith("echo inf") else
                     f'echo inf{inf} > "$new/share/wine/wine.inf"; touch -d @{time} "$new/share/wine/wine.inf"'
                     for l in build.read_text().splitlines()]
            build.write_text("\n".join(lines) + "\n")
            self.commit(f"Release {number}")

        # Same content with another time: the prefix is current, and Wine must not update it on its own.
        release(2, "", 2000)
        self.update()
        self.assertEqual(self.traced(), ["build"])
        self.assertEqual(stamp.read_text().strip(), "2000")
        release(3, "-changed", 3000)
        self.update()
        self.assertEqual(self.traced(), ["build", "settings --no-copy"])
        self.assertEqual(stamp.read_text().strip(), "2000")

    def test_a_failed_build_or_an_open_program_changes_nothing(self):
        self.install()
        old_build = (self.wine / ".swl-build").read_text()
        (self.upstream / "wine/patches/0002-second.patch").write_text("second\n")
        self.commit("Fix something in Wine")
        self.update(expected=1, FAIL_BUILD="1")
        self.assertEqual((self.wine / ".swl-build").read_text(), old_build)
        self.assertEqual(self.traced(), ["build"])

        program = subprocess.Popen(["SLDWORKS.exe", "30"], executable="/usr/bin/sleep", env=self.env)
        self.addCleanup(program.wait)
        self.addCleanup(program.kill)
        script(self.tools / "pgrep", f"echo {program.pid}\n")
        self.assertIn("SOLIDWORKS is open", self.update(expected=1))
        self.assertIn("SOLIDWORKS is open", self.update("--rollback", expected=1))
        self.assertEqual(self.traced(), [])
        # SOLIDWORKS can also be opened while Wine is being built.
        opened_later = subprocess.run([self.repo / "scripts/02-build-wine.sh"], env=self.env,
                                      capture_output=True, text=True)
        self.assertIn("SLDWORKS.exe is open, so Wine was not replaced", opened_later.stderr)
        self.assertEqual((self.wine / ".swl-build").read_text(), old_build)

    def test_waits_for_a_helper_program_that_is_still_closing(self):
        self.install()
        helper = subprocess.Popen([r"C:\Program Files\helper.exe", "2"], executable="/usr/bin/sleep", env=self.env)
        self.addCleanup(helper.wait)
        # Like the real pgrep, list the program only while it runs.
        script(self.tools / "pgrep", f"grep -qs '^State:.[RS]' /proc/{helper.pid}/status && echo {helper.pid}\n")
        output = self.update()
        self.assertEqual(output.count("waiting for helper.exe to close"), 1)
        self.assertIn("already the newest version", output)

    def test_local_changes_that_conflict_stop_the_update_with_an_explanation(self):
        self.install()
        (self.repo / "wine/patches/0001-first.patch").write_text("mine\n")
        (self.upstream / "wine/patches/0001-first.patch").write_text("theirs\n")
        self.commit("Change the first patch")
        self.assertIn("could not update the project files", self.update(expected=1))
        self.assertEqual((self.repo / "wine/patches/0001-first.patch").read_text(), "mine\n")
        self.assertEqual(self.traced(), [])

    def test_installer_points_to_the_update_command(self):
        self.install()
        result = subprocess.run([self.repo / "install.sh"], env=self.env, capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("run ./update.sh", result.stderr)

    def test_launcher_notice_appears_on_the_desktop_once_for_each_version(self):
        self.install()
        check = f'source "{self.repo}/lib/common.sh"; swl_check_wine_build'

        def notice():
            return subprocess.run(["bash", "-euc", check], env=self.env, check=True,
                                  capture_output=True, text=True).stderr

        self.assertEqual(notice(), "")
        (self.repo / "wine/patches/0002-second.patch").write_text("second\n")
        self.assertIn("update.sh", notice())
        self.assertIn("update.sh", notice())
        self.assertEqual(len(self.traced()), 1)

    def test_a_missing_notification_service_does_not_delay_the_start(self):
        # Without a service, notify-send waits a minute for one.
        script(self.tools / "notify-send", "exec sleep 20\n")
        start = time.monotonic()
        subprocess.run(["bash", "-c", 'source "$1/lib/common.sh"; swl_notify title text', "bash", REPO],
                       env=self.env, check=True)
        self.assertLess(time.monotonic() - start, 10)


if __name__ == "__main__":
    unittest.main()
