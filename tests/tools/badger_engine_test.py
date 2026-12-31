"""Have projects in C fetch the engine they name, as `badger` and CMake do it.

    python badger_engine_test.py <cmake> <badger> <work directory>

A directory stands for the engine's repository, with an archive of each release. The
engines in them are a few lines, so that they compile in a moment: each has a
badger_project() that builds a program which says the engine's version. The first build
fetches the engine that project.json names, and later ones need no repository. What
`latest` stands for moves on only when `badger upgrade` asks for it, one build may have
another engine than its project, and an engine that is not there is said to be missing,
with the project left as it was.
"""
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile

cmake, badger, work = Path(sys.argv[1]), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
shutil.rmtree(work, ignore_errors=True)
repository, projects = work / 'repository', work / 'projects'
projects.mkdir(parents=True)
environment = dict(os.environ, NO_COLOR='1', BADGER_REPOSITORY=f'file://{repository.as_posix()}')
environment['PATH'] = os.pathsep.join([str(cmake.parent), environment.get('PATH', '')])
environment.pop('BADGER_ENGINE', None)

ENGINE = '''cmake_minimum_required(VERSION 3.25)
project(StandInEngine LANGUAGES C)
file(READ "${PROJECT_SOURCE_DIR}/VERSION" version)
string(STRIP "${version}" version)
set_property(GLOBAL PROPERTY stand_in_version "${version}")
function(badger_project)
    get_property(version GLOBAL PROPERTY stand_in_version)
    file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/said.c" CONTENT
        "#include <stdio.h>\\nint main(void) { return puts(\\"@version@\\") < 0; }\\n" @ONLY)
    add_executable(program "${PROJECT_BINARY_DIR}/said.c")
    set_target_properties(program PROPERTIES OUTPUT_NAME Star-Road
        RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin/$<CONFIG>")
endfunction()
'''


def publish(version, *names):
    """Puts an engine in the repository, under each name that stands for it."""
    for name in names:
        archive = repository / 'archive' / f'{name}.tar.gz'
        archive.parent.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive, 'w:gz') as stream:
            for path, text in [('CMakeLists.txt', ENGINE), ('VERSION', f'{version}\n')]:
                member = tarfile.TarInfo(f'badger/{path}')
                member.size = len(text.encode())
                stream.addfile(member, io.BytesIO(text.encode()))
        raw = repository / 'raw' / name.split('/')[-1] / 'VERSION'
        raw.parent.mkdir(parents=True, exist_ok=True)
        raw.write_text(f'{version}\n')


