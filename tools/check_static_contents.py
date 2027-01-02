"""Check what a program linked with the static library holds.

    python tools/check_static_contents.py --program bin/hello --objects <directory> \\
        --archive lib/libbadger_static.a --without ruby --without windowing
    python tools/check_static_contents.py --program bin/hello.exe --map hello.map \\
        --library lib/badger_static.lib --dumpbin <path> --without ruby
    python tools/check_static_contents.py --self-test

A program carries what it calls (AGENTS.md, principle 12): a console program
linked statically holds no windowing, no GPU backend and no Ruby. The static
library is an archive with one object for each source file, and a linker
takes an object only when something refers to a symbol it defines. So what a
program holds is decided by what the library's objects refer to, and one
reference in the wrong place carries a whole subsystem into every program.
This check fails when that has happened, and says which object refers to
what.

How it knows:

1. **Whose a symbol is.** The library's objects are read for the external
   symbols each defines and each refers to: with `dumpbin` from the archive
   on Windows, where the archive records each object's path; with `nm` from
   the objects of the build tree elsewhere, where it does not.
2. **Which subsystem an object is of**, from its source's path under `src/`:
   SUBSYSTEMS below. A build names an object after its source's path, but
   for one kind: Visual Studio's projects name an object by its source's
   name alone unless two sources of a project share it. Such an object's
   source is looked for by that name under `--sources`, the library's `src`.
3. **What the program holds.** Its symbols: from the linker's map
   on Windows (`/MAP`), from `nm` elsewhere. An object is in the program
   when the program holds a symbol that the object, and no other object of
   the library, defines. A name several objects define is no one's: an
   inline function the compiler wrote into each. Only the library's own
   names count, which begin with `tb_`, or `mrb` for the Ruby VM's: a
   compiler's, such as the `__real@...` a constant is given on Windows, and
   the C library's, which its headers write into the objects that include
   them, are defined by other libraries too.

It fails when an object of a subsystem named by `--without` is in the
program. It always prints the program's size and the subsystems it holds,
so that the cost of a program is on record in the test's output.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

# A subsystem, and the sources that are of it, as patterns of a source's
# path under src/, with forward slashes.
SUBSYSTEMS = {
    'ruby': [r'^mruby/', r'^script/'],
    'windowing': [r'^core/window\.c$', r'^platform/[^/]+/window[^/]*\.c$'],
    'rhi': [r'^rhi/'],
    'renderer': [r'^render/'],
    'gui': [r'^gui/', r'^ui/', r'^menus/'],
    'audio': [r'^audio/', r'^core/audio_device\.c$', r'^platform/[^/]+/audio[^/]*\.c$'],
    # What takes sound to a listener, which making it needs none of.
    'sound_output': [r'^audio/[^/]+\.c$', r'^core/audio_device\.c$',
                     r'^platform/[^/]+/(?:audio|midi)[^/]*\.c$'],
    'input': [r'^input/', r'^core/gamepad\.c$', r'^platform/[^/]+/gamepad[^/]*\.c$'],
    'shader': [r'^shader/'],
    'fonts': [r'^font/'],
    'scene': [r'^scene/', r'^project/'],
    'runner': [r'^app/'],
    'loop': [r'^game/'],
    'host': [r'^host/'],
    'toolchain': [r'^builder/', r'^tool/', r'^doc/', r'^ruby_format/'],
}

# An object of the static library, by its path in the build tree, as CMake
# lays it out: under src/, the directory of the target that compiled it, then
# CMakeFiles/<target>.dir/, then the source's path from that directory.
# src/CMakeFiles/badger_static.dir/gui/gui.c.obj is gui/gui.c, and
# src/mruby/CMakeFiles/tb_mruby.dir/core/vm.c.o is mruby/core/vm.c.
OBJECT_PATH = re.compile(r'^(?:.*/)?src/((?:[^/]+/)*?)CMakeFiles/[^/]+\.dir/(.+)\.(?:obj|o)$')
# The same, as a Visual Studio project lays it out: the project's directory
# under src/, which the archive leaves out for the library's own project,
# then <target>.dir/<configuration>/, then the source's name without its
# extension, or its path with it where two sources share a name:
# badger_static.dir/Debug/allocator.obj and
# badger_static.dir/Debug//core/audio_device.c.obj.
# Directories under src/ whose sources are another project's than the
# library's own: the Ruby VM is compiled by a project in its directory, so a
# source there is never one of an object the library's own project named.
OTHER_PROJECTS = ('mruby/',)
VS_OBJECT_PATH = re.compile(r'^(?:(?:.*/)?src/((?:[^/]+/)*?))?[^/]+\.dir/'
                            r'(?:Debug|Release|RelWithDebInfo|MinSizeRel)/+(.+)\.obj$')

# A line of dumpbin /archivemembers that names an object.
MEMBER = re.compile(r'^Archive member name at [0-9A-Fa-f]+: \S+\s+(.+)$')
# A symbol of dumpbin /symbols: its index, value, section, type, storage
# class, and name.
COFF_SYMBOL = re.compile(
    r'^[0-9A-Fa-f]{3,} [0-9A-Fa-f]{8,16} (\S+)\s+notype(?: \(\))?\s+(\S+)\s+\| (\S+)')
# A public symbol of a linker's map: its section and offset, then its name.
MAP_SYMBOL = re.compile(r'^\s*[0-9A-Fa-f]{4}:[0-9A-Fa-f]{8}\s+(\S+)\s+[0-9A-Fa-f]{8,16}\s')
# A name of the library's own: every symbol it shares between its sources
# has its prefix, and the Ruby VM's have theirs. macOS writes an underscore
# before each.
OWN_NAME = re.compile(r"^_?(?:tb_|mrb|gem_mrblib)[A-Za-z0-9_]*$")
# A symbol of nm: an address or blanks, a type letter, and a name.
NM_SYMBOL = re.compile(r'^(?:[0-9A-Fa-f]+)?\s+([A-Za-z?-])\s+(\S+)')
# What nm writes before the symbols of each file it is given several of.
NM_FILE = re.compile(r'^(.+):$')


class LibraryObject:
    """An object of the library: its source, and the symbols it defines and
    refers to. Where a build does not say which of several sources of one
    name an object was made from, `sources` holds them all."""

    def __init__(self, sources):
        self.sources = [sources] if isinstance(sources, str) else list(sources)
        self.source = self.sources[0]
        self.defined = set()
        self.undefined = set()

    def subsystems(self):
        return [name for name, patterns in SUBSYSTEMS.items()
                if any(re.search(pattern, source) for pattern in patterns
                       for source in self.sources)]


def index_sources(directory):
    """The library's sources by name: 'allocator' to ['core/allocator.c']."""
    index = {}
    if directory is None:
        return index
    for path in sorted(Path(directory).rglob('*.c')):
        index.setdefault(path.stem, []).append(path.relative_to(directory).as_posix())
    return index


