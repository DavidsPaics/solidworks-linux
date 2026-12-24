"""Exercise install.sh with disposable fixtures and no Wine or SOLIDWORKS."""

import hashlib
import os
import pty
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile


REPO = Path(__file__).resolve().parents[1]


@unittest.skipIf(os.geteuid() == 0, "install.sh requires a non-root user")
class InstallMediaTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        checkout = self.root / "repo"
        self.install = checkout / "install.sh"
        self.trace = self.root / "trace"
        self.setup = self.root / "Setup fixture.exe"
        self.setup_file("2026 SP05.4")
        for name in ("install.sh", "lib/common.sh"):
            target = checkout / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(REPO / name, target)
        patches = checkout / "wine/patches"
        patches.mkdir(parents=True)
        (patches / "fixture.patch").write_text("test patch")
        patch_digest = hashlib.sha256(b"test patch").hexdigest()

        prefix = self.root / "prefix"
        clr = prefix / "drive_c/windows/Microsoft.NET/Framework64/v4.0.30319/clr.dll"
        clr.parent.mkdir(parents=True)
        clr.touch()
        (prefix / ".swl-prefix-ready").touch()
        self.registry = prefix / "system.reg"
        self.registry.write_text(
            r"[Software\\Microsoft\\NET Framework Setup\\NDP\\v4\\Full]"
            '\n"Release"=dword:00080ea8\n'
        )
        wine = self.root / "wine"
        self.script(wine / "bin/wine", "echo wine-fixture")
        (wine / ".swl-build").write_text(f"wine-fixture\n{patch_digest}\n")
        serial = self.root / "serial"
        serial.write_text("0" * 24)
        self.home = self.root / "home"
        self.bin = self.root / "bin"
        self.script(self.bin / "msiinfo", r"""
if [[ $3 == InstallExecuteSequence ]]; then
    printf 'Action\tCondition\tSequence\ns72\tS255\ti2\nInstallExecuteSequence\tAction\n'
    if [[ ${COPY_SPATIAL:-0} == 1 ]]; then printf 'CopySpatialIOP\tNOT REMOVE\t6543\n'; fi
    exit 0
fi
cab=$(cat "$2")
printf 'DiskId\tLastSequence\tDiskPrompt\tCabinet\n'
printf 'i2\ti4\tL64\tS255\nMedia\tDiskId\n1\t1\t\t%s\n' "$cab"
""")
        self.script(checkout / "scripts/03a-download-media.sh", 'echo download >> "$TRACE"')
        self.script(checkout / "scripts/03b-install-from-media.sh", 'printf "%s\n" "$1" >> "$TRACE"')
        for name in ("scripts/04-populate-prefix.sh", "bin/solidworks"):
            self.script(checkout / name, "exit 0")
        self.env = os.environ | {
            "HOME": str(self.home),
            "PATH": f"{self.bin}:/usr/bin:/bin",
            "SWL_DATA": str(self.root / "data"),
            "SWL_GPU": "all",
            "SWL_IGNORE_SPACE": "1",
            "SWL_WINE_DIR": str(wine),
            "SWL_WINE_TAG": "wine-fixture",
            "SW_SERIAL_FILE": str(serial),
            "TRACE": str(self.trace),
            "USER": "swl-test",
            "WINEPREFIX": str(prefix),
        }

    def setup_file(self, version):
        with ZipFile(self.setup, "w") as archive:
            archive.writestr("sldim/sldim.xml", f'<x a="SOLIDWORKS {version}"/><x a="{version}"/>')

    def script(self, path, body):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body + "\n")
        path.chmod(0o755)

    def media(self, folder, msi_path, cabinet=True):
        msi = folder / msi_path
        msi.parent.mkdir(parents=True)
        msi.write_text("core.cab")
        if cabinet:
            msi.with_name("CORE.CAB").touch()
        return msi

    def run_install(self, *args, status=0):
        self.trace.write_text("")
        result = subprocess.run(
            [self.install, "--no-deps", *args], cwd=self.root, env=self.env,
            stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=10,
        )
        self.assertEqual(result.returncode, status, result.stderr)
        return self.trace.read_text().splitlines(), result.stderr

    def test_unconfirmed_media_does_not_install_without_a_terminal(self):
        old = self.home / "Downloads/SOLIDWORKS Downloads/Older Version"
        self.media(old, "swwi/data/solidworks.msi")
        steps, error = self.run_install(self.setup, status=1)
        self.assertEqual(steps, ["download"])
        self.assertIn("rerun with --media DIR", error)

    def test_setup_retries_when_only_dotnet40_is_installed(self):
        self.registry.write_text(
            r"[Software\\Microsoft\\NET Framework Setup\\NDP\\v4\\Full]"
            '\n"Version"="4.0.30319"\n'
        )
        self.script(self.install.parent / "scripts/03-setup-prefix.sh", 'echo prefix-setup >> "$TRACE"')
        media = self.root / "DVD image"
        self.media(media, "64bit/SOLIDWORKS/SolidWorks.Msi")
        self.assertEqual(self.run_install("--media", media)[0], ["prefix-setup", str(media)])

    def test_help_shows_combined_media_and_setup_usage(self):
        result = subprocess.run(
            [self.install, "--help"], cwd=self.root, env=self.env,
            capture_output=True, text=True, timeout=10,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--media DIR [SETUP.exe]", result.stdout)
        self.assertNotIn("set -euo pipefail", result.stdout)
        self.assertEqual(result.stderr, "")
        self.assertFalse(self.trace.exists())

    def test_dvd_root_with_spaces_can_be_selected_and_reused_on_retry(self):
        dvd = self.root / "DVD image"
        self.media(dvd, "64bit/SOLIDWORKS/SolidWorks.Msi")
        steps, _ = self.run_install(self.setup, "--media", dvd.relative_to(self.root))
        self.assertEqual(steps, [str(dvd)])
        self.assertEqual(self.run_install(self.setup)[0], [str(dvd)])

    def test_missing_dvd_cabinet_blocks_wine_build_and_installation(self):
        dvd = self.root / "DVD image"
        self.media(dvd, "64bit/SOLIDWORKS/SolidWorks.Msi", cabinet=False)
        (Path(self.env["SWL_WINE_DIR"]) / ".swl-build").unlink()
        self.script(self.install.parent / "scripts/02-build-wine.sh", 'echo build >> "$TRACE"')
        self.env.pop("SW_SERIAL_FILE")
        steps, error = self.run_install("--media", dvd, status=1)
        self.assertEqual(steps, [])
        self.assertIn("Missing or unreadable cabinet", error)
        self.assertIn("core.cab", error)
        self.assertIn("media is incomplete or unreadable", error)

    def test_missing_spatial_archive_blocks_installation_before_serial_prompt(self):
        folder = self.root / "Downloaded media"
        msi = self.media(folder, "swwi/data/solidworks.msi")
        self.env["COPY_SPATIAL"] = "1"
        self.env.pop("SW_SERIAL_FILE")
        steps, error = self.run_install("--media", folder, status=1)
        self.assertEqual(steps, [])
        self.assertIn("Missing, empty or unreadable Spatial interoperability archive", error)
        self.assertIn(str(msi.with_name("spatialiop.zip")), error)

    def test_cabinet_matching_ignores_case_and_treats_brackets_literally(self):
        folder = self.root / "Downloaded media"
        msi = self.media(folder, "swwi/data/solidworks.msi", cabinet=False)
        msi.write_text("core[1].cab")
        msi.with_name("CORE1.CAB").touch()
        steps, error = self.run_install("--media", folder, status=1)
        self.assertEqual(steps, [])
        self.assertIn("core[1].cab", error)
        msi.with_name("CORE[1].CAB").touch()
        self.assertEqual(self.run_install("--media", folder)[0], [str(folder)])

    def test_folder_prompt_on_a_terminal_retries_and_offers_the_complete_folder(self):
        found = self.home / "Downloads/SOLIDWORKS Downloads/SOLIDWORKS 2026 SP05.4"
        self.media(found, "SOLIDWORKS/SolidWorks.Msi")
        for typed, expected in (("~/nowhere\n\n", found), (f"  '{found}' \n", found)):
            with self.subTest(typed=typed):
                shutil.rmtree(self.root / "data", ignore_errors=True)  # forget the folder of the last round
                keyboard, terminal = pty.openpty()
                self.addCleanup(os.close, keyboard)
                os.write(keyboard, typed.encode())
                self.trace.write_text("")
                result = subprocess.run(
                    [self.install, "--no-deps", "--no-3dexperience", self.setup], cwd=self.root, env=self.env,
                    stdin=terminal, capture_output=True, text=True, timeout=10,
                )
                os.close(terminal)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(self.trace.read_text().splitlines(), ["download", str(expected)])
                if "nowhere" in typed:
                    self.assertIn(f"installation files found in: {self.home}/nowhere", result.stderr)

    def test_3dexperience_is_asked_for_and_can_be_chosen_or_added_later(self):
        folder = self.root / "Downloaded media"
        self.media(folder, "swwi/data/solidworks.msi")
        marker = self.root / "prefix/.swl-3dexperience"
        for typed, options, chosen in (("y\n", (), True), ("\n", (), False), ("n\n", (), False),
                                       ("", ("--3dexperience",), True), ("", ("--no-3dexperience",), False)):
            with self.subTest(typed=typed, options=options):
                marker.unlink(missing_ok=True)
                keyboard, terminal = pty.openpty()
                self.addCleanup(os.close, keyboard)
                os.write(keyboard, typed.encode())
                result = subprocess.run([self.install, "--no-deps", *options, "--media", folder], cwd=self.root,
                                        env=self.env, stdin=terminal, capture_output=True, text=True, timeout=10)
                os.close(terminal)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual("Do you also want to use 3DEXPERIENCE" in result.stderr, not options)
                self.assertEqual((marker.exists(), "--3dexperience ADDRESS" in result.stderr), (chosen, chosen))
        # Later, for an installed SOLIDWORKS. Without one, the option alone is not enough.
        self.assertIn("Usage", self.run_install("--3dexperience", status=1)[1])
        program = self.root / "prefix/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
        program.parent.mkdir(parents=True)
        program.touch()
        marker.unlink(missing_ok=True)
        self.assertEqual(self.run_install("--3dexperience")[0], [])
        self.assertTrue(marker.exists())

    def test_problems_are_reported_before_the_long_steps(self):
        self.setup_file("2027 SP0")
        trace, error = self.run_install(self.setup, status=1)
        self.assertIn("setup file for SOLIDWORKS 2027 SP0, but this project needs 2026", error)
        self.setup.write_text("<html>an error page saved as .exe</html>")
        self.assertIn("not a SOLIDWORKS setup file", self.run_install(self.setup, status=1)[1])
        self.setup_file("2026 SP05.4")
        self.env.pop("SWL_IGNORE_SPACE")
        self.script(self.bin / "df", "printf 'Avail\\n%s\\n' $((20 * 1048576))")
        trace, error = self.run_install(self.setup, status=1)
        self.assertRegex(error, r"only 20 GB are free .* needs about 50 GB")
        self.assertEqual(trace, [])

    def test_missing_serial_input_stops_before_wine_build(self):
        folder = self.root / "Downloaded media"
        self.media(folder, "swwi/data/solidworks.msi")
        (Path(self.env["SWL_WINE_DIR"]) / ".swl-build").unlink()
        self.script(self.install.parent / "scripts/02-build-wine.sh", 'echo build >> "$TRACE"')
        self.env["SW_SERIAL_FILE"] = str(folder)
        steps, error = self.run_install("--media", folder, status=1)
        self.assertEqual(steps, [])
        self.assertIn("SW_SERIAL_FILE must point to a readable file", error)

        self.env.pop("SW_SERIAL_FILE")
        steps, error = self.run_install("--media", folder, status=1)
        self.assertEqual(steps, [])
        self.assertIn("Set SW_SERIAL_FILE for a noninteractive install", error)

    def test_bad_serial_length_stops_before_wine_build(self):
        folder = self.root / "Downloaded media"
        self.media(folder, "swwi/data/solidworks.msi")
        (Path(self.env["SWL_WINE_DIR"]) / ".swl-build").unlink()
        self.script(self.install.parent / "scripts/02-build-wine.sh", 'echo build >> "$TRACE"')
        serial_file = Path(self.env["SW_SERIAL_FILE"])
        serial_file.write_text("short fixture")
        steps, error = self.run_install("--media", folder, status=1)
        self.assertEqual(steps, [])
        self.assertIn("serial number must contain 24 letters or digits", error)
        self.assertNotIn("short fixture", error)

    def test_serial_can_be_entered_again_after_the_installation(self):
        self.env["WINEPREFIX"] = str(self.root / "prefix")
        run = lambda *args: subprocess.run([self.install, *args], env=self.env, capture_output=True, text=True,
                                           stdin=subprocess.DEVNULL, timeout=20)
        self.assertIn("not installed yet", run("--serial").stderr)
        exe = self.root / "prefix/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
        exe.parent.mkdir(parents=True)
        exe.touch()
        self.assertIn("cannot be combined", run("--serial", "--media", str(self.root)).stderr)

        saved = self.root / "saved.reg"
        self.script(self.root / "wine/bin/winepath", 'echo "$2"')
        self.script(self.root / "wine/bin/wine", f"""
case "$1" in
    regedit) cp "$3" "{saved}" ;;
    reg) tr -d '\\r' < "{saved}" | sed -n 's/^"SolidWorks"=/    SolidWorks    REG_SZ    /p' | tr -d '"' ;;
esac
printf '%s\\n' "$*" >> "{self.root}/commands"
""")
        Path(self.env["SW_SERIAL_FILE"]).write_text("ABCD 1234 5678 9012 3456 7890\n")
        result = run("--serial")
        self.assertEqual(result.returncode, 0, result.stderr)
        text = saved.read_text()
        self.assertEqual(text.count('"SolidWorks"="ABCD 1234 5678 9012 3456 7890"'), 2)
        self.assertEqual(text.count('"Serial Number"="ABCD 1234 5678 9012"'), 2)
        self.assertEqual(text.count('"Serial Number Extra"="3456 7890"'), 2)
        self.assertIn("[HKEY_LOCAL_MACHINE\\Software\\Wow6432Node\\SolidWorks\\Security]", text)
        self.assertNotIn("1234", result.stderr + result.stdout + (self.root / "commands").read_text())
        self.assertFalse(self.trace.exists())    # no download, no installation

        Path(self.env["SW_SERIAL_FILE"]).write_text("1234\n")
        self.assertIn("must contain 24", run("--serial").stderr)

    def test_replaced_core_msi_invalidates_cached_selection(self):
        folder = self.root / "Downloaded media"
        msi = self.media(folder, "swwi/data/solidworks.msi")
        self.assertEqual(self.run_install(self.setup, "--media", folder)[0], [str(folder)])
        msi.write_text("CORE.CAB")
        self.assertEqual(self.run_install(self.setup, status=1)[0], ["download"])

    def test_interrupted_install_retries_even_after_exe_is_written(self):
        folder = self.root / "Downloaded media"
        self.media(folder, "swwi/data/solidworks.msi")
        self.script(self.install.parent / "scripts/03b-install-from-media.sh", r'''
printf '%s\n' "$1" >> "$TRACE"
app="$WINEPREFIX/drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
if [[ ! -f "$app" ]]; then
    mkdir -p "$(dirname "$app")"
    touch "$app"
    exit 1
fi
''')
        self.assertEqual(self.run_install(self.setup, "--media", folder, status=1)[0], [str(folder)])
        steps, output = self.run_install(self.setup)
        self.assertEqual(steps, [str(folder)])
        self.assertIn("retrying unfinished installation", output)
        self.assertEqual(self.run_install(self.setup)[0], [])


if __name__ == "__main__":
    unittest.main()
