"""Run `badger new` as a user would, without a terminal, and check what it made.

    python badger_new_test.py <badger> <source tree>

The project it makes must be a version 2 manifest of a tool granted the
console, in decision 0011's layout: a thin main.rb, the application in
lib/cli with its test, the examples in lib/ and internal/ unless
--no-scaffold leaves them out, a README and an ignore file; all of its Ruby
in the project's plain style (tools/check_ruby_style.py); a
repository when git is found; and nothing at all when a flag is wrong, the
directory is taken, or the run is dry. With no terminal it never asks.
"""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

badger = sys.argv[1]
source = Path(sys.argv[2])
sys.path.insert(0, str(source / 'tools'))
import check_ruby_style  # noqa: E402


def run(directory, *arguments):
    result = subprocess.run([badger, *arguments], cwd=directory, stdin=subprocess.DEVNULL,
                            capture_output=True, timeout=120)
    return result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8')


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def ruby_faults(path):
    lines, faults = check_ruby_style.check_lines(path.read_text(encoding='utf-8').splitlines())
    return faults + check_ruby_style.file_rules(path, lines)


with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
    root = Path(temporary)

    status, out, err = run(root, 'new', '--name', 'Weather Report', '--description',
                           "Prints today's forecast for a city", '--yes')
    expect(status == 0, f'making it: status {status}', out + err)
    expect(out == 'Created tool `Weather-Report` in ./Weather-Report\n', 'what it says', out)
    project = root / 'Weather-Report'
    ruby = ['main.rb', 'lib/cli/app.rb', 'lib/cli/app_test.rb', 'lib/greeting.rb',
            'lib/greeting_test.rb', 'internal/punctuation.rb', 'internal/punctuation_test.rb']
    for name in ['project.json', 'README.md', '.gitignore', *ruby]:
        expect((project / name).is_file(), f'{name} is made')
    expect(not (project / 'src').exists() and not (project / 'test').exists(),
           'no src/ or test/')
    manifest = json.loads((project / 'project.json').read_text(encoding='utf-8'))
    expect(manifest['format'] == 'badger-project' and manifest['version'] == 2,
           'a version 2 manifest', manifest)
    expect(manifest['type'] == 'tool' and manifest['binary'] == 'Weather-Report',
           'a tool named Weather-Report', manifest)
    expect(manifest['features'] == ['console'] and manifest['dependencies'] == [],
           'granted the console, and no dependencies', manifest)
    for name in ruby:
        faults = ruby_faults(project / name)
        expect(faults == [], f'{name} is plain Ruby', faults)
    ignored = (project / '.gitignore').read_text(encoding='utf-8').splitlines()
    expect('.badger/' in ignored and 'out/' in ignored, 'the ignore file', ignored)
    if shutil.which('git') is not None:
        expect((project / '.git').is_dir(), 'a repository when git is found')

    # Taken, wrong, and dry: nothing is made, and a usage error is 2.
    status, out, err = run(root, 'new', '--name', 'Weather Report', '--yes')
    expect(status == 2 and 'already a badger project' in err, 'a taken directory', out + err)
    status, out, err = run(root, 'new', '--name', 'Other', '--version', '1.0', '--yes')
    expect(status == 2 and '"1.0" is not a semantic version' in err, 'a bad version', out + err)
    expect(not (root / 'Other').exists(), 'nothing made for a bad version')
    status, out, err = run(root, 'new', '--name', 'Dry', '--yes', '--dry-run')
    expect(status == 0 and out.startswith('Would create tool `Dry` in ./Dry:'), 'a dry run',
           out + err)
    expect(not (root / 'Dry').exists(), 'nothing made by a dry run')
    status, out, err = run(root, '-C', 'Weather-Report', 'new', '--directory', '.', '--yes')
    expect(status == 2 and 'this directory is already a badger project' in err,
           '-C into a project', out + err)

    # --no-scaffold leaves the examples out, and keeps the application.
    status, out, err = run(root, 'new', '--name', 'Bare', '--no-scaffold', '--vcs', 'none')
    expect(status == 0, f'--no-scaffold: status {status}', out + err)
    expect((root / 'Bare' / 'lib' / 'cli' / 'app.rb').is_file()
           and not (root / 'Bare' / 'lib' / 'greeting.rb').exists()
           and not (root / 'Bare' / 'internal').exists(), '--no-scaffold')
    for name in ['main.rb', 'lib/cli/app.rb', 'lib/cli/app_test.rb']:
        faults = ruby_faults(root / 'Bare' / name)
        expect(faults == [], f'Bare/{name} is plain Ruby', faults)

    # With no terminal and no --yes, it asks nothing; init is new.
    status, out, err = run(root, 'init', '--directory', 'sub_tool', '--vcs', 'none')
    expect(status == 0 and "Let's create" not in out, 'no questions without a terminal',
           out + err)
    expect(out == 'Created tool `Sub-Tool` in sub_tool\n', 'named from its directory', out)
    expect(not (root / 'sub_tool' / '.git').exists(), '--vcs none makes no repository')
print('badger new made a tool project, in plain Ruby, and refused what it should.')
