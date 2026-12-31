"""Make, build, run and test a project in C with `badger`, as a user would.

    python badger_project_test.py <cmake> <build> <configuration> <work directory>

The build is installed in the work directory first, and is the engine the project is
built with (badger_engine_test.py has a project fetch one). Then a command-line tool is made and
built, its program's path is what `badger build` writes, and it is run with
arguments and gives its exit code. A change of its source, and a file added to
it, are in the next run; an error of the compiler's is shown and stops the run;
a test that fails fails `badger test`. What is wrong before a build is said.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
from xml.etree import ElementTree

cmake, build, configuration, work = sys.argv[1], *map(str, sys.argv[2:4]), Path(sys.argv[4])
prefix = work / 'prefix'
projects = work / 'projects'
shutil.rmtree(projects, ignore_errors=True)
projects.mkdir(parents=True)
subprocess.run([cmake, '--install', build, '--config', configuration, '--prefix', str(prefix)],
               check=True, stdout=subprocess.DEVNULL)
suffix = '.exe' if os.name == 'nt' else ''
badger = prefix / 'bin' / f'badger{suffix}'
environment = dict(os.environ, NO_COLOR='1')
# CMake is found as this test was given it.
environment['PATH'] = os.pathsep.join([str(Path(cmake).parent), environment.get('PATH', '')])
# The engine that was installed, compiled already, in place of one that is fetched.
environment['BADGER_ENGINE'] = str(prefix)


def run(directory, *arguments, program=badger, extra=None):
    result = subprocess.run([str(program), *arguments], cwd=directory, capture_output=True,
                            stdin=subprocess.DEVNULL, env={**environment, **(extra or {})},
                            timeout=600)
    out = result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n')
    err = result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n')
    return result.returncode, out, err


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def edit(path, old, new):
    # The make that macOS has compares times in whole seconds, and would take a
    # file edited in the second it was compiled in as built.
    time.sleep(1.1)
    text = path.read_text(encoding='utf-8')
    expect(old in text, f'{path} holds {old}')
    path.write_text(text.replace(old, new), encoding='utf-8', newline='\n')


status, out, err = run(projects, 'new', '--name', 'Word Count', '--type', 'tool', '--vcs', 'none',
                       '--yes')
expect(status == 0, 'made', out, err)
project = projects / 'Word-Count'

# Built: its path is all that standard output has.
status, out, err = run(project, 'build')
program = Path(out.strip())
expect(status == 0 and program.is_file() and program.is_absolute()
       and program.name == f'Word-Count{suffix}', 'built', out, err)
expect(err == 'Building Word-Count 0.1.0 (Debug)\n', 'what a build says', err)

# Run, with its arguments and its exit code.
status, out, err = run(project, 'run', '--args', 'Ann Lee')
expect(status == 0 and out == 'Hello, Ann Lee!\n', 'run', out, err)
status, out, err = run(project, 'run')
expect(status == 2 and 'required: NAME' in err, "its exit code is the program's", out, err)

# What changed is built before it runs, and a new file is found.
greeting = project / 'src' / 'greeting' / 'greeting.c'
(project / 'src' / 'words').mkdir()
(project / 'src' / 'words' / 'words.c').write_text(
    'const char *words_hail(void);\nconst char *words_hail(void)\n{\n    return "Hail";\n}\n')
edit(greeting, '"Hello, %s!", name', '"%s, %s!", words_hail(), name')
edit(greeting, '#include "badger/fmt.h"', '#include "badger/fmt.h"\n\nconst char *words_hail(void);')
status, out, err = run(project, 'run', '--args', 'Ann')
expect(status == 0 and out == 'Hail, Ann!\n', 'a change is in the next run', out, err)

# Its tests: the change breaks them, and a name chooses among them.
status, out, err = run(project, 'test')
expect(status == 1 and 'greeting.greets_a_name' in out and 'Hello, Seattle!' in out,
       'a failing test fails, and says why', out, err)
status, out, err = run(project, 'test', '--run', 'no.such*test')
expect(status == 1, 'no test of that name', out, err)
status, out, err = run(project, 'test', '--list')
names = ['greeting.greets_a_name', 'greeting.cuts_a_name_that_does_not_fit']
expect(status == 0 and sorted(out.split()) == sorted(names), 'the names of the tests', out, err)
status, out, err = run(project, 'test', '--list', '--skip', 'cuts')
expect(status == 0 and out.split() == names[:1], 'all but one', out, err)
status, out, err = run(project, 'test', '--list', '--run', 'greets', '--exact')
expect(status == 1 and out == '' and 'no test has such a name' in err, 'part of a name', out, err)
status, out, err = run(project, 'test', '--list', '--run', names[1], '--exact')
expect(status == 0 and out.split() == names[1:], 'a whole name', out, err)

# Only what failed, until it passes; at the first failure, nothing more; and a report.
edit(greeting, '"%s, %s!", words_hail(), name', '"Hello, %s?", name')
status, out, err = run(project, 'test')
expect(status == 1, 'one of the two fails', out, err)
status, out, err = run(project, 'test', '--failed', '--junit', 'out/tests.xml')
expect(status == 1 and names[0] in out and names[1] not in out, 'what failed', out, err)
report = ElementTree.parse(project / 'out/tests.xml').getroot()
expect([case.get('name') for case in report.iter('testcase')] == names[:1]
       and report.get('failures') == '1', 'the report', out, err)
status, out, err = run(project, 'test', '--fail-fast', '--jobs', '1', '--repeat', '3')
expect(status == 1, 'the first failure', out, err)
edit(greeting, '"Hello, %s?", name', '"Hello, %s!", name')
status, out, err = run(project, 'test', '--run', 'greeting.greets')
expect(status == 0 and 'greets_a_name' in out and 'cuts_a_name' not in out, 'one test', out, err)
status, out, err = run(project, 'test')
expect(status == 0 and '100% tests passed' in out, 'every test', out, err)
status, out, err = run(project, 'test', '--failed')
expect(status == 0 and out == '' and 'No test failed' in err, 'nothing failed last', out, err)
status, out, err = run(project, 'test', '--repeat', '3', '--run', names[0], '--exact')
expect(status == 0 and out.count('Passed') == 3, 'one test three times', out, err)

# An error of the compiler's is shown, and nothing older is run.
edit(greeting, 'void greeting_write', 'not_a_type greeting_write')
status, out, err = run(project, 'run', '--args', 'Ann')
expect(status == 1 and out == '' and 'greeting.c' in err and 'building failed' in err,
       'a compile error', out, err)
edit(greeting, 'not_a_type greeting_write', 'void greeting_write')

# Its icon, name and version are the manifest's, as Explorer shows them; the
# icon is a picture of the project's, and one that is missing is said.
def describe(**fields):
    path = project / 'project.json'
    described = json.loads(path.read_text(encoding='utf-8'))
    path.write_text(json.dumps({**described, **fields}), encoding='utf-8')


if os.name == 'nt':
    describe(name='Count "Words"', project_version='1.2.3-beta.1', copyright='© Ann Lee',
             icon='/Game/badger icon.png')
    status, out, err = run(project, 'build')
    expect(status == 1 and "the manifest's icon is not there" in err, 'no icon', out, err)
    shutil.copy(prefix / 'lib/cmake/TenaciousBadger/badger_project.png',
                project / 'badger icon.png')
    status, out, err = run(project, 'build')
    expect(status == 0, 'built with its icon', out, err)
    command = ('[Console]::OutputEncoding = [Text.Encoding]::UTF8; '
               '$i = (Get-Item -LiteralPath $env:TB_PROGRAM).VersionInfo; '
               'Add-Type -AssemblyName System.Drawing; '
               '$n = [Drawing.Icon]::ExtractAssociatedIcon($env:TB_PROGRAM).Width; '
               '"$($i.ProductName)|$($i.ProductVersion)|$($i.FileMinorPart)|'
               '$($i.LegalCopyright)|$($i.IsDebug)|$n"')
    shown = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-Command', command],
                           env={**environment, 'TB_PROGRAM': out.strip()}, capture_output=True,
                           timeout=120).stdout.decode('utf-8').strip()
    expect(shown == 'Count "Words"|1.2.3-beta.1|2|© Ann Lee|True|32', 'its properties', shown)
if sys.platform == 'darwin':
    status, out, err = run(project, 'build')
    shown = subprocess.run(['vtool', '-show-build', out.strip()], capture_output=True, text=True,
                           timeout=60).stdout
    expect('minos 13.0' in shown, 'the oldest macOS it runs on', shown)

# Another configuration, and a project that moved, which CMake alone refuses.
moved = projects / 'moved'
project.rename(moved)
status, out, err = run(moved, 'run', '--release', '--args', 'Ann')
expect(status == 0 and out == 'Hello, Ann!\n' and '(Release)' in err, 'a release build', out, err)
status, out, err = run(moved, '--verbose', 'build')
expect(status == 0 and str(moved.resolve()) in str(Path(out.strip().splitlines()[-1]).resolve()),
       'built where it moved to', out, err)

# Another badger builds everything anew, though it is installed where this one was.
tree = next((moved / 'out').glob('debug-*/badger-configured.txt'))
kept = tree.with_name('kept-by-the-same-badger')
kept.write_text('')
status, out, err = run(moved, 'build')
expect(status == 0 and kept.exists(), 'the same badger keeps what it built', out, err)
known = tree.read_text(encoding='utf-8')
version = run(moved, 'version')[1].split()[-1].split('+')[0]
expect(version in known, 'a build knows its badger', version, known)
tree.write_text(known.replace(version, '0.0.1'), encoding='utf-8', newline='\n')
status, out, err = run(moved, 'build')
expect(status == 0 and not kept.exists(), 'another badger builds it anew', out, err)

# What is wrong before a build.
for arguments, status_wanted, said in [
        (['build', '--out', 'elsewhere'], 2, 'for a tool in Ruby'),
        (['build', '--engine', './nowhere'], 1, 'nor a directory that has one'),
        (['build', '--debug', '--release'], 2, 'give one of them'),
        (['run', '--debug', '--release'], 2, 'give one of them'),
        (['test', '--debug', '--release'], 2, 'give one of them'),
        (['test', '--failed', '--run', 'greeting'], 2, 'without --run'),
        (['test', '--exact'], 2, 'give --run too'),
        (['test', '--repeat', '0'], 2, 'repeat'),
        (['package', '--out', 'elsewhere'], 2, 'out'),
        (['test', '--json'], 2, '--json is not implemented')]:
    status, out, err = run(moved, *arguments)
    expect(status == status_wanted and said in err, ' '.join(arguments), status, out, err)
manifest = moved / 'project.json'
whole = json.loads(manifest.read_text(encoding='utf-8'))
manifest.write_text(json.dumps({**whole, 'type': 'plugin'}), encoding='utf-8')
status, out, err = run(moved, 'build')
expect(status == 1 and 'of type "plugin" is not an app, a tool or a library' in err, 'a plugin', out, err)
manifest.write_text(json.dumps(whole), encoding='utf-8')

# A project whose CMakeLists.txt builds something else says so.
listing = (moved / 'CMakeLists.txt').read_text(encoding='utf-8')
(moved / 'CMakeLists.txt').write_text(listing.replace('badger_project()', ''), encoding='utf-8')
shutil.rmtree(moved / 'out')
status, out, err = run(moved, 'build')
expect(status == 1 and 'calls badger_project()' in err, 'no program', out, err)
(moved / 'CMakeLists.txt').write_text(listing, encoding='utf-8')
print('badger built, ran and tested a project in C, and said what was wrong with one.')
