"""Verify that the copied hives and AppData belong to the same Windows profile."""

import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest


REPO = Path(__file__).resolve().parents[1]
CORE = Path("Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe")
WEBVIEW = Path("Program Files (x86)/Microsoft/EdgeWebView/Application")


@unittest.skipUnless(shutil.which("rsync"), "requires rsync")
class CopyProfileTests(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        self.windows = root / "Windows mount"
        self.data = root / "Linux data"
        self.copy = self.data / "wincopy"
        self.drive = root / "prefix/drive_c"
        self.log = root / "extractions"
        tools = root / "tools/bin"
        tools.mkdir(parents=True)
        (self.drive / "windows/Fonts").mkdir(parents=True)
        (self.drive / "windows/Fonts/segoeui.ttf").touch()
        (self.windows / CORE).parent.mkdir(parents=True)
        (self.windows / CORE).write_text("fixture, never executed")
        (self.windows / "Windows/Fonts").mkdir(parents=True)
        config = self.windows / "Windows/System32/config"
        config.mkdir(parents=True)
        for name in ("SOFTWARE", "SYSTEM"):
            (config / name).write_text(name)

        scripts = {
            "winepath": r"""
case "${WINEPATH_RESULT:-ok}" in
    empty) exit 0 ;;
    fail) exit 1 ;;
esac
printf '%s\n' "$2"
""",
            "wine": r"""
if [[ "$1" == regedit ]]; then
    printf '%s\n' "$3" >> "$IMPORTS"
    [[ -z "$3" || -f "$3" ]]
fi
""",
            "wineserver": ":",
            "curl": "exit 6",   # offline: these tests must not download Gecko
            "python": r"""
printf '%s: %s\n' "$4" "$(cat "$3/NTUSER.DAT")" >> "$EXTRACTIONS"
mkdir -p "$5"
printf 'registry fixture\n' > "$5/40-hklm-services.reg"
""",
        }
        for name, body in scripts.items():
            path = tools / name
            path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body + "\n")
            path.chmod(0o755)
        self.env = os.environ | {
            "USER": "linux-user", "SWL_DATA": str(self.data), "SWL_WINCOPY": str(self.copy),
            "SWL_REGOUT": str(self.data / "reg"), "SWL_WIN_MNT": str(self.windows),
            "SWL_WIN_USER": "", "WINEPREFIX": str(self.drive.parent),
            "SWL_PYTHON": str(tools / "python"), "SWL_WINE_DIR": str(tools.parent),
            "SWL_GPU": "all", "SWL_REEXTRACT": "0", "EXTRACTIONS": str(self.log),
            "IMPORTS": str(root / "imports"), "XDG_CACHE_HOME": str(root / "cache"),
        }

    def add_profile(self, name, with_appdata=True):
        profile = self.windows / "Users" / name
        profile.mkdir(parents=True)
        (profile / "NTUSER.DAT").write_text(name)
        if with_appdata:
            data = profile / "AppData/Roaming/SOLIDWORKS"
            data.mkdir(parents=True)
            (data / name).touch()
        return profile

    def run_script(self, name, expected=0, args=(), **env):
        result = subprocess.run(
            [REPO / "scripts" / name, *args], env=self.env | env,
            capture_output=True, text=True, timeout=15,
        )
        self.assertEqual(result.returncode, expected, result.stderr)
        return result.stderr

    def test_second_users_settings_are_selected_and_registry_is_refreshed(self):
        self.add_profile("A User")
        self.add_profile("Zoe User")
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="A User")
        self.run_script("04-populate-prefix.sh")
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Zoe User")
        self.run_script("04-populate-prefix.sh")
        self.run_script("04-populate-prefix.sh")
        self.assertEqual(self.log.read_text().splitlines(), ["A User: A User", "Zoe User: Zoe User"])
        self.assertTrue((self.drive / "users/linux-user/AppData/Roaming/SOLIDWORKS/Zoe User").exists())

    def test_no_appdata_and_empty_webview_directory_are_valid(self):
        self.add_profile("No AppData", with_appdata=False)
        (self.windows / WEBVIEW).mkdir(parents=True)
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="No AppData")
        self.run_script("04-populate-prefix.sh")
        self.assertEqual(self.log.read_text().strip(), "No AppData: No AppData")

    def test_webview_picks_newest_version_directory(self):
        self.add_profile("Windows")
        for version in ("99.0.0.0", "100.0.0.0"):
            (self.windows / WEBVIEW / version).mkdir(parents=True)
        (self.windows / WEBVIEW / "999.0.0.0").touch()
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Windows")
        self.assertEqual([path.name for path in (self.copy / WEBVIEW).iterdir()], ["100.0.0.0"])

    def test_copy_and_population_preserve_both_edrawings_install_paths(self):
        self.add_profile("Windows")
        for folder in ("Program Files/SOLIDWORKS Corp/eDrawings", "Program Files/Common Files/eDrawings2026"):
            path = self.windows / folder / "eDrawings.exe"
            path.parent.mkdir(parents=True)
            path.write_text(folder)
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Windows")
        self.run_script("04-populate-prefix.sh")
        for folder in ("Program Files/SOLIDWORKS Corp/eDrawings", "Program Files/Common Files/eDrawings2026"):
            path = Path(folder) / "eDrawings.exe"
            self.assertEqual((self.copy / path).read_text(), folder)
            self.assertEqual((self.drive / path).read_text(), folder)

    def test_incomplete_or_conflicting_copy_is_rejected_before_extraction(self):
        self.add_profile("Windows")
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Windows")
        self.assertIn("differs from the copied profile", self.run_script(
            "04-populate-prefix.sh", 1, SWL_WIN_USER="Another User",
        ))
        incomplete = self.copy / "hives/.swl-copy-incomplete"
        incomplete.touch()
        self.assertIn("Windows copy is incomplete", self.run_script("04-populate-prefix.sh", 1))
        self.assertFalse(self.log.exists())
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Windows")
        self.assertFalse(incomplete.exists())
        self.run_script("04-populate-prefix.sh")

    def test_legacy_copy_with_several_profiles_accepts_an_explicit_profile(self):
        self.add_profile("Zoe User")
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Zoe User")
        (self.copy / "hives/.swl-windows-user").unlink()
        (self.copy / "Users/A User").mkdir()
        self.assertIn("multiple Windows profiles", self.run_script("04-populate-prefix.sh", 1))
        self.run_script("04-populate-prefix.sh", SWL_WIN_USER="Zoe User")
        self.assertEqual(self.log.read_text().strip(), "Zoe User: Zoe User")

    def test_import_requires_a_converted_windows_path(self):
        self.add_profile("Windows")
        self.run_script("01-copy-from-windows.sh", SWL_WIN_USER="Windows")
        self.assertIn("cannot convert registry path", self.run_script(
            "04-populate-prefix.sh", 1, WINEPATH_RESULT="empty",
        ))
        self.assertFalse(Path(self.env["IMPORTS"]).exists())
        self.assertIn("cannot convert registry path", self.run_script(
            "04-populate-prefix.sh", 1, args=("--no-copy",), WINEPATH_RESULT="fail",
        ))
        self.assertFalse(Path(self.env["IMPORTS"]).exists())
