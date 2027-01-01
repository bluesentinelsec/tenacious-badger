"""Prove an installed badger prefix, including static and dynamic linking.

The prefix holds badger, the shared library, the static library, the public
headers, and badger-runtime-source.txt. A second install replaces that file.
Linking follows the platform: a soname on Linux, an @rpath install name on
macOS, and badger.dll beside the executable on Windows.
"""
import argparse
from pathlib import Path
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE_FILE = 'badger-runtime-source.txt'
MARKER = '# Tenacious Badger adds this directory to PATH.'


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def run(command, **kwargs):
    completed = subprocess.run(command, check=False, text=True, **kwargs)
    if completed.returncode != 0:
        raise SystemExit(
            f'{command} exited {completed.returncode}\n{completed.stdout or ""}{completed.stderr or ""}')
    return completed


def version_of(source):
    return (Path(source) / 'VERSION').read_text().strip()


def cache_value(build, name):
    for line in (Path(build) / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(f'{name}:') or line.startswith(f'{name}='):
            return line.split('=', 1)[1]
    return ''


def cmake_install(build, prefix, config):
    run(['cmake', '--install', str(build), '--config', config, '--prefix', str(prefix)])


def install_overwriting(build, prefix, config):
    """Install twice. The runtime-source file is replaced, not left stale."""
    cmake_install(build, prefix, config)
    installed = Path(prefix) / 'bin' / SOURCE_FILE
    source_file = Path(build) / 'bin' / SOURCE_FILE
    expected = source_file.read_text().strip()
    installed.write_text('stale\n')
    # CMake skips a destination that is not older than the source, and a
    # one-second timestamp can make the stale copy look current. Move the
    # source two seconds ahead so the second install replaces it.
    ahead = time.time() + 2
    os.utime(source_file, (ahead, ahead))
    cmake_install(build, prefix, config)
    require(installed.read_text().strip() == expected,
            f'{SOURCE_FILE} was not replaced with the source tree')
    require(Path(expected).is_dir(), f'{SOURCE_FILE} does not name a directory')


def check_layout(prefix, build):
    prefix = Path(prefix)
    system = platform.system()
    executable = prefix / 'bin' / ('badger.exe' if system == 'Windows' else 'badger')
    require(executable.is_file(), f'missing {executable}')
    require(os.access(executable, os.X_OK) or system == 'Windows', f'{executable} is not executable')
    header = prefix / 'include' / 'badger' / 'core.h'
    require(header.is_file(), f'missing {header}')
    require((prefix / 'include' / 'badger' / 'version.h').is_file(), 'missing version.h')
    if system == 'Windows':
        require((prefix / 'bin' / 'badger.dll').is_file(), 'missing badger.dll beside badger.exe')
        require((prefix / 'lib' / 'badger.lib').is_file(), 'missing the import library')
        require((prefix / 'lib' / 'badger_static.lib').is_file(), 'missing the static library')
    else:
        static = prefix / 'lib' / 'libbadger_static.a'
        require(static.is_file(), f'missing {static}')
        if system == 'Darwin':
            require((prefix / 'lib' / 'libbadger.dylib').exists(), 'missing libbadger.dylib')
        else:
            major = version_of(build_source(build)).split('.')[0]
            require((prefix / 'lib' / 'libbadger.so').is_symlink(), 'libbadger.so is not a soname link')
            require((prefix / 'lib' / f'libbadger.so.{major}').exists(),
                    f'missing libbadger.so.{major}')
    return executable


def build_source(build):
    """The engine source, named by the file the build tree writes."""
    return (Path(build) / 'bin' / SOURCE_FILE).read_text().strip()


def check_application(executable, source):
    completed = run([str(executable), 'version'], capture_output=True,
                    env={**os.environ, 'NO_COLOR': '1'})
    version = version_of(source)
    require(completed.stdout.startswith(f'badger {version}'),
            f'badger version printed {completed.stdout!r}')


def load_shared(prefix):
    import ctypes
    system = platform.system()
    if system == 'Windows':
        path = Path(prefix) / 'bin' / 'badger.dll'
    elif system == 'Darwin':
        path = Path(prefix) / 'lib' / 'libbadger.dylib'
    else:
        path = Path(prefix) / 'lib' / 'libbadger.so'
    library = ctypes.CDLL(str(path.resolve()))
    return library


def release_shared(library):
    """Drop a Windows load of badger.dll so the temp prefix can be removed."""
    if platform.system() != 'Windows':
        return
    import ctypes
    ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(library._handle))


