"""Use a real FIFO and a simulated uinput device."""

import errno
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import time
import unittest


POINTER = Path(__file__).with_name("vpointer.py")


class VirtualPointerTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        directory = Path(tmp.name)
        self.fifo = directory / "pointer"
        self.env = os.environ | {"PYTHONPATH": str(directory), "SWL_LOGICAL": "400x200", "SWL_XSCALE": "1.25"}
        (directory / "evdev.py").write_text("""
from types import SimpleNamespace

ecodes = SimpleNamespace(
    EV_KEY=1, EV_REL=2, EV_ABS=3, ABS_X=0, ABS_Y=1, REL_WHEEL=8,
    BTN_LEFT=272, BTN_RIGHT=273, BTN_MIDDLE=274, BUS_USB=3,
)

def AbsInfo(*args):
    return args

class UInput:
    def __init__(self, *args, **kwargs):
        print("started", flush=True)

    def write(self, *args):
        print(*args, flush=True)

    def syn(self):
        pass

    def close(self):
        print("closed", flush=True)
""")
        self.command = [sys.executable, "-B", str(POINTER), "serve", str(self.fifo)]

    def test_requires_positive_display_dimensions_and_scale(self):
        for size, scale in (("", "1"), ("-400x-200", "-1"), ("400x200", "nan")):
            with self.subTest(size=size, scale=scale):
                result = subprocess.run(
                    self.command, env=self.env | {"SWL_LOGICAL": size, "SWL_XSCALE": scale},
                    text=True, capture_output=True, timeout=5,
                )
                self.assertEqual(result.returncode, 2)
                self.assertIn("SWL_LOGICAL", result.stderr)
                self.assertFalse(self.fifo.exists())

    def test_rejects_regular_file_symlink_and_shared_fifo_without_touching_them(self):
        file = self.fifo.with_name("regular")
        file.write_text("quit\n")
        file.chmod(0o600)
        for kind in ("file", "symlink", "shared"):
            with self.subTest(kind=kind):
                if kind == "file":
                    os.link(file, self.fifo)
                elif kind == "symlink":
                    self.fifo.symlink_to(file)
                else:
                    os.mkfifo(self.fifo)
                    self.fifo.chmod(0o666)
                before = self.fifo.lstat()
                result = subprocess.run(self.command, env=self.env, text=True, capture_output=True, timeout=5)
                self.assertEqual(result.returncode, 1)
                self.assertIn("permissions 0600", result.stderr)
                self.assertEqual(result.stdout, "")
                self.assertEqual(self.fifo.lstat().st_mode, before.st_mode)
                self.assertEqual(file.stat().st_mode & 0o777, 0o600)
                self.fifo.unlink()

    def test_invalid_drag_sends_no_events_and_server_survives_writer_disconnect(self):
        with subprocess.Popen(
            self.command, env=self.env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ) as process:
            try:
                deadline = time.monotonic() + 3
                while True:
                    try:
                        writer = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                        break
                    except OSError as ex:
                        if ex.errno not in (errno.ENOENT, errno.ENXIO) or time.monotonic() >= deadline:
                            raise
                        time.sleep(0.01)
                with os.fdopen(writer, "w") as commands:
                    self.assertEqual(stat.S_IMODE(os.fstat(commands.fileno()).st_mode), 0o600)
                    commands.write("drag 10 10 nan 20\nclick 250 125 right\n")
                with os.fdopen(os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK), "w") as commands:
                    commands.write("quit\n")
                stdout, stderr = process.communicate(timeout=5)
            finally:
                if process.poll() is None:
                    process.kill()
        self.assertEqual(process.returncode, 0, stderr)
        self.assertIn("coordinates must be finite", stderr)
        self.assertEqual(stdout.splitlines(), [
            "started", "3 0 32768", "3 1 32768", "1 273 1", "1 273 0", "closed",
        ])

    def test_keys_use_a_second_device_and_unknown_text_sends_nothing(self):
        with subprocess.Popen(
            self.command, env=self.env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ) as process:
            try:
                deadline = time.monotonic() + 3
                while True:
                    try:
                        writer = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                        break
                    except OSError as ex:
                        if ex.errno not in (errno.ENOENT, errno.ENXIO) or time.monotonic() >= deadline:
                            raise
                        time.sleep(0.01)
                with os.fdopen(writer, "w") as commands:
                    commands.write("type 1é\nkey ctrl+a\ntype 2.5\nkey bogus\ntype Z:\\_\nquit\n")
                stdout, stderr = process.communicate(timeout=10)
            finally:
                if process.poll() is None:
                    process.kill()
        self.assertEqual(process.returncode, 0, stderr)
        self.assertIn("error: type", stderr)
        self.assertIn("error: key", stderr)
        self.assertEqual(stdout.splitlines(), [
            "started", "started",
            "1 29 1", "1 30 1", "1 30 0", "1 29 0",
            "1 3 1", "1 3 0", "1 52 1", "1 52 0", "1 6 1", "1 6 0",
            # Z (shift+z), : (shift+semicolon), backslash, _ (shift+minus)
            "1 42 1", "1 44 1", "1 44 0", "1 42 0", "1 42 1", "1 39 1", "1 39 0", "1 42 0",
            "1 43 1", "1 43 0", "1 42 1", "1 12 1", "1 12 0", "1 42 0",
            "closed", "closed",
        ])

    def test_glide_moves_in_small_steps_from_the_last_position(self):
        with subprocess.Popen(
            self.command, env=self.env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ) as process:
            try:
                deadline = time.monotonic() + 3
                while True:
                    try:
                        writer = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                        break
                    except OSError as ex:
                        if ex.errno not in (errno.ENOENT, errno.ENXIO) or time.monotonic() >= deadline:
                            raise
                        time.sleep(0.01)
                with os.fdopen(writer, "w") as commands:
                    # the first glide has no last position and jumps; the second takes 3 steps of 6.7 px
                    commands.write("glide 0 0\nglide 20 0\nglide nan 0\nmark a1\nquit\n")
                stdout, stderr = process.communicate(timeout=5)
            finally:
                if process.poll() is None:
                    process.kill()
        self.assertEqual(process.returncode, 0, stderr)
        self.assertIn("coordinates must be finite", stderr)
        self.assertEqual(stdout.splitlines(), [
            "started", "3 0 0", "3 1 0",
            "3 0 874", "3 1 0", "3 0 1748", "3 1 0", "3 0 2621", "3 1 0", "mark a1", "closed",
        ])

    def test_second_server_on_the_same_fifo_refuses_to_start(self):
        with subprocess.Popen(self.command, env=self.env, text=True, stdout=subprocess.PIPE) as process:
            try:
                self.assertEqual(process.stdout.readline(), "started\n")
                second = subprocess.run(self.command, env=self.env, text=True, capture_output=True, timeout=5)
                self.assertEqual(second.returncode, 1)
                self.assertIn("another server already reads", second.stderr)
                self.assertEqual(second.stdout, "")
            finally:
                process.kill()
