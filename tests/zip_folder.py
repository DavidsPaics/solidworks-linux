"""Make the archives for zip_folder.vbs, or check what it unpacked.

Usage: zip_folder.py make FOLDER | zip_folder.py check FOLDER OUTPUT
"""
from pathlib import Path
import os
import sys
import time
import zipfile

OUTPUT = r'''not an archive: Nothing
missing file: Nothing
items: 4
folder folder True \test.zip\folder
implied folder True \test.zip\implied
latin.txt folder False \test.zip\latin.txt
readme.txt folder False \test.zip\readme.txt
missing item: Nothing
'''


def make(base):
    with zipfile.ZipFile(base / 'test.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
        archive.writestr('readme.txt', 'hello\r\n' * 1000)
        archive.writestr('folder/', '')
        archive.writestr('folder/sub/deep.bin', os.urandom(300000))
        archive.writestr('folder/stored.bin', os.urandom(70000), zipfile.ZIP_STORED)
        archive.writestr('folder/empty.txt', '')
        archive.writestr('folder/garumzīme.txt', 'name in UTF-8')
        archive.writestr('implied/only.txt', 'the folder has no entry of its own')
        archive.writestr('latin.txt', 'text')
    with zipfile.ZipFile(base / 'bad.zip', 'w') as archive:
        archive.writestr('../outside.txt', 'must not be written')
        archive.writestr('inside.txt', 'harmless')
    (base / 'plain.txt').write_text('plain')
    (base / 'notazip.zip').write_text('this is not an archive' * 10)


def files(folder):
    return {str(path.relative_to(folder)): path.read_bytes() for path in folder.rglob('*') if path.is_file()}


def check(base, output):
    shown = output.read_text(encoding='utf-8').splitlines()
    assert sorted(shown) == sorted(OUTPUT.splitlines()), shown
    with zipfile.ZipFile(base / 'test.zip') as archive:
        expected = {name: archive.read(name) for name in archive.namelist() if not name.endswith('/')}
        assert files(base / 'all') == expected
        for info in archive.infolist():
            if not info.is_dir():
                saved = time.localtime((base / 'all' / info.filename).stat().st_mtime)
                assert abs(time.mktime(saved) - time.mktime(info.date_time + (0, 0, -1))) <= 2, info
    assert files(base / 'folder') == {name: data for name, data in expected.items() if name.startswith('folder/')}
    assert files(base / 'path') == files(base / 'item') == {'plain.txt': b'plain'}
    assert not (base / 'outside.txt').exists() and 'outside.txt' not in files(base / 'bad')
    print('ok: ZIP archives')


base = Path(sys.argv[2])
if sys.argv[1] == 'make':
    make(base)
else:
    check(base, Path(sys.argv[3]))