def run(*arguments, directory=None, extra=None):
    result = subprocess.run([str(badger), *arguments], cwd=directory or project,
                            capture_output=True, stdin=subprocess.DEVNULL,
                            env={**environment, **(extra or {})}, timeout=300)
    return (result.returncode, result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n'),
            result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n'))


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def expect_runs(version, *arguments, extra=None):
    status, out, err = run('run', *arguments, extra=extra)
    expect(status == 0 and out == f'{version}\n', f'run with {version}: {arguments}', out, err)
    return err


def named():
    return json.loads((project / 'project.json').read_text(encoding='utf-8'))['engine']


project = projects / 'Star-Road'
publish('0.14.0', 'refs/tags/v0.14.0', 'refs/heads/latest')
status, out, err = run('new', '--name', 'Star Road', '--vcs', 'none', '--yes', directory=projects)
expect(status == 0 and named() == 'latest', 'a new project names the newest', out, err)

# Fetched once, and kept while a newer one is released and there is no network.
expect('Fetching badger latest' in expect_runs('0.14.0'), 'it says that it fetches')
publish('0.15.0', 'refs/tags/v0.15.0', 'refs/heads/latest')
nowhere = {'BADGER_REPOSITORY': 'file:///nowhere'}
expect('Fetching' not in expect_runs('0.14.0', extra=nowhere), 'it is fetched once')
expect_runs('0.14.0', '--release', extra=nowhere)

# Upgraded when asked, by name, and then there is nothing to do.
status, out, err = run('upgrade')
expect(status == 0 and '0.15.0 from its next build on, in place of 0.14.0' in err, 'upgraded', err)
expect_runs('0.15.0')
status, out, err = run('upgrade')
expect(status == 0 and 'built with badger 0.15.0 already' in err and named() == 'latest',
       'the newest already', err)

# A release is named in the manifest, whose other text stays, and is upgraded there.
manifest = project / 'project.json'
manifest.write_text(manifest.read_text(encoding='utf-8').replace('"engine": "latest"',
                                                                 '"engine":   "latest"'),
                    encoding='utf-8', newline='\n')
before = manifest.read_text(encoding='utf-8')
status, out, err = run('upgrade', '--engine', '0.14.0')
expect(status == 0 and manifest.read_text(encoding='utf-8')
       == before.replace('"engine":   "latest"', '"engine":   "0.14.0"'), 'a release', err)
expect_runs('0.14.0')
status, out, err = run('upgrade')
expect(status == 0 and named() == '0.15.0', 'a release is moved to the newest', err)

# One build with another engine leaves the project, and what it built, as they were.
expect_runs('0.15.0')
expect_runs('0.14.0', '--engine', '0.14.0')
expect_runs('0.14.0', extra={'BADGER_ENGINE': '0.14.0'})
expect_runs('0.15.0', extra=nowhere)
expect(named() == '0.15.0', 'the project names its own')

# A copy of the engine, whose change is in the next build; and the project's own is kept
# from an upgrade that has nothing to go by.
copy = work / 'copy'
copy.mkdir()
(copy / 'CMakeLists.txt').write_text(ENGINE, newline='\n')
(copy / 'VERSION').write_text('0.0.7\n')
expect_runs('0.0.7', '--engine', str(copy))
status, out, err = run('upgrade', '--engine', '../../copy')
expect(status == 0 and named() == '../../copy', 'a directory', err)
expect_runs('0.0.7')
(copy / 'VERSION').write_text('0.0.8\n')
expect_runs('0.0.8')
status, out, err = run('upgrade')
expect(status == 1 and 'which has no newer one' in err, 'a directory has no newest', err)
status, out, err = run('upgrade', '--engine', 'latest')
expect(status == 0 and (copy / 'VERSION').is_file(), "the user's own copy is kept", err)

# What is not there is said, and changes nothing.
before = manifest.read_text(encoding='utf-8')
for arguments, extra, said in [
        (['upgrade', '--engine', '9.9.9'], {}, 'v9.9.9'),
        (['upgrade', '--engine', 'newest'], {}, 'is not a version of badger'),
        (['upgrade', '--engine', '../nowhere'], {}, 'is not a directory'),
        (['upgrade'], nowhere, 'could not be fetched'),
        (['build', '--engine', '9.9.9'], {}, 'badger 9.9.9 could not be fetched'),
        (['build', '--engine', 'newest'], {}, 'which is no release')]:
    status, out, err = run(*arguments, extra=extra)
    expect(status == 1 and said in ' '.join(err.split()), ' '.join(arguments), err)
    expect(manifest.read_text(encoding='utf-8') == before, 'the manifest is as it was')

# An engine from before projects says so.
publish('0.13.0', 'refs/tags/v0.13.0')
archive = repository / 'archive/refs/tags/v0.13.0.tar.gz'
with tarfile.open(archive, 'w:gz') as stream:
    text = b'cmake_minimum_required(VERSION 3.25)\nproject(Old LANGUAGES C)\n'
    member = tarfile.TarInfo('badger/CMakeLists.txt')
    member.size = len(text)
    stream.addfile(member, io.BytesIO(text))
status, out, err = run('build', '--engine', '0.13.0')
expect(status == 1 and 'too old to build a project' in err, 'too old', err)

# A tool in Ruby is run by badger itself.
status, out, err = run('new', '--name', 'Word Count', '--type', 'tool', '--language', 'ruby',
                       '--vcs', 'none', '--yes', directory=projects)
expect(status == 0, 'a tool in Ruby', out, err)
for arguments, wanted in [(['upgrade'], 1), (['test', '--engine', '0.14.0'], 2)]:
    status, out, err = run(*arguments, directory=projects / 'Word-Count')
    expect(status == wanted and 'the badger you have' in err, ' '.join(arguments), err)
print('projects fetched the engines they name, kept them, and moved when asked.')