def sources_of(member, index=None):
    """The sources an object may have been made from, under src/:
    ['gui/gui.c'] for 'src/CMakeFiles/badger_static.dir/gui/gui.c.obj'. More
    than one only for an object a Visual Studio project named by its
    source's name alone, when several sources under its project's directory
    have that name: other platforms' of the same part. None for an object
    that is not the library's."""
    path = member.strip().replace('\\', '/')
    found = OBJECT_PATH.search(path)
    if found is not None:
        return [found.group(1) + found.group(2)]
    found = VS_OBJECT_PATH.search(path)
    if found is None:
        return None
    directory = found.group(1) or ''
    rest = found.group(2)
    if '/' in rest or rest.endswith('.c'):
        return [directory + rest]
    candidates = [source for source in (index or {}).get(rest, [])
                  if source.startswith(directory) and
                  (directory or not source.startswith(OTHER_PROJECTS))]
    # A source the build wrote for itself is not under src/: it is named as
    # if it were in its project's directory.
    return candidates or [directory + rest + '.c']


def source_of(member, index=None):
    """An object's source, the first of sources_of(); None for an object that
    is not the library's."""
    sources = sources_of(member, index)
    return sources[0] if sources else None


def read_dumpbin(text, index=None):
    """The library's objects, from `dumpbin /archivemembers /symbols`."""
    objects = []
    current = None
    for line in text.splitlines():
        member = MEMBER.match(line)
        if member:
            source = sources_of(member.group(1), index)
            current = LibraryObject(source) if source is not None else None
            if current is not None:
                objects.append(current)
            continue
        if current is None:
            continue
        symbol = COFF_SYMBOL.match(line)
        if symbol is None or symbol.group(2) != 'External':
            continue
        if symbol.group(1) == 'UNDEF':
            current.undefined.add(symbol.group(3))
        else:
            current.defined.add(symbol.group(3))
    return objects


