"""Make a shared library with badger, in C and in C++, and use it from programs of others.

    python badger_library_test.py <cmake> <build> <configuration> <work directory>

The build is installed in the work directory first, and is the engine the libraries are
built with. Each library is built, tested and packaged as `badger new` makes it. Its
package is then used as a stranger would: a program that knows nothing of badger finds it
with CMake and links it, and Python loads it. It gives them its own functions, and none of
badger's. A debug package has its symbols, and a library that is asked to run says what
to do.
"""
import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

cmake, build, configuration, work = sys.argv[1], *map(str, sys.argv[2:4]), Path(sys.argv[4])
prefix, projects = work / 'prefix', work / 'projects'
shutil.rmtree(projects, ignore_errors=True)
projects.mkdir(parents=True)
subprocess.run([cmake, '--install', build, '--config', configuration, '--prefix', str(prefix)],
               check=True, stdout=subprocess.DEVNULL)
windows, macos = os.name == 'nt', sys.platform == 'darwin'
badger = prefix / 'bin' / ('badger.exe' if windows else 'badger')
environment = dict(os.environ, NO_COLOR='1')
environment['PATH'] = os.pathsep.join([str(Path(cmake).parent), environment.get('PATH', '')])
# The engine that was installed, compiled already, in place of one that is fetched.
environment['BADGER_ENGINE'] = str(prefix)

USER = '''cmake_minimum_required(VERSION 3.25)
project(User LANGUAGES C)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "$<1:${PROJECT_BINARY_DIR}/bin>")
find_package(NAME 0.1 REQUIRED CONFIG)
add_executable(user user.c)
target_link_libraries(user PRIVATE NAME::NAME)
if(WIN32)
    add_custom_command(TARGET user POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:NAME::NAME>" "$<TARGET_FILE_DIR:user>")
endif()
'''
USER_C = '''#include "SYMBOL/SYMBOL.h"
#include "SYMBOL/greeting.h"
#include <stdio.h>
int main(void)
{
    char text[64] = {0};
    SYMBOL_greet("stranger", text, sizeof(text));
    printf("%s %s\\n", SYMBOL_version(), text);
    return 0;
}
'''


def run(directory, *arguments):
    result = subprocess.run([str(badger), *arguments], cwd=directory, capture_output=True,
                            stdin=subprocess.DEVNULL, env=environment, timeout=600)
    return (result.returncode, result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n'),
            result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n'))


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def files(folder):
    return sorted(path.relative_to(folder).as_posix() for path in folder.rglob('*') if path.is_file())


def file_of(name):
    return f'{name}.dll' if windows else f'lib{name}.{"dylib" if macos else "so"}'


def use(name, symbol, folder):
    """A program of someone who has the package and a C compiler."""
    user = work / 'user' / name
    shutil.rmtree(user, ignore_errors=True)
    user.mkdir(parents=True)
    (user / 'CMakeLists.txt').write_text(USER.replace('NAME', name), encoding='utf-8')
    (user / 'user.c').write_text(USER_C.replace('SYMBOL', symbol), encoding='utf-8')
    for arguments in [['-S', '.', '-B', 'out', f'-DCMAKE_PREFIX_PATH={folder.as_posix()}',
                       '-DCMAKE_BUILD_TYPE=Release'],
                      ['--build', 'out', '--config', 'Release']]:
        done = subprocess.run([cmake, *arguments], cwd=user, capture_output=True, text=True,
                              errors='replace', timeout=300)
        expect(done.returncode == 0, f'a program that links {name}', done.stdout, done.stderr)
    program = user / 'out/bin' / ('user.exe' if windows else 'user')
    said = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
    expect(said.returncode == 0 and said.stdout == '0.1.0 Hello, stranger!\n', 'it runs', said)


for name, symbol, language in [('Star-Kit', 'star_kit', 'c'), ('Sky-Kit', 'sky_kit', 'cpp')]:
    status, out, err = run(projects, 'new', '--name', name.replace('-', ' '), '--type', 'library',
                           '--language', language, '--vcs', 'none', '--yes')
    expect(status == 0 and out == f'Created library `{name}` in ./{name}\n', 'made', out, err)
    project = projects / name
    headers = [f'include/{symbol}/{header}.h' for header in ('export', 'greeting', symbol)]
    made = files(project)
    expect(all(header in made for header in headers) and f'src/{symbol}.{language}' in made,
           'its files', made)

    status, out, err = run(project, 'build')
    library = Path(out.strip())
    expect(status == 0 and library.is_file() and library.name == file_of(name), 'built', out, err)
    status, out, err = run(project, 'test')
    expect(status == 0 and '100% tests passed' in out and 'out of 3' in out, 'tested', out, err)

    status, out, err = run(project, 'package')
    expect(status == 0 and 'it loads from its archive' in err and '[links]' not in err,
           'packaged', out, err)
    folder = Path(out.strip().removesuffix('.zip').removesuffix('.tar.gz'))
    place = 'bin' if windows else 'lib'
    package = f'lib/cmake/{name}/{name}Config'
    expect(files(folder) == sorted([
        'LICENSE', 'NOTICES', 'README.txt', *headers, f'{place}/{file_of(name)}',
        *([f'lib/{name}.lib'] if windows else []), f'{package}.cmake', f'{package}-release.cmake',
        f'{package}Version.cmake']), 'what the package has', files(folder))
    expect(f'find_package({name} REQUIRED CONFIG)' in (folder / 'README.txt').read_text(encoding='utf-8'),
           'README.txt says how to use it')
    use(name, symbol, folder)

    # From another language: its own functions are there, and none of badger's.
    loaded = ctypes.CDLL(str(folder / place / file_of(name)))
    version = getattr(loaded, f'{symbol}_version')
    version.restype = ctypes.c_char_p
    expect(version() == b'0.1.0', 'its version', version())
    for private in ['tb_fmt_buffer', 'tb_version', 'project_files']:
        expect(not hasattr(loaded, private), f'{private} is not given')

# Its symbols, packaged to be debugged.
status, out, err = run(project, 'package', '--debug')
expect(status == 0 and 'with its symbols; it loads from its archive' in err, 'to debug', out, err)
folder = Path(out.strip().removesuffix('.zip').removesuffix('.tar.gz'))
expect(folder.name.endswith('-debug'), 'its name says so', folder)
if not windows and not macos:
    expect(b'project_files' in (folder / 'lib' / file_of(name)).read_bytes(), 'symbols')
else:
    symbols = f'bin/{name}.pdb' if windows else f'lib/{file_of(name)}.dSYM/Contents/Info.plist'
    expect(symbols in files(folder), 'symbols', files(folder))

# There is nothing to run.
status, out, err = run(project, 'run')
expect(status == 1 and 'run by the programs that link it' in err, 'not run', out, err)

# With no example it still builds and has a test.
status, out, err = run(projects, 'new', '--name', '3 Bare', '--type', 'library', '--no-scaffold',
                       '--vcs', 'none', '--yes')
expect(status == 0, 'made bare', out, err)
status, out, err = run(projects / '3-Bare', 'test')
expect(status == 0 and '100% tests passed' in out and 'out of 1' in out, 'a bare one', out, err)
expect((projects / '3-Bare/include/lib3_bare/lib3_bare.h').is_file(), 'a name that C takes')
print('badger made shared libraries in C and C++, which programs that know nothing of it used.')
