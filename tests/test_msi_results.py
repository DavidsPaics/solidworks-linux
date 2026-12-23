"""Exercise the media installer with a disposable prefix and mocked Wine."""

import fcntl
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest


REPO = Path(__file__).resolve().parents[1]


class MsiResultTests(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        prefix = root / "prefix"
        (prefix / "drive_c/windows").mkdir(parents=True)
        self.exe = prefix / "drive_c/Program Files/SOLIDWORKS Corp/SOLIDWORKS/SLDWORKS.exe"
        self.exe.parent.mkdir(parents=True)
        self.exe.write_text("existing executable")
        self.media = root / "media"
        msi = self.media / "SOLIDWORKS/SolidWorks.Msi"
        msi.parent.mkdir(parents=True)
        msi.touch()
        self.logs = root / "logs"
        self.data = root / "data"
        wine = root / "wine"
        tools = wine / "bin"
        tools.mkdir(parents=True)
        self.env = os.environ | {
            "PATH": f"{tools}:/usr/bin:/bin",
            "SWL_DATA": str(self.data),
            "SWL_LOGS": str(self.logs),
            "SWL_WINE_DIR": str(wine),
            "SWL_GPU": "all",
            "SWL_KEEP_MSI_LOG": "0",
            "SW_SERIAL": "0" * 24,
            "WINEPREFIX": str(prefix),
        }
        self.env.pop("SW_SERIAL_FILE", None)
        self.env.pop("SWL_MEDIA_INSTALL_LOCKED", None)
        self.env.pop("SWL_ADDINS", None)
        scripts = {
            "cp": r'''
if [[ ${MSI_COPY_FAIL:-0} == 1 && ${@: -2:1} == */eDrawings.msi ]]; then
    printf 'unfinished copy' > "${@: -1}"
    exit 1
fi
exec /usr/bin/cp "$@"
''',
            "msiinfo": r'''
if [[ $3 == InstallExecuteSequence ]]; then
    printf 'Action\tCondition\tSequence\ns72\tS255\ti2\nInstallExecuteSequence\tAction\n'
    if [[ ${COPY_SPATIAL:-0} == 1 ]]; then printf 'CopySpatialIOP\tNOT REMOVE\t6543\n'; fi
fi
if [[ $3 == Feature ]]; then
    if [[ $2 == */eDrawings/eDrawings.msi ]]; then
        case ${DRAWING_FEATURES:-valid} in
            missing) exit 1 ;;
            empty) printf '\n\n\n'; exit 0 ;;
        esac
    fi
    printf '\n\n\nCore\n'
fi
# what msitools does with a package that holds a text longer than 64 KB, once it was edited
if grep -qs '^edited long text' "$2"; then echo "CRITICAL: string table load failed! (1 != 2), please report" >&2; fi
''',
            "msibuild": r'''
if grep -qs '^long text' "$1"; then
    sed -i 's/^long text/edited long text/' "$1"
    echo "CRITICAL: string table load failed! (1 != 2), please report" >&2
fi
''',
            "winepath": r'''
if [[ $2 == */.msi-*/* && "${LOG_PATH_EMPTY:-0}" == 1 ]]; then exit 0; fi
if [[ $2 == */eDrawings.msi && "${MSI_PATH_EMPTY:-0}" == 1 ]]; then exit 0; fi
printf '%s\n' "$2"
''',
            "7z": "exit 1",
            "wine": r'''
[[ $1 == msiexec && $5 == /norestart && $6 == '/l*v' ]]
printf '%s\n' "$*" >> "$SWL_DATA/msiexec.txt"
[[ $(stat -c '%a' "$(dirname "$7")") == 700 ]]
for fd in /proc/$$/fd/*; do [[ ! "$fd" -ef "$WINEPREFIX" ]]; done
result=1
rc=${MSI_EXIT:-0}
if [[ $3 == */eDrawings/eDrawings.msi ]]; then rc=${EDRAWINGS_EXIT:-$rc}; fi
if [[ $3 == *"/SOLIDWORKS Flow Simulation.msi" ]]; then rc=${FLOW_EXIT:-$rc}; fi
if [[ $rc == 67 ]]; then result=0; fi
{
    if [[ $rc == 67 && ${3,,} == */solidworks.msi ]]; then
        printf 'Action ended 01:02:03: CopySpatialIOP. Return value 0.\n'
    fi
    printf 'Action ended 01:02:03: INSTALL. Return value %s.\n' "$result"
} > "$7"
printf 'SOLIDWORKSSERIALNUMBER=test-only\n' >> "$7"
exit "$rc"
''',
        }
        for name, body in scripts.items():
            script = tools / name
            script.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body + "\n")
            script.chmod(0o755)

    def run_installer(self, *products, msi_exit=0, status=0):
        result = subprocess.run(
            [REPO / "scripts/03b-install-from-media.sh", self.media, *products],
            env=self.env | {"MSI_EXIT": str(msi_exit)}, capture_output=True, text=True, timeout=15,
        )
        self.assertEqual(result.returncode, status, result.stderr)
        return result.stderr

    def test_existing_executable_does_not_hide_core_msi_failure(self):
        output = self.run_installer("core", msi_exit=67, status=1)
        self.assertIn("SOLIDWORKS MSI failed with exit 67", output)
        self.assertNotIn("installed. Next", output)
        self.assertEqual(self.exe.read_text(), "existing executable")
        summary = self.logs / "msi-SOLIDWORKS.log.summary"
        self.assertEqual(list(self.logs.iterdir()), [summary])
        self.assertEqual(summary.read_text(),
                         "Action ended 01:02:03: CopySpatialIOP. Return value 0.\n"
                         "Action ended 01:02:03: INSTALL. Return value 0.\n")

    def test_core_preflight_rejects_missing_spatial_archive(self):
        self.env["COPY_SPATIAL"] = "1"
        output = self.run_installer("core", status=1)
        self.assertIn("Missing, empty or unreadable Spatial interoperability archive", output)
        self.assertFalse(self.logs.exists())

    def test_existing_prefix_lock_blocks_staging_and_installation(self):
        fd = os.open(self.env["WINEPREFIX"], os.O_RDONLY | os.O_DIRECTORY)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            output = self.run_installer("core", status=1)
        finally:
            os.close(fd)
        self.assertIn("another operation is using", output)
        self.assertFalse((self.data / "msiwork").exists())
        self.assertFalse(self.logs.exists())

    def test_success_and_reboot_success_keep_private_logs_on_request(self):
        self.env["SWL_KEEP_MSI_LOG"] = "1"
        for code in (0, 105, 194):
            with self.subTest(code=code):
                self.assertIn("installed. Next", self.run_installer("core", msi_exit=code))
                log = self.logs / "msi-SOLIDWORKS.log"
                self.assertEqual(log.stat().st_mode & 0o777, 0o600)
                self.assertFalse(list(self.logs.glob(".msi-*")))

    def test_missing_explicit_product_does_not_run_core(self):
        output = self.run_installer("core", "flow", status=1)
        self.assertIn("flow: MSI not found in media:", output)
        self.assertFalse(self.logs.exists())

    def test_explicit_product_failure_fails_but_default_optional_product_warns(self):
        drawing_msi = self.media / "eDrawings/eDrawings.msi"
        drawing_msi.parent.mkdir()
        drawing_msi.touch()
        self.env["EDRAWINGS_EXIT"] = "67"
        output = self.run_installer("edrawings", status=1)
        self.assertIn("eDrawings MSI failed with exit 67", output)
        self.assertNotIn("installed. Next", output)

        output = self.run_installer()
        self.assertIn("eDrawings MSI failed with exit 67", output)
        self.assertIn("installed. Next", output)

    def test_default_install_includes_the_addins_in_the_media(self):
        for name in ("Flow Simulation/SOLIDWORKS Flow Simulation.msi", "plastics/SOLIDWORKS Plastics.msi",
                     "cam/SOLIDWORKS CAM.msi", "marketplace/3dexperience marketplace.msi"):
            (self.media / name).parent.mkdir()
            (self.media / name).touch()
        output = self.run_installer()
        self.assertIn("products: SOLIDWORKS, Flow Simulation, SOLIDWORKS Plastics, SOLIDWORKS CAM, 3DEXPERIENCE Marketplace\n", output)
        for name in ("Flow Simulation", "SOLIDWORKS Plastics", "SOLIDWORKS CAM", "3DEXPERIENCE Marketplace"):
            self.assertIn(f"installing {name}\n", output)
        self.assertNotIn("MSI failed", output)

        self.env["FLOW_EXIT"] = "67"
        output = self.run_installer()
        self.assertIn("Flow Simulation MSI failed with exit 67", output)
        self.assertIn("installing SOLIDWORKS Plastics\n", output)
        self.assertNotIn("Plastics MSI failed", output)
        self.assertIn("installed. Next", output)

        self.env["SWL_ADDINS"] = "0"
        self.assertIn("products: SOLIDWORKS\n", self.run_installer())
        self.env["SWL_FROM_INSTALL"] = "1"     # install.sh goes on by itself
        self.assertNotIn("Next:", self.run_installer())

    def test_package_that_msibuild_would_damage_is_installed_unedited(self):
        packages = {"marketplace": "marketplace/3dexperience marketplace.msi", "cam": "cam/SOLIDWORKS CAM.msi"}
        for name, label, text in (("marketplace", "3DEXPERIENCE Marketplace", "long text"),
                                  ("cam", "SOLIDWORKS CAM", "short text")):
            msi = self.media / packages[name]
            msi.parent.mkdir()
            msi.write_text(text)
            output = self.run_installer(name)
            self.assertIn(f"installing {label}\n", output)
            self.assertNotIn("MSI failed", output)
            self.assertNotIn("CRITICAL", output)
            staged, = self.data.glob(f"msiwork/media/*/{packages[name]}")
            self.assertEqual(staged.read_text(), text)
        marketplace, cam = (self.data / "msiexec.txt").read_text().splitlines()
        self.assertIn("SWFOUND=1", marketplace)   # not in the package, so it has to be on the command line
        self.assertNotIn("SWFOUND=1", cam)

    def test_unreadable_or_empty_features_never_start_the_package(self):
        drawing_msi = self.media / "eDrawings/eDrawings.msi"
        drawing_msi.parent.mkdir()
        drawing_msi.touch()
        for state in ("missing", "empty"):
            with self.subTest(state=state):
                self.env["DRAWING_FEATURES"] = state
                output = self.run_installer("edrawings", status=1)
                self.assertIn("eDrawings: could not read the MSI feature list", output)
                self.assertNotIn("installing eDrawings", output)
                self.assertNotIn("installed. Next", output)

        output = self.run_installer()
        self.assertIn("eDrawings: could not read the MSI feature list", output)
        self.assertIn("installed. Next", output)
        self.assertFalse((self.logs / "msi-edrawings.log.summary").exists())

    def test_empty_log_path_stops_before_launching_msiexec(self):
        self.env["LOG_PATH_EMPTY"] = "1"
        output = self.run_installer("core", status=1)
        self.assertIn("could not convert the MSI log path for Wine", output)
        self.assertNotIn("installing SOLIDWORKS", output)
        self.assertEqual(list(self.logs.iterdir()), [])

    def test_failed_staging_preserves_previous_msi_for_repair(self):
        drawing_msi = self.media / "eDrawings/eDrawings.msi"
        drawing_msi.parent.mkdir()
        drawing_msi.write_text("previous complete MSI")
        self.run_installer("edrawings")
        staged, = self.data.glob("msiwork/media/*/eDrawings/eDrawings.msi")
        drawing_msi.write_text("updated MSI")

        for failure, message in (("MSI_COPY_FAIL", "could not copy the MSI"),
                                 ("MSI_PATH_EMPTY", "could not convert the MSI path")):
            with self.subTest(failure=failure):
                self.env[failure] = "1"
                output = self.run_installer("edrawings", status=1)
                del self.env[failure]
                self.assertEqual(staged.read_text(), "previous complete MSI")
                self.assertEqual(list(staged.parent.iterdir()), [staged])
                self.assertIn(message, output)
                self.assertNotIn("installing eDrawings", output)

        self.run_installer("edrawings")
        self.assertEqual(staged.read_text(), "updated MSI")


if __name__ == "__main__":
    unittest.main()