def read_nm_objects(text):
    """The library's objects, from `nm -g` of several object files."""
    objects = []
    current = None
    for line in text.splitlines():
        file = NM_FILE.match(line)
        if file and NM_SYMBOL.match(line) is None:
            source = source_of(file.group(1))
            current = LibraryObject(source) if source is not None else None
            if current is not None:
                objects.append(current)
            continue
        if current is None:
            continue
        symbol = NM_SYMBOL.match(line)
        if symbol is None:
            continue
        if symbol.group(1) == 'U':
            current.undefined.add(symbol.group(2))
        elif symbol.group(1).isupper():
            current.defined.add(symbol.group(2))
    return objects


def read_map(text):
    """A program's public symbols, from the map its linker wrote."""
    symbols = set()
    in_publics = False
    for line in text.splitlines():
        if 'Publics by Value' in line:
            in_publics = True
            continue
        if line.strip().startswith('entry point at') or line.strip() == 'Static symbols':
            in_publics = False
            continue
        if not in_publics:
            continue
        symbol = MAP_SYMBOL.match(line)
        if symbol:
            symbols.add(symbol.group(1))
    return symbols


def read_nm_program(text):
    """A program's external symbols that it defines, from `nm`. The library's are hidden from
    what the program loads, and macOS's linker makes what is hidden local, in a small letter:
    there, where names begin with an underscore, the local ones count too."""
    symbols = set()
    for line in text.splitlines():
        symbol = NM_SYMBOL.match(line)
        if symbol is None or symbol.group(1) == 'U':
            continue
        hidden = symbol.group(2).startswith('_') and OWN_NAME.match(symbol.group(2))
        if symbol.group(1).isupper() or hidden:
            symbols.add(symbol.group(2))
    return symbols


def held(objects, program_symbols):
    """The library's objects a program holds: those it has a symbol of that no
    other object defines."""
    definers = {}
    for candidate in objects:
        for symbol in candidate.defined:
            definers[symbol] = definers.get(symbol, 0) + 1
    return [candidate for candidate in objects
            if any(definers[symbol] == 1 and OWN_NAME.match(symbol)
                   for symbol in candidate.defined & program_symbols)]


def explain(violation, linked, forbidden):
    """Which objects that the program may hold refer to one it may not, and by
    which symbols: where the subsystem came in."""
    reasons = []
    for other in linked:
        if other is violation or set(other.subsystems()) & forbidden:
            continue
        shared = sorted(other.undefined & violation.defined)
        if shared:
            reasons.append((other.source, shared))
    return reasons


def check(objects, program_symbols, without, list_objects=False):
    """The lines of a report, and whether the program holds what it must not."""
    unknown = sorted(set(without) - set(SUBSYSTEMS))
    if unknown:
        raise SystemExit(f'no such subsystem: {", ".join(unknown)}; '
                         f'there are {", ".join(sorted(SUBSYSTEMS))}')
    linked = held(objects, program_symbols)
    if not linked:
        raise SystemExit('the program holds no symbol of the library: it is stripped, '
                         'or it is not linked with the static library')
    forbidden = set(without)
    lines = []
    present = {}
    for candidate in linked:
        for name in candidate.subsystems():
            present.setdefault(name, []).append(candidate)
    lines.append(f'holds {len(linked)} of the library\'s {len(objects)} objects; of its '
                 f'subsystems: {", ".join(sorted(present)) or "none"}')
    if list_objects:
        for candidate in sorted(linked, key=lambda found: found.source):
            of = ', '.join(candidate.subsystems())
            lines.append(f'  src/{candidate.source}' + (f' ({of})' if of else ''))
    failed = False
    for name in sorted(forbidden & set(present)):
        failed = True
        lines.append(f'error: holds {name}, which it must not:')
        for violation in present[name][:8]:
            lines.append(f'  src/{violation.source}')
            for source, symbols in explain(violation, linked, forbidden)[:4]:
                shown = ', '.join(symbols[:3]) + (', ...' if len(symbols) > 3 else '')
                lines.append(f'    referred to by src/{source}: {shown}')
        if len(present[name]) > 8:
            lines.append(f'  and {len(present[name]) - 8} more objects')
    return lines, failed


