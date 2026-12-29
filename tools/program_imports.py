"""The shared libraries a native program is linked to: what it needs before it
starts, which a program that is one file keeps to the system's base.

    python tools/program_imports.py <program>     print them, one a line

A library the program opens while it runs is not among them.
"""
from pathlib import Path
import platform
import struct
import subprocess
import sys

# What every machine of the platform has: the base system decision 0055 names.
BASE = {
    'Windows': ['kernel32.dll', 'user32.dll', 'gdi32.dll', 'shell32.dll', 'ole32.dll',
                'advapi32.dll'],
    'Darwin': ['libsystem.b.dylib'],
    # glibc before 2.34 kept these apart.
    'Linux': ['libc.so.6', 'libm.so.6', 'libpthread.so.0', 'libdl.so.2'],
}


def portable_executable_imports(path):
    """The import and the delay-import tables of a Windows program, read from the file."""
    data = Path(path).read_bytes()
    header, = struct.unpack_from('<I', data, 0x3C)
    if data[header:header + 4] != b'PE\0\0':
        raise ValueError(f'{path} is not a Windows program')
    count, = struct.unpack_from('<H', data, header + 6)
    optional_size, = struct.unpack_from('<H', data, header + 20)
    optional = header + 24
    if struct.unpack_from('<H', data, optional)[0] != 0x20B:
        raise ValueError(f'{path} is not a 64-bit program')
    sections = [struct.unpack_from('<IIII', data, optional + optional_size + index * 40 + 8)
                for index in range(count)]

    def offset(address):
        for size, start, raw_size, raw in sections:
            if start <= address < start + max(size, raw_size):
                return raw + address - start
        raise ValueError(f'{path} names an address in no section')

    names = []
    # Each directory: its place in the optional header, the size of an entry,
    # and where in an entry the library's name is.
    for directory, stride, name_at in [(1, 20, 12), (13, 32, 4)]:
        address, size = struct.unpack_from('<II', data, optional + 112 + directory * 8)
        if address == 0 or size == 0:
            continue
        entry = offset(address)
        while any(data[entry:entry + stride]):
            name = offset(struct.unpack_from('<I', data, entry + name_at)[0])
            names.append(data[name:data.index(b'\0', name)].decode('ascii'))
            entry += stride
    return names


def imports(path, system=None):
    """The names of the libraries `path` is linked to, in its order."""
    system = system or platform.system()
    if system == 'Windows':
        return portable_executable_imports(path)
    if system == 'Darwin':
        output = subprocess.run(['otool', '-L', path], check=True, capture_output=True,
                                text=True).stdout
        return [Path(line.split(' (')[0].strip()).name for line in output.splitlines()[1:]]
    output = subprocess.run(['readelf', '-d', '--wide', path], check=True, capture_output=True,
                            text=True, env={'LC_ALL': 'C', 'PATH': '/usr/bin:/bin'}).stdout
    return [line.split('[')[1].split(']')[0] for line in output.splitlines() if '(NEEDED)' in line]


def beyond_base(path, system=None):
    """Those of its imports a machine might not have."""
    system = system or platform.system()
    return [name for name in imports(path, system)
            if name.lower() not in BASE[system] and not name.startswith('ld-linux')]


if __name__ == '__main__':
    print('\n'.join(imports(sys.argv[1])))
