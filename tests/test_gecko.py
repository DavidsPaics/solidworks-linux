"""Installing Wine Gecko, with stand-ins for curl and Wine."""

import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[1]
ARCHES = {"x86": "syswow64", "x86_64": "system32"}


class GeckoTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.cache = self.root / "cache/wine"
        self.prefix = self.root / "prefix"
        tools = self.root / "tools"
        tools.mkdir()
        gecko = "gecko/2.47.4/wine_gecko"
        for name, body in {
            "curl": 'for last; do :; done\necho "curl ${last##*/}" >> "$TRACE"\n[ -z "$OFFLINE" ] || exit 6\n'
                    'while [ "$1" != -o ]; do shift; done\nprintf %s "${CONTENT:-${last##*/}}" > "$2"\n',
            "winepath": 'printf "%s\\n" "$2"\n',
            "wine": 'echo "$1 $2 ${3##*/} $4" >> "$TRACE"\n'
                    'case "$3" in *x86_64.msi) d=system32;; *) d=syswow64;; esac\n'
                    f'mkdir -p "$WINEPREFIX/drive_c/windows/$d/{gecko}"\n'
                    f'echo dll > "$WINEPREFIX/drive_c/windows/$d/{gecko}/xul.dll"\n',
        }.items():
            (tools / name).write_text("#!/bin/sh\n" + body)
            (tools / name).chmod(0o755)
        self.trace = self.root / "trace"
        self.env = os.environ | {"PATH": f"{tools}:/usr/bin:/bin", "WINEPREFIX": str(self.prefix), "OFFLINE": "",
                                 "XDG_CACHE_HOME": str(self.root / "cache"), "TRACE": str(self.trace)}

    def install(self, **env):
        """Run swl_install_gecko; the stand-in's download contains its own file name, and the checksum fits that."""
        self.trace.write_text("")
        sums = "".join(f"SWL_GECKO_SHA256_{arch}={hashlib.sha256(self.name(arch).encode()).hexdigest()}\n"
                       for arch in ARCHES)
        result = subprocess.run(["bash", "-euo", "pipefail", "-c", f"source lib/common.sh\n{sums}swl_install_gecko"],
                                cwd=REPO, env=self.env | env, text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        return self.trace.read_text().splitlines(), result.stderr

    @staticmethod
    def name(arch):
        return f"wine-gecko-2.47.4-{arch}.msi"

    def test_both_architectures_are_downloaded_once_and_installed(self):
        calls, _ = self.install()
        self.assertEqual(calls, [call for arch in ARCHES for call in
                                 (f"curl {self.name(arch)}", f"msiexec /i {self.name(arch)} /qn")])
        self.assertEqual({path.name for path in self.cache.iterdir()}, {self.name(arch) for arch in ARCHES})
        self.assertEqual(self.install()[0], [])     # nothing to do in this prefix
        (self.prefix / "drive_c/windows/syswow64/gecko/2.47.4/wine_gecko/xul.dll").unlink()
        self.assertEqual(self.install(OFFLINE="1")[0], [f"msiexec /i {self.name(arch)} /qn" for arch in ARCHES])

    def test_wrong_file_is_never_installed(self):
        self.cache.mkdir(parents=True)
        (self.cache / self.name("x86")).write_text("damaged")
        for env in ({"CONTENT": "something else"}, {"OFFLINE": "1"}):
            calls, errors = self.install(**env)
            self.assertEqual(calls, [f"curl {self.name('x86')}"])
            self.assertIn("could not download Wine Gecko", errors)
            self.assertEqual([path.name for path in self.cache.iterdir()], [self.name("x86")])


if __name__ == "__main__":
    unittest.main()