def run(command):
    """A tool's output; the check stops, saying so, when the tool cannot be run."""
    try:
        result = subprocess.run(command, capture_output=True, text=True, errors='replace',
                                check=False)
    except OSError as error:
        raise SystemExit(f'cannot run {command[0]}: {error}') from error
    if result.returncode != 0:
        raise SystemExit(f'{command[0]} failed: {result.stderr.strip() or result.stdout[-400:]}')
    return result.stdout


def archive_members(listing):
    """The objects an archive holds, sorted, from `ar t`: a line each. macOS
    lists the archive's table of symbols among them, which is no object."""
    return sorted(line.strip() for line in listing.splitlines()
                  if line.strip() and not line.startswith('__.SYMDEF'))


def library_objects(arguments):
    if arguments.library:
        text = run([arguments.dumpbin, '/nologo', '/archivemembers', '/symbols',
                    str(arguments.library)])
        return read_dumpbin(text, index_sources(arguments.sources))
    files = sorted(path for directory in arguments.objects for suffix in ('*.o', '*.obj')
                   for path in Path(directory).rglob(suffix))
    if not files:
        raise SystemExit(f'{", ".join(str(directory) for directory in arguments.objects)}: '
                         f'no object there: build the static library first')
    if arguments.archive:
        # The archive names its objects without their directories. It still
        # says how many there are of each name, which tells when a directory
        # of objects was left out of what this was given.
        members = archive_members(run([arguments.ar, 't', str(arguments.archive)]))
        names = sorted(path.name for path in files)
        if members != names:
            only_archive = sorted(set(members) - set(names))[:8]
            only_directories = sorted(set(names) - set(members))[:8]
            raise SystemExit(f'{arguments.archive} holds {len(members)} objects, and the '
                             f'directories given hold {len(files)}: name every directory of '
                             f'objects the archive is made of with --objects, and build the '
                             f'library again if a source was removed. In the archive alone: '
                             f'{", ".join(only_archive) or "none"}. In the directories alone: '
                             f'{", ".join(only_directories) or "none"}.')
    objects = []
    # A command line has a limit: the objects are read a part at a time.
    # nm names a file before its symbols only when it is given several, so
    # no part is one file alone.
    parts = [files[start:start + 100] for start in range(0, len(files), 100)]
    if len(parts) > 1 and len(parts[-1]) == 1:
        parts[-1].insert(0, parts[-2].pop())
    for part in parts:
        if len(part) == 1:
            part = part + part
        found = read_nm_objects(run([arguments.nm, '-g'] + [str(path) for path in part]))
        objects.extend(found[:len(set(part))])
    return objects


def program_symbols(arguments):
    if arguments.map:
        return read_map(Path(arguments.map).read_text(encoding='utf-8', errors='replace'))
    return read_nm_program(run([arguments.nm, str(arguments.program)]))


