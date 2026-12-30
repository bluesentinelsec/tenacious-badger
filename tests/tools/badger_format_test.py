"""Format tool projects with `badger format`, as gofmt formats Go.

    python badger_format_test.py <badger>

What `badger new` writes is formatted already, with the examples and
without them. A file that is not formatted is listed by --check (-c) and
shown by --diff (-d), both of which change nothing and exit 1; `badger
format` formats it in place and lists it, and `badger fmt` is the same
command. What the
formatter cannot fix is reported as file:line:column: error: message [rule],
and exits 1. Hidden directories, those beginning with _, and out/ are left
alone, -C formats a project elsewhere, and a directory with no project exits
1.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

badger = sys.argv[1]
# A tool in Ruby, which this tests; a project is in C unless it says otherwise.
RUBY = ('--language', 'ruby')


def run(directory, *arguments):
    result = subprocess.run([badger, *arguments], cwd=directory, stdin=subprocess.DEVNULL,
                            capture_output=True, timeout=120)
    out = result.stdout.decode('utf-8').replace('\r\n', '\n')
    err = result.stderr.decode('utf-8').replace('\r\n', '\n')
    return result.returncode, out, err


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def make_tool(root, name, *extra):
    status, out, err = run(root, 'new', *RUBY, '--name', name, '--vcs', 'none', '--yes', *extra)
    expect(status == 0, f'making {name}: status {status}', out + err)
    return root / name.replace(' ', '-')


UNFORMATTED = "def area width, height\nreturn width * height unless width == 0\nend\n"
FORMATTED = "def area(width, height)\n  if !(width == 0)\n    return width * height\n  end\nend\n"

with tempfile.TemporaryDirectory(prefix='tb-badger-format-') as temporary:
    root = Path(temporary)

    # What badger new writes is formatted, examples and all.
    for name, extra in [('Weather Report', ()), ('Plain', ('--no-scaffold',))]:
        project = make_tool(root, name, *extra)
        status, out, err = run(project, 'format', '--check')
        expect(status == 0 and out == '' and err == '',
               f'{name}, as badger new writes it, is formatted: status {status}', out + err)

    project = root / 'Weather-Report'
    area = project / 'lib' / 'area.rb'
    area.write_text(UNFORMATTED, encoding='utf-8')
    hidden = project / '.badger' / 'cache.rb'
    hidden.parent.mkdir(exist_ok=True)
    hidden.write_text(UNFORMATTED, encoding='utf-8')
    built = project / 'out' / 'built.rb'
    built.parent.mkdir(exist_ok=True)
    built.write_text(UNFORMATTED, encoding='utf-8')
    scratch = project / '_scratch' / 'try.rb'
    scratch.parent.mkdir(exist_ok=True)
    scratch.write_text(UNFORMATTED, encoding='utf-8')

    # --check lists it, changes nothing, and exits 1.
    status, out, err = run(project, 'format', '--check')
    expect(status == 1 and out == 'lib/area.rb\n', f'--check: status {status}', out + err)
    expect(area.read_text(encoding='utf-8') == UNFORMATTED, '--check changes nothing')

    # --diff shows how, as a unified diff, and changes nothing.
    status, out, err = run(project, 'format', '--diff')
    expect(status == 1, f'--diff: status {status}', out + err)
    expect(out.startswith('--- a/lib/area.rb\n+++ b/lib/area.rb\n@@ '), 'the diff', out)
    expect('-def area width, height\n' in out and '+def area(width, height)\n' in out,
           'the diff shows the change', out)
    expect(area.read_text(encoding='utf-8') == UNFORMATTED, '--diff changes nothing')

    # From elsewhere with -C, with its other name, it formats in place and lists the file.
    status, out, err = run(root, '-C', str(project), 'fmt')
    expect(status == 0 and out == 'lib/area.rb\n' and err == '', f'fmt: status {status}',
           out + err)
    expect(area.read_text(encoding='utf-8') == FORMATTED, 'the file is formatted',
           area.read_text(encoding='utf-8'))
    status, out, err = run(project, 'format')
    expect(status == 0 and out == '', 'formatted, there is nothing left to do', out + err)
    expect(hidden.read_text(encoding='utf-8') == UNFORMATTED, 'hidden directories are left alone')
    expect(built.read_text(encoding='utf-8') == UNFORMATTED, 'out/ is left alone')
    expect(scratch.read_text(encoding='utf-8') == UNFORMATTED, '_scratch/ is left alone')

    # What the formatter cannot fix is reported, in the one shape, and exits 1.
    risky = project / 'lib' / 'risky.rb'
    risky.write_text('value = risky rescue nil\n', encoding='utf-8')
    status, out, err = run(project, 'fmt', '-c')
    expect(status == 1, f'a diagnostic: status {status}', out + err)
    expect('lib/risky.rb:1:15: error: no rescue modifier: write begin, rescue SpecificError => '
           'error and end [modifier]\n' in err, 'the diagnostic', err)
    risky.unlink()

    # A file that does not parse is reported and left as it is.
    broken = project / 'lib' / 'broken.rb'
    broken.write_text('def broken\n  x = (1 +\nend\n', encoding='utf-8')
    status, out, err = run(project, 'format')
    expect(status == 1 and 'lib/broken.rb:' in err and '[syntax-error]' in err,
           f'a syntax error: status {status}', out + err)
    expect(broken.read_text(encoding='utf-8') == 'def broken\n  x = (1 +\nend\n',
           'a file that does not parse is left as it is')
    broken.unlink()

    # An option format does not have is a usage error.
    status, out, err = run(project, 'format', '--frobnicate')
    expect(status == 2, f'an unknown option: status {status}', out + err)

    # A directory with no project cannot be formatted.
    empty = root / 'empty'
    empty.mkdir()
    status, out, err = run(empty, 'format')
    expect(status == 1 and 'no project here' in err, f'no project: status {status}', out + err)

print('badger format formatted tool projects, and reported what it could not fix.')
