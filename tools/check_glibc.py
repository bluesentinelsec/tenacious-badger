"""Check that Linux programs start on every glibc the engine supports.

A program is bound to versions of the C library's functions, and starts only where glibc has
them all. This reads which, from the file itself, and fails on one later than glibc 2.34
(docs/platforms.md), naming the functions that ask for it. A math function among them goes in
src/platform/linux/math_versions.c; another is replaced by one that older systems have.

    python3 tools/check_glibc.py build/release/bin/badger build/release/lib/libbadger.so
"""
import argparse
from pathlib import Path
import struct
import sys

NEWEST = (2, 34)

SECTION_DYNAMIC_SYMBOLS = 11
SECTION_VERSIONS_NEEDED = 0x6FFFFFFE
SECTION_SYMBOL_VERSIONS = 0x6FFFFFFF


def version_of(name):
    """(2, 34) of GLIBC_2.34, and None of a name that is no version of glibc."""
    prefix, _, number = name.partition('_')
    parts = number.split('.')
    if prefix != 'GLIBC' or not all(part.isdigit() for part in parts):
        return None
    return tuple(int(part) for part in parts)


def needed(data):
    """The functions a 64-bit little-endian ELF file takes, by the version's name."""
    if data[:6] != b'\x7fELF\x02\x01':
        raise ValueError('not a 64-bit Linux program')
    table, = struct.unpack_from('<Q', data, 40)
    count, = struct.unpack_from('<H', data, 60)
    sections = [struct.unpack_from('<IIQQQQIIQQ', data, table + 64 * index) for index in range(count)]
    found = {section[1]: section for section in sections}
    if SECTION_VERSIONS_NEEDED not in found:
        return {}

    def text(section, offset):
        start = sections[section][4] + offset
        return data[start:data.index(0, start)].decode()

    names = {}
    section = found[SECTION_VERSIONS_NEEDED]
    at = section[4]
    for _ in range(section[7]):
        _, entries, _, first, following = struct.unpack_from('<HHIII', data, at)
        entry = at + first
        for _ in range(entries):
            _, _, index, name, after = struct.unpack_from('<IHHII', data, entry)
            names[index & 0x7FFF] = text(section[6], name)
            entry += after
        at += following
    functions = {name: [] for name in names.values()}
    symbols = found[SECTION_DYNAMIC_SYMBOLS]
    for index in range(symbols[5] // 24):
        name, _, _, defined = struct.unpack_from('<IBBH', data, symbols[4] + 24 * index)
        version, = struct.unpack_from('<H', data, found[SECTION_SYMBOL_VERSIONS][4] + 2 * index)
        if defined == 0 and version & 0x7FFF in names:
            functions[names[version & 0x7FFF]].append(text(symbols[6], name))
    return functions


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('programs', type=Path, nargs='+')
    good = True
    for program in parser.parse_args().programs:
        versions = {name: functions for name, functions in needed(program.read_bytes()).items()
                    if version_of(name)}
        newest = max(map(version_of, versions), default=(0,))
        print(f'{program}: glibc {".".join(map(str, newest))}')
        for name, functions in sorted(versions.items()):
            if version_of(name) > NEWEST:
                print(f'  {name}: {", ".join(sorted(functions))}', file=sys.stderr)
                good = False
    return 0 if good else 1


if __name__ == '__main__':
    sys.exit(main())
