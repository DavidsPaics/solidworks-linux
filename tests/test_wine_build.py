"""Exercise Wine's incremental build setup and patch updates."""

import hashlib
import os
from pathlib import Path
import shutil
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
    prefix=${2#DESTDIR=}$(sed -n 's/^prefix = //p' Makefile)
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

        z_drive = root / "z:"
        z_drive.symlink_to("/", target_is_directory=True)
        for key in ("SWL_WINE_SRC", "SWL_WINE_BUILD", "SWL_WINE_DIR"):
            self.assertIn("below the filesystem root", run(1, **{key: str(z_drive)}))
        self.assertFalse(trace.exists())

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

        installed = (relocated / ".swl-build").read_text()
        self.assertIn("cannot run the new Wine",
                      run(1, SWL_WINE_DIR=relocated.name, SWL_WINE_SRC=moved_source.name,
                          FIXTURE_WINE_FAIL="1"))
        self.assertEqual((relocated / ".swl-build").read_text(), installed)
        self.assertEqual([p.name for p in root.glob("*install*")
                          if p.suffix in (".new", ".old", ".previous")], [])

    def test_patch_updates_preserve_unchanged_timestamps_and_retry_cleanly(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        checkout = root / "project"
        patches = checkout / "wine/patches"
        for directory in (patches, checkout / "scripts", checkout / "lib"):
            directory.mkdir(parents=True)
        shutil.copy2(REPO / "scripts/02-build-wine.sh", checkout / "scripts")
        shutil.copy2(REPO / "lib/common.sh", checkout / "lib")
        source = root / "wine-src"
        (source / "loader").mkdir(parents=True)
        (source / "loader/wine.inf.in").touch()
        configure = source / "configure"
        configure.write_text(r"""#!/usr/bin/env bash
set -euo pipefail
prefix=${1#--prefix=}
printf 'srcdir = %s\nprefix = %s\nx86_64_CC = %s\n' "${0%/*}" "$prefix" "${x86_64_CC:-gcc}" > Makefile
""")
        configure.chmod(0o755)
        stable = source / "stable.h"
        changed = source / "changing name.c"
        first_added = source / "first added.c"
        second_added = source / "next added.c"
        stable.write_text("original stable\n")
        changed.write_text("original change\n")

        def git(*args):
            return subprocess.run(["git", *args], cwd=source, check=True, capture_output=True).stdout

        git("init", "-q")
        git("add", ".")
        git("-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-qm", "Synthetic Wine")
        git("tag", "fixture")

        def make_patch(version, addition):
            stable.write_text("stable patched header\n")
            changed.write_text(f"patched source version {version}\n")
            addition.write_text(f"new file for version {version}\n")
            git("add", "-N", "--", addition.name)
            delta = git("diff", "--binary", "HEAD", "--", stable.name, changed.name, addition.name)
            git("reset", "--hard", "HEAD")
            addition.unlink(missing_ok=True)
            return delta

        first_patch = make_patch(1, first_added)
        second_patch = make_patch(2, second_added)
        tools = root / "tools"
        tools.mkdir()
        make = tools / "make"
        make.write_text(r"""#!/usr/bin/env bash
set -euo pipefail
[[ "${1:-}" == install ]] || exit 0
prefix=${2#DESTDIR=}$(sed -n 's/^prefix = //p' Makefile)
mkdir -p "$prefix/bin" "$prefix/share/wine"
touch "$prefix/share/wine/wine.inf"
printf '#!/bin/sh\necho fixture-wine\n' > "$prefix/bin/wine"
chmod +x "$prefix/bin/wine"
""")
        make.chmod(0o755)
        env = os.environ | {
            "PATH": f"{tools}:/usr/bin:/bin", "SWL_DATA": str(root / "data"),
            "SWL_LOGS": str(root / "logs"), "SWL_WINE_BUILD": str(root / "build"),
            "SWL_WINE_SRC": str(source), "SWL_WINE_DIR": str(root / "install"),
            "SWL_WINE_TAG": "fixture", "WINEPREFIX": str(root / "prefix"), "SWL_GPU": "all",
        }

        def run(success=True):
            result = subprocess.run([checkout / "scripts/02-build-wine.sh"], cwd=root,
                                    env=env, capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode == 0, success, result.stderr)
            return result.stderr

        patch = patches / "0001-fixture.patch"
        patch.write_bytes(first_patch)
        run()
        stamp = source / ".swl-patches"
        first_stamp = stamp.read_bytes()
        os.utime(stable, ns=(1_600_000_000_000_000_000,) * 2)
        unchanged_time = stable.stat().st_mtime_ns
        self.assertEqual(first_added.read_text(), "new file for version 1\n")

        patch.write_bytes(second_patch)
        broken = patches / "0002-invalid.patch"
        broken.write_text("This patch cannot be applied.\n")
        run(False)
        broken.unlink()
        self.assertEqual(stamp.read_bytes(), first_stamp)
        self.assertEqual(changed.read_text(), "patched source version 1\n")
        self.assertEqual(first_added.read_text(), "new file for version 1\n")

        second_added.write_text("untracked local data\n")
        self.assertIn(second_added.name, run(False))
        self.assertEqual(second_added.read_text(), "untracked local data\n")
        self.assertEqual(stamp.read_bytes(), first_stamp)
        second_added.unlink()

        run()
        self.assertEqual(stable.stat().st_mtime_ns, unchanged_time)
        self.assertEqual(changed.read_text(), "patched source version 2\n")
        self.assertFalse(first_added.exists())
        self.assertEqual(second_added.read_text(), "new file for version 2\n")

        objects = root / "build/libs/fixture"
        objects.mkdir(parents=True)
        incomplete = objects / "interrupted.o"
        complete = objects / "complete.o"
        incomplete.touch()
        complete.write_bytes(b"fixture object data")
        object_time = complete.stat().st_mtime_ns
        run()
        self.assertFalse(incomplete.exists())
        self.assertEqual(complete.stat().st_mtime_ns, object_time)

        # The build before the last patch change is kept for a rollback.
        current = (root / "install/.swl-build").read_text()
        previous = (root / "install.previous/.swl-build").read_text()
        self.assertNotEqual(current, previous)
        self.assertIn(first_stamp.decode().strip(), previous)

        # A newer Wine version replaces the source in the same clone; unchanged files keep their time.
        upstream = root / "upstream"
        subprocess.run(["git", "clone", "-q", source, upstream], check=True, capture_output=True)
        git("remote", "add", "origin", str(upstream))
        (upstream / "new in version 2.c").write_text("upstream addition\n")
        (upstream / "gone.c").unlink(missing_ok=True)
        for args in (["add", "."], ["-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                                    "commit", "-qm", "Next Wine"], ["tag", "fixture-2"]):
            subprocess.run(["git", *args], cwd=upstream, check=True, capture_output=True)
        env["SWL_WINE_TAG"] = "fixture-2"
        self.assertIn("fixture -> fixture-2", run())
        self.assertEqual((source / "new in version 2.c").read_text(), "upstream addition\n")
        self.assertEqual(changed.read_text(), "patched source version 2\n")
        self.assertEqual(second_added.read_text(), "new file for version 2\n")
        self.assertEqual(stable.stat().st_mtime_ns, unchanged_time)
        self.assertEqual(complete.stat().st_mtime_ns, object_time)
        self.assertEqual(git("describe", "--tags", "--exact-match").decode().strip(), "fixture-2")
        self.assertTrue((root / "install/.swl-build").read_text().startswith("fixture-2\n"))
        self.assertNotIn("->", run())

        # And back: files that only the newer version has disappear again.
        env["SWL_WINE_TAG"] = "fixture"
        run()
        self.assertFalse((source / "new in version 2.c").exists())
        self.assertEqual(changed.read_text(), "patched source version 2\n")


if __name__ == "__main__":
    unittest.main()