SELF_TEST_DUMPBIN = r"""
File Type: LIBRARY

Archive member name at 404AE: /0              src\CMakeFiles\badger_static.dir\core\fmt.c.obj
6B25EB5C time/date Fri Dec 18 21:26:36 2026

COFF SYMBOL TABLE
000 01048B89 ABS    notype       Static       | @comp.id
00B 00000000 SECT4  notype       Static       | tb_fmt_private
00E 00000000 UNDEF  notype ()    External     | tb_str_length
069 000006C0 SECT6  notype ()    External     | tb_fmt_print
06A 00000010 SECT4  notype       External     | tb_fmt_table

Archive member name at 469CE: /53             src\CMakeFiles\badger_static.dir\app\app.c.obj

COFF SYMBOL TABLE
010 00000000 UNDEF  notype ()    External     | tb_window_create
011 00000000 UNDEF  notype ()    External     | tb_fmt_print
020 00000100 SECT6  notype ()    External     | tb_app_run

Archive member name at 5F1A0: /155            src\CMakeFiles\badger_static.dir\core\window.c.obj

COFF SYMBOL TABLE
030 00000100 SECT6  notype ()    External     | tb_window_create

Archive member name at 6B41E: /210            src\mruby\CMakeFiles\tb_mruby.dir\core\vm.c.obj

COFF SYMBOL TABLE
040 00000100 SECT6  notype ()    External     | mrb_open
041 00000000 SECT7  notype       External     | __real@3ff0000000000000
042 00000000 SECT8  notype       External     | __real@4059000000000000
043 00000000 SECT9  notype       External     | _Avx2WmemEnabledWeakValue

Archive member name at 6C000: /260            src\CMakeFiles\badger_static.dir\gui\gui.c.obj

COFF SYMBOL TABLE
050 00000100 SECT6  notype ()    External     | tb_gui_create
051 00000000 SECT7  notype       External     | __real@3ff0000000000000
"""

SELF_TEST_MAP = r"""
 hello

 Start         Length     Name                   Class
 0001:00000000 000fec30H .text$mn                CODE

  Address         Publics by Value              Rva+Base               Lib:Object

 0000:00000000       __AbsoluteZero             0000000000000000     <absolute>
 0001:00000760       main                       0000000140001760 f   main.c.obj
 0001:000007c0       tb_app_run                 00000001400017c0 f   badger_static:app.c.obj
 0001:00000810       tb_fmt_print               0000000140001810 f   badger_static:fmt.c.obj
 0001:00000900       tb_window_create           0000000140001900 f   badger_static:window.c.obj
 0002:00000100       __real@3ff0000000000000    0000000140002100     badger_static:fmt.c.obj
 0002:00000108       __real@4059000000000000    0000000140002108     libucrtd:output.obj
 0002:00000110       _Avx2WmemEnabledWeakValue  0000000140002110     libucrtd:wmem.obj

 entry point at        0001:00001545

 Static symbols

 0001:00000020       mrb_open                   0000000140001020 f   main.c.obj
"""

SELF_TEST_NM_OBJECTS = """
/build/src/CMakeFiles/badger_static.dir/core/fmt.c.o:
                 U tb_str_length
0000000000000000 T tb_fmt_print
0000000000000040 t tb_fmt_private
0000000000000000 D tb_fmt_table

/build/src/CMakeFiles/badger_static.dir/app/app.c.o:
                 U tb_window_create
                 U tb_fmt_print
0000000000000000 T tb_app_run

/build/src/CMakeFiles/badger_static.dir/platform/linux/window_x11.c.o:
0000000000000000 T tb_window_create

/build/src/CMakeFiles/badger_static.dir/mruby/vm.c.o:
0000000000000000 T mrb_open
"""

SELF_TEST_NM_PROGRAM = """
0000000000001139 T main
0000000000001200 T tb_fmt_print
0000000000004010 D tb_fmt_table
                 U puts@GLIBC_2.2.5
0000000000001300 t mrb_open
"""

# As macOS writes them: every C name has an underscore before it.
SELF_TEST_NM_MACOS_OBJECTS = """
/build/src/CMakeFiles/badger_static.dir/core/fmt.c.o:
                 U _tb_str_length
0000000000000000 T _tb_fmt_print
0000000000000100 S _tb_fmt_table

/build/src/CMakeFiles/badger_static.dir/platform/macos/window.c.o:
0000000000000000 T _tb_window_create
"""

SELF_TEST_NM_MACOS_PROGRAM = """
0000000100003f00 T _main
0000000100003f40 t _tb_fmt_print
0000000100003f80 t _tb_window_create
"""