def check_assertions(prefix, expect):
    library = load_shared(prefix)
    try:
        library.tb_assert_library_enabled.argtypes = []
        library.tb_assert_library_enabled.restype = ctypes_bool()
        enabled = bool(library.tb_assert_library_enabled())
        require(enabled == expect,
                f'tb_assert_library_enabled() is {enabled}, expected {expect}')
    finally:
        release_shared(library)


def ctypes_bool():
    import ctypes
    return ctypes.c_bool


def readelf(path):
    completed = run(['readelf', '-d', str(path)], capture_output=True)
    return completed.stdout


def elf_values(text, tag):
    values = []
    for line in text.splitlines():
        if f'({tag})' in line and '[' in line:
            values.append(line.split('[', 1)[1].split(']', 1)[0])
    return values


def check_linux(prefix, executable, consumers):
    major = version_of(build_source_from_prefix(prefix)).split('.')[0]
    library = Path(prefix) / 'lib' / f'libbadger.so.{major}'
    soname = elf_values(readelf(library), 'SONAME')
    require(soname == [f'libbadger.so.{major}'], f'soname is {soname}')
    needed = elf_values(readelf(executable), 'NEEDED')
    require(f'libbadger.so.{major}' in needed, f'badger NEEDED is {needed}')
    require(not any(item.startswith('/') for item in needed),
            f'badger records an absolute library: {needed}')
    search = ' '.join(elf_values(readelf(executable), 'RPATH') + elf_values(readelf(executable), 'RUNPATH'))
    require('$ORIGIN/lib' in search and '$ORIGIN/../lib' in search,
            f'badger runpath is {search!r}')
    static_needed = elf_values(readelf(consumers['static']), 'NEEDED')
    require(not any('badger' in item for item in static_needed),
            f'static consumer NEEDED is {static_needed}')
    shared_needed = elf_values(readelf(consumers['shared']), 'NEEDED')
    require(f'libbadger.so.{major}' in shared_needed,
            f'shared consumer NEEDED is {shared_needed}')


def build_source_from_prefix(prefix):
    return (Path(prefix) / 'bin' / SOURCE_FILE).read_text().strip()


def otool(path, mode):
    completed = run(['otool', mode, str(path)], capture_output=True)
    return completed.stdout


def rpaths_of(path):
    lines = otool(path, '-l').splitlines()
    found = []
    for index, line in enumerate(lines):
        if 'cmd LC_RPATH' not in line:
            continue
        for follow in lines[index:index + 6]:
            stripped = follow.strip()
            if stripped.startswith('path '):
                found.append(stripped.split(' ', 1)[1].split(' (', 1)[0])
    return found


def check_macos(prefix, executable, consumers):
    identity = otool(Path(prefix) / 'lib' / 'libbadger.dylib', '-D')
    require('@rpath/libbadger.0.dylib' in identity, f'install name is {identity!r}')
    loads = otool(executable, '-L')
    require('@rpath/libbadger.0.dylib' in loads, f'badger loads {loads!r}')
    search = rpaths_of(executable)
    require('@executable_path/../lib' in search and '@executable_path/lib' in search,
            f'badger rpaths are {search}')
    require('libbadger' not in otool(consumers['static'], '-L'),
            'static consumer loads libbadger')
    require('@rpath/libbadger.0.dylib' in otool(consumers['shared'], '-L'),
            'shared consumer does not load @rpath/libbadger.0.dylib')


def dumpbin_dependents(path):
    dumpbin = shutil.which('dumpbin')
    if dumpbin is None:
        return None
    completed = run([dumpbin, '/nologo', '/dependents', str(path)], capture_output=True)
    return completed.stdout.lower()


def imports_badger(path):
    listed = dumpbin_dependents(path)
    if listed is not None:
        return 'badger.dll' in listed
    return b'badger.dll' in Path(path).read_bytes()


