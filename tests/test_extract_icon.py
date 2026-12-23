"""Extract icons from a small Windows program made here, without Wine."""

from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib


REPO = Path(__file__).resolve().parents[1]


def resource_directory(entries, base):
    """A resource directory at offset base, followed by what it contains. entries: {id: bytes or dict}"""
    body = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, len(entries))
    position = base + 16 + 8 * len(entries)
    children = b""
    for number, child in entries.items():
        directory = isinstance(child, dict)
        data = (resource_directory(child, position) if directory else
                struct.pack("<IIII", 0x1000 + position + 16, len(child), 0, 0) + child)
        data += bytes(-len(data) % 8)
        body += struct.pack("<II", number, position | (0x80000000 if directory else 0))
        children += data
        position += len(data)
    return body + children


def program(resources):
    section = resource_directory(resources, 0)
    optional = struct.pack("<H", 0x20B) + bytes(110) + struct.pack("<4I", 0, 0, 0, 0)
    optional += struct.pack("<II", 0x1000, len(section)) + bytes(240 - len(optional) - 8)
    headers = b"MZ" + bytes(58) + struct.pack("<I", 64)
    headers += b"PE\0\0" + struct.pack("<HHIIIHH", 0x8664, 1, 0, 0, 0, 240, 0) + optional
    headers += b".rsrc\0\0\0" + struct.pack("<IIII", len(section), 0x1000, len(section), 0x400) + bytes(16)
    return headers + bytes(0x400 - len(headers)) + section


def bitmap(pixels, bits=32):
    """An icon image from rows of (blue, green, red, alpha), top row first."""
    size = len(pixels)
    return (struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, bits, 0, 0, 0, 0, 0, 0) +
            b"".join(bytes(pixel) for row in reversed(pixels) for pixel in row) + bytes(4 * size))


def group(*images):
    return struct.pack("<HHH", 0, 1, len(images)) + b"".join(
        struct.pack("<BBBBHHIH", size, size, 0, 0, 1, bits, 0, number) for size, bits, number in images)


class ExtractIconTests(unittest.TestCase):
    def extract(self, data):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        exe = Path(tmp.name) / "program.exe"
        exe.write_bytes(data)
        theme = Path(tmp.name) / "theme"
        result = subprocess.run([sys.executable, REPO / "scripts/extract_icon.py", exe, "name", theme],
                                capture_output=True, text=True)
        return result, {str(path.relative_to(theme)): path.read_bytes() for path in theme.rglob("*.png")}

    def test_first_group_with_transparency_is_written(self):
        blue, red, green, clear = (255, 0, 0, 255), (0, 0, 255, 255), (0, 255, 0, 128), (0, 0, 0, 0)
        ready_made = b"\x89PNG\r\n\x1a\nready-made"
        result, icons = self.extract(program({
            3: {1: {1033: bitmap([[blue, red], [green, clear]])}, 2: {1033: ready_made},
                3: {1033: bitmap([[blue]], bits=8)}, 4: {1033: ready_made}},
            14: {11: {1033: group((2, 32, 1), (0, 32, 2), (1, 8, 3))}, 12: {1033: group((64, 32, 4))}},
        }))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(set(icons), {"2x2/apps/name.png", "256x256/apps/name.png"})
        self.assertEqual(icons["256x256/apps/name.png"], ready_made)
        image = icons["2x2/apps/name.png"]
        self.assertEqual(struct.unpack_from(">II", image, 16), (2, 2))
        length, = struct.unpack_from(">I", image, 33)
        self.assertEqual(image[37:41], b"IDAT")
        # red, green, blue, alpha; each row starts with the filter type
        self.assertEqual(zlib.decompress(image[41:41 + length]),
                         bytes([0, 0, 0, 255, 255, 255, 0, 0, 255, 0, 0, 255, 0, 128, 0, 0, 0, 0]))

    def test_unusable_files_fail_without_output(self):
        for data in (b"", b"not a program" * 20, program({14: {1: {1033: group((1, 8, 1))}},
                                                          3: {1: {1033: bitmap([[(0, 0, 0, 0)]], bits=8)}}})):
            result, icons = self.extract(data)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(icons, {})


if __name__ == "__main__":
    unittest.main()
