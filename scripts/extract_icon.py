#!/usr/bin/env python3
"""Write a Windows program's icon as PNG files into an icon theme directory.

    extract_icon.py PROGRAM.exe NAME [THEME_DIR]     (default: ~/.local/share/icons/hicolor)

This is the icon that Windows Explorer shows: the first icon group in the file. It writes
THEME_DIR/<size>x<size>/apps/NAME.png for every size that has full colour and transparency.
"""

import os
from pathlib import Path
import struct
import sys
import zlib

RT_ICON, RT_GROUP_ICON = 3, 14
PNG = b"\x89PNG\r\n\x1a\n"


def resources(data):
    """{type: {id: bytes}} for the numbered resources of a PE file, in the order of the file."""
    pe, = struct.unpack_from("<I", data, 0x3C)
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a Windows program")
    count, = struct.unpack_from("<H", data, pe + 6)
    optional, = struct.unpack_from("<H", data, pe + 20)
    magic, = struct.unpack_from("<H", data, pe + 24)
    table = pe + 24 + (112 if magic == 0x20B else 96)
    sections = [struct.unpack_from("<4I", data, pe + 24 + optional + 40 * i + 8) for i in range(count)]

    def offset(rva):
        for _, start, size, raw in sections:
            if start <= rva < start + size:
                return raw + rva - start
        raise ValueError("resource outside the file")

    root = offset(struct.unpack_from("<I", data, table + 16)[0])

    def entries(directory):
        named, numbered = struct.unpack_from("<HH", data, directory + 12)
        for i in range(named + numbered):
            name, child = struct.unpack_from("<II", data, directory + 16 + 8 * i)
            yield name, root + (child & 0x7FFFFFFF)

    found = {}
    for kind, names in entries(root):
        for name, languages in entries(names) if kind in (RT_ICON, RT_GROUP_ICON) else ():
            rva, size = struct.unpack_from("<II", data, next(entries(languages))[1])
            start = offset(rva)
            found.setdefault(kind, {})[name] = data[start:start + size]
    return found


def png(image):
    """A PNG file from one image of an icon, or None if it has no alpha channel."""
    if image.startswith(PNG):
        return image
    header, width, height, _, bits, compression = struct.unpack_from("<IiiHHI", image)
    height //= 2    # the second half is the 1-bit mask, which the alpha channel replaces
    if bits != 32 or compression:
        return None
    rows = []
    for y in reversed(range(height)):
        row = bytearray(image[header + y * width * 4:header + (y + 1) * width * 4])
        row[0::4], row[2::4] = row[2::4], row[0::4]
        rows.append(b"\0" + row)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    return (PNG + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def main_icon(data):
    """{size: PNG file} for the program's icon."""
    found = resources(data)
    group = next(iter(found[RT_GROUP_ICON].values()))
    images = {}
    for i in range(struct.unpack_from("<H", group, 4)[0]):
        size, _, _, _, _, bits, _, name = struct.unpack_from("<BBBBHHIH", group, 6 + 14 * i)
        image = png(found[RT_ICON][name]) if bits == 32 else None
        if image:
            images[size or 256] = image
    return images


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share"
    theme = Path(sys.argv[3] if len(sys.argv) == 4 else Path(data_home) / "icons/hicolor")
    images = main_icon(Path(sys.argv[1]).read_bytes())
    if not images:
        sys.exit(f"no icon with transparency in {sys.argv[1]}")
    for size, image in images.items():
        target = theme / f"{size}x{size}/apps/{sys.argv[2]}.png"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(image)


if __name__ == "__main__":
    main()
