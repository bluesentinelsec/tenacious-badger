"""Check badger-icon: the file each name asks for, and how it refuses.

    python icon_test.py <badger-icon executable> <a square picture>

What is in the files is checked by tests/media/icon_test.c.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

TOOL, PICTURE = (str(Path(argument).resolve()) for argument in sys.argv[1:3])


def icon(*arguments):
    result = subprocess.run([TOOL, *map(str, arguments)], capture_output=True, text=True,
                            timeout=60)
    return result.returncode, result.stderr


with tempfile.TemporaryDirectory(prefix='badger icon ') as temporary:
    folder = Path(temporary)
    for name, magic in [('program.ico', b'\0\0\1\0'), ('program.icns', b'icns'),
                        ('program.png', b'\x89PNG')]:
        # An older icon is replaced whole.
        (folder / name).write_bytes(b'x' * 1_000_000)
        assert icon(PICTURE, folder / name) == (0, ''), name
        written = (folder / name).read_bytes()
        assert written.startswith(magic) and len(written) < 1_000_000, name
    (folder / 'text.png').write_text('not a picture')
    # Its header is all that is read of a picture that is not square: 2 by 1, 24 bits.
    (folder / 'wide.bmp').write_bytes(
        b'BM' + (62).to_bytes(4, 'little') + bytes(4) + (54).to_bytes(4, 'little')
        + (40).to_bytes(4, 'little') + (2).to_bytes(4, 'little') + (1).to_bytes(4, 'little')
        + (1).to_bytes(2, 'little') + (24).to_bytes(2, 'little') + bytes(24) + bytes(8))
    for arguments, status, said in [
            ([PICTURE, folder / 'icon.gif'], 2, 'an icon is an .ico, an .icns or a .png'),
            ([folder / 'none.png', folder / 'a.ico'], 1, 'none.png'),
            ([folder / 'text.png', folder / 'a.ico'], 1, 'text.png'),
            ([folder / 'wide.bmp', folder / 'a.ico'], 1, 'as wide as it is tall'),
            ([PICTURE, folder / 'none' / 'a.ico'], 1, 'a.ico'),
            ([PICTURE], 2, 'ICON')]:
        code, error = icon(*arguments)
        assert code == status and said in error, (arguments, code, error)
print('badger-icon wrote each format and refused what is no icon')
