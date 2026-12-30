"""Check that every source of the engine is C++ as well as C.

    python tools/check_sources_as_cpp.py <compile_commands.json> [--compiler <path>]
    python tools/check_sources_as_cpp.py --self-test

The engine is C17, and is built as C. Its sources are kept to what the two languages
share, so that a program in C++ may take one in, or build the engine with its own
compiler. This takes each source under src/ from the compilation database that CMake
wrote, and has a C++20 compiler read it with the same definitions and include paths. It
writes no object file. Any error fails the run.

The compiler is the one the database names, asked for C++: GCC, Clang or clang-cl. MSVC
refuses two things that those three take from C, a compound literal and a table's entries
by their indices, so a build of MSVC's is checked with the clang-cl that --compiler, or
the PATH, or LLVM's own directory has.

Warnings are left to the build, which judges the same source as C. The one that Clang
makes of an error in C++ is an error here: a structure's members named out of their order.

The `tb_cpp` target runs it; see cmake/SourcesAsCpp.cmake.
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

STANDARD = 'c++20'
# Clang's flags: no warning, but for its name of what C++ forbids and Clang takes.
CLANG_ONLY = ['-Wno-everything', '-Werror=reorder-init-list']
# Arguments worth keeping, by how they begin: where headers are, and what is defined.
KEPT = ('-D', '-U', '-I', '-isystem', '-include', '-isysroot', '-arch', '-pthread', '-m')
KEPT_WITH_VALUE = ('-D', '-U', '-I', '-isystem', '-include', '-isysroot', '-arch')
KEPT_BY_CL = re.compile(r'[-/](?:D|U|I|external:I|FI|MD|MT|EH)')


def split_command(command):
    """A command line's arguments, by the rules of Windows' programs or of a shell: a
    database written on Windows has backslashes in its paths."""
    if os.name != 'nt':
        import shlex
        return shlex.split(command)
    arguments = []
    for match in re.finditer(r'(?:"(?:\\"|[^"])*"|\\"|[^\s"])+', command):
        text = re.sub(r'(?<!\\)"', '', match[0])
        arguments.append(text.replace('\\"', '"'))
    return arguments


def is_cl(compiler):
    return Path(compiler.replace('\\', '/')).stem.lower() in ('cl', 'clang-cl')


def kept_by_cl(arguments):
    kept = []
    take_next = False
    for argument in arguments:
        if take_next or KEPT_BY_CL.match(argument):
            kept.append(argument)
            take_next = not take_next and argument.lstrip('-/') in ('D', 'U', 'I', 'external:I')
    return kept


def kept_by_gcc(arguments):
    kept = []
    take_next = False
    for argument in arguments:
        if take_next:
            kept.append(argument)
            take_next = False
        elif argument.startswith(KEPT):
            kept.append(argument)
            take_next = argument in KEPT_WITH_VALUE
    return kept


def is_clang(compiler):
    done = subprocess.run([compiler, '--version'], capture_output=True, text=True,
                          errors='replace')
    return 'clang' in done.stdout.lower()


def cpp_arguments(compilation, source, compiler, clang):
    """The arguments that read as C++ what `compilation` compiles as C."""
    if is_cl(compilation[0]):
        return [compiler, '/nologo', '/Zs', *CLANG_ONLY, '/TP', f'/std:{STANDARD}',
                *kept_by_cl(compilation[1:]), source]
    # GNU's dialect, as the engine's own C is where a system's headers want it.
    dialect = STANDARD.replace('c++', 'gnu++')
    quiet = CLANG_ONLY if clang else ['-w']
    return [compiler, '-fsyntax-only', *quiet, '-x', 'c++', f'-std={dialect}',
            *kept_by_gcc(compilation[1:]), source]


def compiler_for(compilation, asked):
    """The C++ compiler to read with, or None where a build of MSVC's has no clang-cl."""
    if asked:
        return asked
    if not is_cl(compilation[0]):
        return compilation[0]
    beside = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'LLVM/bin/clang-cl.exe'
    return shutil.which('clang-cl') or (str(beside) if beside.is_file() else None)


