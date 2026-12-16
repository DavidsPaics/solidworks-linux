"""Verify that the Wine build script reuses a Makefile only for its configured paths."""

import hashlib
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest


REPO = Path(__file__).resolve().parents[1]


class WineBuildTests(unittest.TestCase):
    def test_changed_install_and_source_paths_reconfigure_and_retry_is_safe(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        tools = root / "tools"
        tools.mkdir()
        build = root / "build"
        source = root / "wine-src"
        (source / "loader").mkdir(parents=True)
        (source / "loader/wine.inf.in").touch()
        trace = root / "configure-trace"
        env = os.environ | {
            "PATH": f"{tools}:/usr/bin:/bin", "SWL_DATA": "data", "SWL_LOGS": "logs",
            "SWL_WINE_BUILD": "build", "SWL_WINE_SRC": "wine-src",
            "SWL_WINE_DIR": "install-original", "SWL_WINE_TAG": "fixture",
            "WINEPREFIX": "prefix", "SWL_GPU": "all", "TRACE": str(trace),
        }

        def script(path, body):
            path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body)
            path.chmod(0o755)

        script(source / "configure", r'''
prefix=${1#--prefix=}
printf 'srcdir = %s\nprefix = %s\nx86_64_CC = %s\n' "${0%/*}" "$prefix" "${x86_64_CC:-gcc}" > Makefile
printf '%s\n' "$prefix" >> "$TRACE"
[[ "${FIXTURE_CONFIGURE_FAIL:-0}" == 0 ]]
''')
        script(tools / "make", r'''
if [[ "$1" == install ]]; then
    prefix=$(sed -n 's/^prefix = //p' Makefile)
    mkdir -p "$prefix/bin" "$prefix/share/wine"
    touch "$prefix/share/wine/wine.inf"
    printf '#!/bin/sh\n[ "${FIXTURE_WINE_FAIL:-0}" = 0 ] || exit 1\necho fixture-wine\n' > "$prefix/bin/wine"
    chmod +x "$prefix/bin/wine"
fi
''')
        for args in (["init", "-q"], ["add", "."],
                     ["-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                      "commit", "-qm", "Synthetic Wine source"], ["tag", "fixture"]):
            subprocess.run(["git", *args], cwd=source, check=True, capture_output=True)
        patches = sorted((REPO / "wine/patches").glob("*.patch"))
        patch_hash = hashlib.sha256(b"".join(p.read_bytes() for p in patches)).hexdigest()
        (source / ".swl-patches").write_text(patch_hash + "\n")

        def run(expected=0, **overrides):
            result = subprocess.run([REPO / "scripts/02-build-wine.sh"], cwd=root,
                                    env=env | overrides, capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, expected, result.stderr)
            return result.stderr

        run()
        original = root / "install-original"
        self.assertEqual(trace.read_text().splitlines(), [str(original)])
        self.assertTrue((original / ".swl-build").is_file())
        run(SWL_WINE_DIR=str(original) + "/")
        self.assertEqual(trace.read_text().splitlines(), [str(original)])

        relocated = root / "different-install"
        self.assertIn("configure failed", run(1, SWL_WINE_DIR=relocated.name,
                                               FIXTURE_CONFIGURE_FAIL="1"))
        self.assertFalse((build / "Makefile").exists())
        self.assertFalse(relocated.exists())
        run(SWL_WINE_DIR=relocated.name)
        self.assertTrue((relocated / ".swl-build").is_file())
        self.assertTrue((original / ".swl-build").is_file())

        moved_source = root / "moved-source"
        source.rename(moved_source)
        run(SWL_WINE_DIR=relocated.name, SWL_WINE_SRC=moved_source.name)
        self.assertIn(f"srcdir = {moved_source}\n", (build / "Makefile").read_text())
        self.assertEqual(trace.read_text().splitlines(), [str(original)] + [str(relocated)] * 3)

        self.assertIn("cannot run the installed Wine",
                      run(1, SWL_WINE_DIR=relocated.name, SWL_WINE_SRC=moved_source.name,
                          FIXTURE_WINE_FAIL="1"))
        self.assertFalse((relocated / ".swl-build").exists())


if __name__ == "__main__":
    unittest.main()