def self_test():
    def expect(condition, what):
        if not condition:
            raise SystemExit(f'self-test failed: {what}')

    expect(source_of(r'src\CMakeFiles\badger_static.dir\gui\gui.c.obj') == 'gui/gui.c',
           'a Windows object path')
    expect(source_of('/b/src/CMakeFiles/badger_static.dir/platform/linux/window.c.o') ==
           'platform/linux/window.c', 'a POSIX object path')
    expect(source_of(r'src\mruby\CMakeFiles\tb_mruby.dir\core\vm.c.obj') == 'mruby/core/vm.c',
           'an object of a target in a directory of its own')
    expect(source_of('main.c.o') is None, 'an object that is not the library\'s')
    # As a Visual Studio project names them.
    index = {'allocator': ['core/allocator.c'], 'hash': ['core/hash.c', 'mruby/core/hash.c'],
             'gl_context': ['rhi/linux/gl_context.c', 'rhi/win32/gl_context.c'],
             'vm': ['mruby/core/vm.c'], 'window': ['core/window.c', 'platform/win32/window.c']}
    expect(sources_of(r'badger_static.dir\Debug\allocator.obj', index) == ['core/allocator.c'],
           'an object named by its source\'s name alone')
    expect(sources_of(r'badger_static.dir\Release\\core\audio_device.c.obj', index) ==
           ['core/audio_device.c'], 'an object named by its source\'s path')
    expect(sources_of(r'C:\b\src\mruby\tb_mruby.dir\Debug\vm.obj', index) ==
           ['mruby/core/vm.c'], 'an object of a project in a directory of its own')
    expect(sources_of(r'C:\b\src\mruby\tb_mruby.dir\Debug\gems\fiber\fiber.c.obj', index) ==
           ['mruby/gems/fiber/fiber.c'], 'such an object named by its source\'s path')
    expect(sources_of(r'C:\b\src\font\badger_font_data.dir\Debug\font_59.obj', index) ==
           ['font/font_59.c'], 'an object of a source the build wrote')
    expect(sources_of(r'badger_static.dir\Debug\gl_context.obj', index) ==
           ['rhi/linux/gl_context.c', 'rhi/win32/gl_context.c'],
           'an object whose name several platforms\' sources have')
    expect(LibraryObject(['rhi/linux/gl_context.c', 'rhi/win32/gl_context.c']).subsystems() ==
           ['rhi'], 'such an object\'s subsystem')
    expect(sources_of(r'badger_static.dir\Debug\hash.obj', index) == ['core/hash.c'],
           'the library\'s own object is not the Ruby VM\'s of the same name')
    expect(sources_of(r'C:\b\src\mruby\tb_mruby.dir\Debug\hash.obj', index) ==
           ['mruby/core/hash.c'], 'and the Ruby VM\'s is not the library\'s')
    expect(sources_of(r'C:\src\game\build\src\mruby\tb_mruby.dir\Debug\vm.obj', index) ==
           ['mruby/core/vm.c'], 'a build under a directory named src')

    objects = read_dumpbin(SELF_TEST_DUMPBIN)
    expect([found.source for found in objects] ==
           ['core/fmt.c', 'app/app.c', 'core/window.c', 'mruby/core/vm.c', 'gui/gui.c'],
           'dumpbin\'s objects')
    expect(objects[0].defined == {'tb_fmt_print', 'tb_fmt_table'}, 'dumpbin\'s definitions')
    expect(objects[0].undefined == {'tb_str_length'}, 'dumpbin\'s references')
    expect(objects[2].subsystems() == ['windowing'], 'an object\'s subsystem')
    expect(objects[3].subsystems() == ['ruby'], 'the Ruby VM\'s subsystem')
    expect(objects[0].subsystems() == [], 'an object of no subsystem')

    symbols = read_map(SELF_TEST_MAP)
    expect(symbols == {'__AbsoluteZero', 'main', 'tb_app_run', 'tb_fmt_print',
                       'tb_window_create', '__real@3ff0000000000000',
                       '__real@4059000000000000', '_Avx2WmemEnabledWeakValue'},
           'a map\'s publics, without its statics')
    # One constant is written into the VM's object and the GUI's; the other,
    # and a name of the C library's headers, into the VM's and the C
    # library's: a program that holds them holds neither object for that.
    lines, failed = check(objects, symbols, ['ruby', 'gui'])
    expect(not failed, 'a name several objects define brings none of them in')
    expect('runner, windowing' in lines[0], 'the subsystems a program holds are listed')
    lines, failed = check(objects, symbols, ['windowing', 'ruby'])
    expect(failed, 'a program with a window fails a check for windowing')
    report = '\n'.join(lines)
    expect('src/core/window.c' in report, 'the object at fault is named')
    expect('referred to by src/app/app.c: tb_window_create' in report,
           'the reference that brought it in is named')

    objects = read_nm_objects(SELF_TEST_NM_OBJECTS)
    expect([found.source for found in objects] ==
           ['core/fmt.c', 'app/app.c', 'platform/linux/window_x11.c', 'mruby/vm.c'],
           'nm\'s objects')
    expect(objects[0].defined == {'tb_fmt_print', 'tb_fmt_table'}, 'nm\'s definitions')
    expect(objects[0].undefined == {'tb_str_length'}, 'nm\'s references')
    symbols = read_nm_program(SELF_TEST_NM_PROGRAM)
    expect(symbols == {'main', 'tb_fmt_print', 'tb_fmt_table'},
           'a program\'s externals, without its locals and its references')
    lines, failed = check(objects, symbols, ['ruby', 'windowing', 'rhi', 'renderer', 'gui'])
    expect(not failed, 'a console program holds nothing it must not')
    expect('holds 1 of the library\'s 4 objects' in lines[0], 'the objects held are counted')

    objects = read_nm_objects(SELF_TEST_NM_MACOS_OBJECTS)
    symbols = read_nm_program(SELF_TEST_NM_MACOS_PROGRAM)
    expect(objects[0].defined == {'_tb_fmt_print', '_tb_fmt_table'}, 'macOS definitions')
    lines, failed = check(objects, symbols, ['windowing'])
    expect(failed, 'underscored names are joined as they are')

    expect(archive_members('__.SYMDEF SORTED\nfmt.c.o\napp.c.o\n') == ['app.c.o', 'fmt.c.o'],
           'an archive\'s objects, without its table of symbols')

    try:
        check(objects, {'main'}, ['ruby'])
    except SystemExit as stopped:
        expect('holds no symbol of the library' in str(stopped), 'a stripped program is refused')
    else:
        expect(False, 'a stripped program is refused, not passed')
    try:
        check(objects, symbols, ['graphics'])
    except SystemExit as stopped:
        expect('no such subsystem: graphics' in str(stopped), 'an unknown subsystem is refused')
    else:
        expect(False, 'an unknown subsystem is refused')
    print('check_static_contents: self-test passed')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--self-test', action='store_true', help='check the checker')
    parser.add_argument('--program', type=Path, help='the program, linked with the static library')
    parser.add_argument('--map', type=Path, help='the map its linker wrote; without one, nm reads '
                        'the program')
    parser.add_argument('--library', type=Path, help='the static library, read with dumpbin')
    parser.add_argument('--objects', type=Path, action='append', default=[],
                        help='a directory of the static library\'s objects in the build tree, '
                             'read with nm; may be given more than once')
    parser.add_argument('--archive', type=Path, help='with --objects: the static library, to '
                        'check that the directories given hold all of its objects')
    parser.add_argument('--ar', default='ar', help='the ar to run')
    parser.add_argument('--sources', type=Path, help='with --library: the library\'s src '
                        'directory, where the source of an object named without its '
                        'directory is looked for')
    parser.add_argument('--dumpbin', default='dumpbin', help='the dumpbin to run')
    parser.add_argument('--nm', default='nm', help='the nm to run')
    parser.add_argument('--without', action='append', default=[],
                        help=f'a subsystem the program must not hold; one of '
                             f'{", ".join(sorted(SUBSYSTEMS))}; may be given more than once')
    parser.add_argument('--list', action='store_true',
                        help='print every object of the library the program holds')
    arguments = parser.parse_args()
    if arguments.self_test:
        self_test()
        return 0
    if not arguments.program or not (arguments.library or arguments.objects):
        parser.error('--program, and --library or --objects, are required')
    lines, failed = check(library_objects(arguments), program_symbols(arguments),
                          arguments.without, arguments.list)
    size = Path(arguments.program).stat().st_size
    print(f'{Path(arguments.program).name}: {size} bytes ({size / 1024.0:.0f} KiB)')
    for line in lines:
        print(f'{Path(arguments.program).name}: {line}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