def is_engine_source(path, root):
    try:
        relative = Path(path).resolve().relative_to(root)
    except ValueError:
        return False
    return relative.parts[:1] == ('src',) and relative.suffix == '.c'


def compilations(database, root):
    """One compilation of each of the engine's sources: the first, as targets differ in
    how they export a function and not in what they compile."""
    seen = set()
    for entry in json.loads(Path(database).read_text(encoding='utf-8')):
        source = str(Path(entry['directory'], entry['file']).resolve())
        if source not in seen and is_engine_source(source, root):
            seen.add(source)
            yield entry['directory'], source, entry.get('arguments') or split_command(
                entry['command'])


def check(directory, source, arguments):
    done = subprocess.run(arguments, cwd=directory, capture_output=True, text=True,
                          errors='replace')
    return source, done.returncode, (done.stdout + done.stderr).strip()


def self_test():
    gcc = ['cc', '-DTB_X="a b"', '-Iinclude', '-isystem', '/opt', '-O2', '-std=c17', '-Werror',
           '-o', 'x.o', '-MF', 'x.d', '-c', 'x.c']
    cl = ['C:\\VC\\cl.exe', '/nologo', '/DTB_X=1', '-IC:\\a', '/std:c17', '/W4', '/WX', '/Fox.obj',
          '/c', 'x.c']
    root = Path(__file__).resolve().parent.parent
    answers = [
        (cpp_arguments(gcc, 'x.c', 'cc', False),
         ['cc', '-fsyntax-only', '-w', '-x', 'c++', '-std=gnu++20', '-DTB_X="a b"', '-Iinclude',
          '-isystem', '/opt', 'x.c']),
        (cpp_arguments(gcc[:2], 'x.c', 'cc', True),
         ['cc', '-fsyntax-only', *CLANG_ONLY, '-x', 'c++', '-std=gnu++20', '-DTB_X="a b"',
          'x.c']),
        (cpp_arguments(cl, 'x.c', 'clang-cl', True),
         ['clang-cl', '/nologo', '/Zs', *CLANG_ONLY, '/TP', '/std:c++20', '/DTB_X=1',
          '-IC:\\a', 'x.c']),
        (compiler_for(gcc, None), 'cc'),
        (compiler_for(gcc, 'g++-14'), 'g++-14'),
        (is_engine_source(root / 'src/core/x.c', root), True),
        (is_engine_source(root / 'src/core/x.h', root), False),
        (is_engine_source(root / 'tests/core/x.c', root), False),
    ]
    wrong = [(actual, wanted) for actual, wanted in answers if actual != wanted]
    for actual, wanted in wrong:
        print(f'self-test: got {actual!r}, expected {wanted!r}')
    return not wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('database', nargs='?', help='the compile_commands.json of a build')
    parser.add_argument('--compiler', help='the C++ compiler to read the sources with')
    parser.add_argument('--self-test', action='store_true',
                        help='check this program against arguments with known answers')
    options = parser.parse_args()
    if options.self_test:
        if not self_test():
            sys.exit(1)
        print('The check of the sources as C++ gives the known answers.')
        return
    if options.database is None:
        parser.error('name the compile_commands.json of a build')
    root = Path(__file__).resolve().parent.parent
    work = list(compilations(options.database, root))
    if not work:
        sys.exit(f'{options.database} names no source under src/.')
    compiler = compiler_for(work[0][2], options.compiler)
    if compiler is None:
        sys.exit("No clang-cl was found, which reads an MSVC build's sources as C++. Name one "
                 'with --compiler; LLVM has it, and so has Visual Studio\'s component "C++ '
                 'Clang tools for Windows".')
    clang = is_clang(compiler)
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        jobs = [pool.submit(check, directory, source,
                            cpp_arguments(command, source, compiler, clang))
                for directory, source, command in work]
        for job in jobs:
            source, status, report = job.result()
            if status != 0:
                failed += 1
                print(f'{Path(source).relative_to(root).as_posix()}:\n{report}\n')
    if failed:
        sys.exit(f'{failed} of {len(work)} sources are not C++. docs/conventions.md, "C that is '
                 'also C++", says what to write.')
    print(f'{len(work)} sources are C++ as well as C, to {Path(compiler).name}.')


if __name__ == '__main__':
    main()