def check_windows(executable, consumers):
    require(imports_badger(executable), 'badger.exe does not import badger.dll')
    require(not imports_badger(consumers['static']), 'static consumer imports badger.dll')
    require(imports_badger(consumers['shared']), 'shared consumer does not import badger.dll')


def generator_arguments(build):
    """The consumer uses the engine build's generator and C compiler.

    On Windows a Ninja build is MSVC. Git Bash also has MinGW on PATH, and
    linking an MSVC static library with that linker fails for a Debug build.
    """
    arguments = []
    generator = cache_value(build, 'CMAKE_GENERATOR')
    if generator:
        arguments += ['-G', generator]
    platform_name = cache_value(build, 'CMAKE_GENERATOR_PLATFORM')
    if platform_name:
        arguments += ['-A', platform_name]
    toolset = cache_value(build, 'CMAKE_GENERATOR_TOOLSET')
    if toolset:
        arguments += ['-T', toolset]
    compiler = cache_value(build, 'CMAKE_C_COMPILER')
    if compiler and not generator.startswith('Visual Studio'):
        arguments.append(f'-DCMAKE_C_COMPILER={compiler}')
    return arguments


def find_program(build, name, config):
    suffix = '.exe' if platform.system() == 'Windows' else ''
    matches = [path for path in Path(build).rglob(name + suffix)
               if path.is_file() and 'CMakeFiles' not in path.parts]
    preferred = [path for path in matches if path.parent.name.lower() == config.lower()]
    require(matches, f'{name} was not built')
    return (preferred or matches)[0]


def build_consumers(prefix, config, engine_build):
    system = platform.system()
    scratch = None
    if system == 'Windows':
        scratch = Path.home() / '.cache/tenacious-badger/install-checks'
        scratch.mkdir(parents=True, exist_ok=True)
    programs = {}
    with tempfile.TemporaryDirectory(prefix='tb-install-consumer-', dir=scratch) as temporary:
        root = Path(temporary)
        for name in ('static', 'shared'):
            build = root / name
            command = ['cmake', '-S', str(ROOT / 'tests' / 'consumers' / name), '-B', str(build),
                       f'-DCMAKE_PREFIX_PATH={prefix}', *generator_arguments(engine_build)]
            if system == 'Windows':
                command.append(f'-DTB_PREFIX={prefix}')
            else:
                command.append(f'-DCMAKE_BUILD_TYPE={config}')
            run(command)
            run(['cmake', '--build', str(build), '--config', config, '--parallel'])
            run(['ctest', '--test-dir', str(build), '-C', config,
                 '--output-on-failure', '--no-tests=error'])
            programs[name] = find_program(build, f'{name}_consumer', config)
        # Copy the programs out of the temporary directory before it is removed.
        kept = Path(tempfile.mkdtemp(prefix='tb-install-programs-', dir=scratch))
        stored = {}
        for name, path in programs.items():
            destination = kept / path.name
            shutil.copy2(path, destination)
            stored[name] = destination
        return stored


def check_links(prefix, executable, config, engine_build):
    consumers = build_consumers(prefix, config, engine_build)
    system = platform.system()
    if system == 'Linux':
        check_linux(prefix, executable, consumers)
    elif system == 'Darwin':
        check_macos(prefix, executable, consumers)
    else:
        check_windows(executable, consumers)
    shutil.rmtree(consumers['static'].parent, ignore_errors=True)


