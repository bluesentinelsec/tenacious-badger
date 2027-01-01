"""Make, run, test and package projects in C++ with `badger`, as a user would.

    python badger_cpp_project_test.py <cmake> <build> <configuration> <work directory>

The build is installed in the work directory first. A command-line tool and a game are made
in C++, pass the tests they are written with, and are packaged as programs that need no
library of the compiler's. A file in C may lie among those in C++, and a project that is
not told of C++ says so when it meets a file of it.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

cmake, build, configuration, work = sys.argv[1], *map(str, sys.argv[2:4]), Path(sys.argv[4])
prefix = work / 'prefix'
projects = work / 'projects'
shutil.rmtree(projects, ignore_errors=True)
projects.mkdir(parents=True)
subprocess.run([cmake, '--install', build, '--config', configuration, '--prefix', str(prefix)],
               check=True, stdout=subprocess.DEVNULL)
badger = prefix / 'bin' / ('badger.exe' if os.name == 'nt' else 'badger')
environment = dict(os.environ, NO_COLOR='1')
environment['PATH'] = os.pathsep.join([str(Path(cmake).parent), environment.get('PATH', '')])
# The engine that was installed, compiled already, in place of one that is fetched.
environment['BADGER_ENGINE'] = str(prefix)


def run(directory, *arguments, extra=None):
    result = subprocess.run([str(badger), *arguments], cwd=directory, capture_output=True,
                            stdin=subprocess.DEVNULL, env={**environment, **(extra or {})},
                            timeout=600)
    return (result.returncode, result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n'),
            result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n'))


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def make(name, *options):
    status, out, err = run(projects, 'new', '--name', name, '--vcs', 'none', '--yes', *options)
    expect(status == 0, 'made', out, err)
    # Without one, packaging it warns.
    (projects / name / 'LICENSE').write_text('Free to use.\n')
    return projects / name


# A tool: run, tested and packaged. What it is linked to is on every machine.
tool = make('Word-Count', '--language', 'cpp', '--type', 'tool')
status, out, err = run(tool, 'run', '--args', 'Ann Lee')
expect(status == 0 and out == 'Hello, Ann Lee!\n', 'run', out, err)
expect('warning' not in err, 'no warning of a new project', err)
status, out, err = run(tool, 'test')
expect(status == 0 and 'greeting.greets_a_name' in out and '100% tests passed' in out, 'tested',
       out, err)
status, out, err = run(tool, 'package')
expect(status == 0 and 'warning' not in err and Path(out.strip()).is_file(),
       'packaged, needing no library of the compiler\'s', out, err)

# C among it, found as the rest is.
time.sleep(1.1)
(tool / 'src' / 'hail.c').write_text(
    'const char *hail(void);\nconst char *hail(void)\n{\n    return "Hail, ";\n}\n')
greeting = tool / 'src' / 'greeting' / 'greeting.cpp'
text = greeting.read_text(encoding='utf-8')
greeting.write_text(text.replace('"Hello, "', 'hail()').replace(
    'std::string greeting', 'extern "C" const char *hail(void);\n\nstd::string greeting', 1),
    encoding='utf-8', newline='\n')
status, out, err = run(tool, 'run', '--args', 'Ann')
expect(status == 0 and out == 'Hail, Ann!\n', 'C and C++ in one program', out, err)

# A compiler that is not there is named, where the environment names it.
if os.name != 'nt':
    status, out, err = run(tool, 'build', extra={'CXX': 'no-such-compiler'})
    expect(status == 1 and 'no C++ compiler was found (no-such-compiler)' in err, 'no compiler',
           out, err)

# A program starts in one place.
(tool / 'src' / 'main.c').write_text('int main(void)\n{\n    return 0;\n}\n')
status, out, err = run(tool, 'build')
expect(status == 1 and 'both main.c and main.cpp' in err, 'two entry points', out, err)
(tool / 'src' / 'main.c').unlink()

# A project in C says what to write before C++ is built in it, and then builds it.
plain = make('Plain-Count', '--type', 'tool', '--no-scaffold')
(plain / 'src' / 'extra.cpp').write_text('int extra();\nint extra()\n{\n    return 1;\n}\n')
status, out, err = run(plain, 'build')
# CMake breaks its lines where they are long.
said = ' '.join(err.split())
expect(status == 1 and 'extra.cpp is C++' in said and 'LANGUAGES C CXX' in said, 'C++ in C', out,
       err)
listing = plain / 'CMakeLists.txt'
listing.write_text(listing.read_text(encoding='utf-8').replace('LANGUAGES C)', 'LANGUAGES C CXX)'),
                   encoding='utf-8', newline='\n')
status, out, err = run(plain, 'run', '--args', 'Ann')
expect(status == 0 and out == 'Hello, Ann!\n', 'C++ in a project in C', out, err)

# A game, with its example and without: its tests pass, and it answers from its archive.
game = make('Star-Road', '--language', 'c++', '--type', 'game')
status, out, err = run(game, 'test')
expect(status == 0 and 'player.stops_at_the_side_of_the_screen' in out and 'warning' not in err,
       'a game is tested', out, err)
status, out, err = run(game, 'package')
expect(status == 0 and 'it runs from its archive' in err, 'a game is packaged', out, err)
bare = make('Bare-Road', '--language', 'cpp', '--type', 'game', '--no-scaffold')
status, out, err = run(bare, 'build')
expect(status == 0 and Path(out.strip()).is_file(), 'a bare game', out, err)

# A desktop application, whose window is tested with none on the screen.
for name, options, named in [('Word-Pad', [], 'window.counts_the_words_that_are_typed'),
                             ('Bare-Pad', ['--no-scaffold'], 'window.greets')]:
    application = make(name, '--language', 'cpp', *options)
    status, out, err = run(application, 'test')
    expect(status == 0 and named in out and 'warning' not in err, name, out, err)
print('badger made, tested and packaged projects in C++, and said what was wrong with one.')
