"""Check badger-pack: what it packs, what it writes for a program to be built
with, that the same files make the same bytes, and how it refuses.

    python pack_test.py <badger-pack executable>

That a program reads what it carries is examples/carried_files' test, which
every platform's compiler builds; the object file for Microsoft's compiler is
read here by its format's rules, so that every platform checks it.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

PACK = str(Path(sys.argv[1]).resolve())


def pack(folder, *arguments):
    return subprocess.run([PACK, *map(str, arguments)], cwd=folder, capture_output=True,
                          text=True, timeout=30)


def packed(folder, *arguments):
    result = pack(folder, *arguments)
    assert result.returncode == 0, result
    return result.stdout


def coff(path):
    """The machine, the section's bytes and its alignment, and the external symbol."""
    data = path.read_bytes()
    machine, sections, _, symbols_at, symbols, optional, _ = struct.unpack_from('<HHIIIHH', data)
    assert (sections, symbols, optional) == (1, 1, 0)
    name = data[20:28].rstrip(b'\0')
    size, at = struct.unpack_from('<II', data, 20 + 16)
    flags, = struct.unpack_from('<I', data, 20 + 36)
    assert name == b'.rdata'
    # Initialized data, readable and not writable, on a boundary of 16 bytes.
    assert flags == 0x40000000 | 0x00500000 | 0x00000040, hex(flags)
    zeros, offset, value, section, _, storage, auxiliary = struct.unpack_from(
        '<IIIhHBB', data, symbols_at)
    assert (zeros, value, section, storage, auxiliary) == (0, 0, 1, 2, 0)
    strings = symbols_at + 18
    length, = struct.unpack_from('<I', data, strings)
    assert strings + length == len(data)
    symbol = data[strings + offset:].split(b'\0')[0].decode()
    return machine, data[at:at + size], symbol


with tempfile.TemporaryDirectory(prefix='tb pack ') as temporary:
    root = Path(temporary).resolve()
    (root / 'assets/deep').mkdir(parents=True)
    (root / 'assets/a.txt').write_text('a' * 4000)
    (root / 'assets/deep/b.png').write_bytes(b'\x89PNG' * 100)
    (root / 'one.txt').write_text('one')

    out = packed(root, '--output', root / 'all.bpk', '--source', root / 'all.c', '--object',
                 root / 'all.obj', '--machine', 'x64', '--symbol', 'all_files',
                 f'={root / "assets"}', f'named/one.txt={root / "one.txt"}')
    assert 'Packed 3 files' in out, out
    package = (root / 'all.bpk').read_bytes()
    for name in [b'a.txt', b'deep/b.png', b'named/one.txt']:
        assert name in package, name
    # Text is compressed; what is compressed already is kept as it is.
    assert b'a' * 4000 not in package
    assert b'\x89PNG' * 100 in package

    machine, bytes_, symbol = coff(root / 'all.obj')
    assert (machine, symbol) == (0x8664, 'all_files_bytes')
    assert bytes_ == package
    # The object holds the bytes, so the source takes them from no file.
    source = (root / 'all.c').read_text()
    assert f'.size = {len(package)}' in source and '.incbin' not in source, source

    # The same files, named in another order, make the same package.
    packed(root, '--output', root / 'again.bpk', '--source', root / 'again.c', '--symbol',
           'all_files', f'named/one.txt={root / "one.txt"}', f'={root / "assets"}')
    assert (root / 'again.bpk').read_bytes() == package
    assert '.incbin' in (root / 'again.c').read_text()

    packed(root, '--output', root / 'arm.bpk', '--object', root / 'arm.obj', '--machine', 'arm64',
           '--symbol', 'files', f'one={root / "one.txt"}')
    assert coff(root / 'arm.obj')[0] == 0xAA64

    # Obfuscated, beside the program, and read live: what each has the program told.
    (root / 'package.key').write_text('0123456789abcdef' * 4 + '\n')
    packed(root, '--output', root / 'hidden.bpk', '--source', root / 'hidden.c', '--symbol', 'files',
           '--key-file', root / 'package.key', '--key-function', 'files_key', '--beside', 'My "own".bpk',
           '--live', 'art="C:\\art"', f'one={root / "one.txt"}')
    hidden, source = (root / 'hidden.bpk').read_bytes(), (root / 'hidden.c').read_text()
    assert b'one' not in hidden, hidden
    for said in ['void files_key(uint8_t key[32]);', '.key_function = files_key',
                 '.file = "My \\"own\\".bpk"', '{"art", "\\"C:\\\\art\\""}',
                 '.directory_count = 1']:
        assert said in source, (said, source)
    assert '_bytes' not in source and '.incbin' not in source, source

    # Refusals, each saying which argument and why, and writing no package.
    for arguments, said, status in [
            ([f'x={root / "missing"}'], 'missing', 1),
            ([str(root / 'one.txt')], 'NAME=PATH', 1),
            ([f'one={root / "one.txt"}', f'one={root / "assets/a.txt"}'], 'one', 1),
            ([f'../out={root / "one.txt"}'], '../out', 1),
            (['--source', root / 'bad.c', f'one={root / "one.txt"}'], '--symbol', 2),
            (['--key-file', root / 'one.txt', f'one={root / "one.txt"}'], '64 hexadecimal', 1),
            (['--source', root / 'bad.c', '--symbol', 'x', '--key-file', root / 'package.key'],
             '--key-function', 2),
            (['--live', 'art'], 'NAME=PATH', 2),
            (['--object', root / 'bad.obj', '--symbol', 'x', '--beside', 'x.bpk'], '--beside', 2)]:
        result = pack(root, '--output', root / 'bad.bpk', *arguments)
        assert result.returncode == status and said in result.stderr, result
        assert not (root / 'bad.bpk').exists(), arguments
    (root / 'empty').mkdir()
    result = pack(root, '--output', root / 'bad.bpk', f'={root / "empty"}')
    assert result.returncode == 1 and 'nothing to pack' in result.stderr, result
    # With nothing named, the package is empty: a program that has no files yet.
    assert 'Packed 0 files' in packed(root, '--output', root / 'none.bpk', '--source',
                                      root / 'none.c', '--symbol', 'no_files')
    assert (root / 'none.bpk').read_bytes()
    result = pack(root, '--output', root / 'no/such/place.bpk', f'one={root / "one.txt"}')
    assert result.returncode == 1 and 'place.bpk' in result.stderr, result