def check_projects(executable, config, engine):
    """A project that badger makes is built, tested and run as it is by the
    installed badger, with the engine installed in a directory."""
    os.environ['BADGER_ENGINE'] = str(Path(engine).resolve())
    system = platform.system()
    scratch = Path.home() / '.cache/tenacious-badger/install-checks' if system == 'Windows' else None
    drawn = ['--renderer=null', '--frames=3', '--display.window_mode=windowed']
    kinds = {
        'Made-App': (['--type', 'app'], drawn, ''),
        'Bare-App': (['--type', 'app', '--no-scaffold'], drawn, ''),
        'Made-Game': (['--type', 'game'], drawn, ''),
        'Bare-Game': (['--type', 'game', '--no-scaffold'], drawn, ''),
        'Made-Tool': (['--type', 'tool'], ['Seattle'], 'Hello, Seattle!'),
        'Bare-Tool': (['--type', 'tool', '--no-scaffold'], ['Seattle'], 'Hello, Seattle!'),
    }
    with tempfile.TemporaryDirectory(prefix='tb-install-projects-', dir=scratch) as temporary:
        for name, (options, arguments, expected) in kinds.items():
            run([str(executable), 'new', '--name', name, '--vcs', 'none', '--yes', *options],
                cwd=temporary)
            project = Path(temporary) / name
            release = ['--release'] if config == 'Release' else []
            built = run([str(executable), 'build', *release], cwd=project, capture_output=True)
            program = Path(built.stdout.strip())
            require(program.is_file(), f'{name} was not built as {program}')
            run([str(executable), 'test', *release], cwd=project)
            if name.startswith('Made') and config == 'Release':
                # It unpacks what it made, and runs that.
                packaged = run([str(executable), 'package'], cwd=project, capture_output=True)
                require(Path(packaged.stdout.strip()).is_file(), f'{name} was not packaged')
            if system == 'Linux' and arguments is drawn and not (
                    os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):
                print(f'{name} was built and tested, and not run: there is no display')
                continue
            completed = run([str(executable), 'run', *release, '--args', *arguments],
                            cwd=project, capture_output=True, timeout=600)
            require(expected in completed.stdout, f'{name} printed {completed.stdout!r}')


def verify(prefix, build, source, config, expect_asserts):
    install_overwriting(build, prefix, config)
    executable = check_layout(prefix, build)
    check_application(executable, source)
    if expect_asserts is not None:
        check_assertions(prefix, expect_asserts)
    check_links(prefix, executable, config, build)
    check_projects(executable, config, prefix)


def self_test():
    """The PATH snippet is written once and a login shell honors it."""
    shell = shutil.which('sh')
    require(shell is not None, 'sh is required to test the PATH snippet')
    script = ROOT / 'scripts' / 'install-unix-path.sh'
    bin_dir = '/opt/tenacious-badger-test/bin'
    with tempfile.TemporaryDirectory(prefix='tb-install-path-') as temporary:
        home = Path(temporary)
        environment = {**os.environ, 'HOME': str(home), 'SHELL': '/bin/zsh'}
        run([shell, str(script), bin_dir], env=environment)
        run([shell, str(script), bin_dir], env=environment)
        for name in ('.zprofile', '.zshrc'):
            text = (home / name).read_text()
            require(text.count(MARKER) == 1, f'{name} recorded the PATH snippet {text.count(MARKER)} times')
            require(bin_dir in text, f'{name} does not name the bin directory')
        bash_home = home / 'bash'
        bash_home.mkdir()
        environment = {**os.environ, 'HOME': str(bash_home), 'SHELL': '/bin/bash', 'PATH': '/usr/bin:/bin'}
        run([shell, str(script), bin_dir], env=environment)
        completed = run([shell, '-lc', 'printf %s "$PATH"'], env=environment, capture_output=True)
        require(bin_dir in completed.stdout.split(':'),
                f'login shell PATH is {completed.stdout!r}')
        run([shell, str(script), bin_dir], env=environment)
        require((bash_home / '.profile').read_text().count(MARKER) == 1,
                'bash profile recorded the PATH snippet more than once')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true')
    parser.add_argument('--build', type=Path)
    parser.add_argument('--prefix', type=Path)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--config', choices=['Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel'])
    parser.add_argument('--expect-asserts', choices=['true', 'false'])
    arguments = parser.parse_args()
    if arguments.self_test:
        self_test()
        return
    require(arguments.build is not None and arguments.source is not None and arguments.config,
            '--build, --source and --config are required')
    expect = None if arguments.expect_asserts is None else arguments.expect_asserts == 'true'
    if arguments.prefix is None:
        with tempfile.TemporaryDirectory(prefix='tb-install-', ignore_cleanup_errors=True) as temporary:
            verify(Path(temporary), arguments.build, arguments.source, arguments.config, expect)
        return
    verify(arguments.prefix, arguments.build, arguments.source, arguments.config, expect)


if __name__ == '__main__':
    main()
