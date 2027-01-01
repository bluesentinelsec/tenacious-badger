"""Run `badger new` as a user would, without a terminal, and check what it made.

    python badger_new_test.py <badger>

An app and a tool in C are made with every file of their kind, and refused
where they are not implemented; tools/verify_install.py builds them.

A tool in Ruby must be a version 4 manifest of a tool granted the console, in decision 0011's layout: a thin main.rb, the application in
internal/cli with its test, and the greeter unless --no-scaffold leaves it
out, a README and an ignore file; all of its Ruby
in the project's plain style, formatted as `badger format --check` wants; a
repository when git is found; and nothing at all when a flag is wrong, the
directory is taken, or the run is dry. With no terminal it never asks.

Then the machine's git, played three ways: off PATH, where the project is
made with a warning, and asking for git by name is an error that makes
nothing; failing, where git's reason is a warning and the project is kept;
and around the project, where one line says no repository was made.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

badger = sys.argv[1]
# A tool in Ruby, which this tests; a project is in C unless it says otherwise.
RUBY = ('--language', 'ruby')


def run(directory, *arguments, environment=None):
    result = subprocess.run([badger, *arguments], cwd=directory, stdin=subprocess.DEVNULL,
                            capture_output=True, timeout=120, env=environment)
    return result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8')


def without_git():
    """This environment with every directory that holds git taken off PATH."""
    entries = os.environ.get('PATH', '').split(os.pathsep)
    while True:
        found = shutil.which('git', path=os.pathsep.join(entries))
        if found is None:
            break
        holder = os.path.normcase(os.path.dirname(os.path.abspath(found)))
        entries = [entry for entry in entries
                   if entry != '' and os.path.normcase(os.path.abspath(entry)) != holder]
    return dict(os.environ, PATH=os.pathsep.join(entries))


def with_failing_git():
    """This environment with git found, but unable to read its configuration,
    so that `git init` fails while `git --version` succeeds."""
    return dict(os.environ, GIT_CONFIG_PARAMETERS="'bogus")


def is_repository(directory):
    return (directory / '.git').exists()


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def expect_plain_ruby(project):
    status, out, err = run(project, 'format', '--check')
    expect(status == 0 and out == '' and err == '', f'{project.name} is plain, formatted Ruby',
           out + err)


with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
    root = Path(temporary)

    status, out, err = run(root, 'new', *RUBY, '--name', 'Weather Report', '--description',
                           "Prints today's forecast for a city", '--yes')
    expect(status == 0, f'making it: status {status}', out + err)
    expect(out == 'Created tool `Weather-Report` in ./Weather-Report\n', 'what it says', out)
    project = root / 'Weather-Report'
    ruby = ['main.rb', 'internal/cli/app.rb', 'internal/cli/app_test.rb', 'lib/greeting.rb',
            'lib/greeting_test.rb']
    for name in ['project.json', 'README.md', 'LICENSE', '.gitignore', '.gitattributes', *ruby]:
        expect((project / name).is_file(), f'{name} is made')
    expect(not (project / 'src').exists() and not (project / 'test').exists(),
           'no src/ or test/')
    manifest = json.loads((project / 'project.json').read_text(encoding='utf-8'))
    expect(manifest['format'] == 'badger-project' and manifest['version'] == 4,
           'a version 4 manifest', manifest)
    expect(manifest['type'] == 'tool' and manifest['binary'] == 'Weather-Report',
           'a tool named Weather-Report', manifest)
    expect(manifest['features'] == ['console'] and manifest['dependencies'] == [],
           'granted the console, and no dependencies', manifest)
    expect_plain_ruby(project)
    ignored = (project / '.gitignore').read_text(encoding='utf-8').splitlines()
    for pattern in ['/.badger/', '/out/', '.DS_Store', 'Thumbs.db', '*.swp']:
        expect(pattern in ignored, f'the ignore file holds {pattern}', ignored)
    if shutil.which('git') is not None:
        expect(is_repository(project) and err == '',
               'a repository when git is found, and nothing to warn of', out + err)
        # Nothing badger new writes is ignored: the ignore file over-reaches nowhere.
        checked = subprocess.run(['git', 'check-ignore', 'project.json', 'README.md',
                                  '.gitignore', *ruby], cwd=project, capture_output=True,
                                 timeout=60)
        expect(checked.returncode == 1, 'git ignores none of what badger new wrote',
               checked.stdout.decode('utf-8') + checked.stderr.decode('utf-8'))

    # Taken, wrong, and dry: nothing is made, and a usage error is 2.
    status, out, err = run(root, 'new', *RUBY, '--name', 'Weather Report', '--yes')
    expect(status == 2 and 'already a badger project' in err, 'a taken directory', out + err)
    status, out, err = run(root, 'new', *RUBY, '--name', 'Other', '--version', '1.0', '--yes')
    expect(status == 2 and '"1.0" is not a semantic version' in err, 'a bad version', out + err)
    expect(not (root / 'Other').exists(), 'nothing made for a bad version')
    status, out, err = run(root, 'new', *RUBY, '--name', 'Dry', '--yes', '--dry-run')
    expect(status == 0 and out.startswith('Would create tool `Dry` in ./Dry:'), 'a dry run',
           out + err)
    expect(not (root / 'Dry').exists(), 'nothing made by a dry run')
    status, out, err = run(root, '-C', 'Weather-Report', 'new', *RUBY, '--directory', '.', '--yes')
    expect(status == 2 and 'this directory is already a badger project' in err,
           '-C into a project', out + err)

    # --no-scaffold leaves the examples out, and keeps the application.
    status, out, err = run(root, 'new', *RUBY, '--name', 'Bare', '--no-scaffold', '--vcs', 'none')
    expect(status == 0, f'--no-scaffold: status {status}', out + err)
    expect((root / 'Bare' / 'internal' / 'cli' / 'app.rb').is_file()
           and not (root / 'Bare' / 'lib' / 'console.rb').exists()
           and not (root / 'Bare' / 'lib' / 'greeting.rb').exists()
           and not (root / 'Bare' / 'internal' / 'punctuation.rb').exists(), '--no-scaffold')
    expect_plain_ruby(root / 'Bare')

    # With no terminal and no --yes, it asks nothing; init is new.
    status, out, err = run(root, 'init', '--directory', 'sub_tool', '--vcs', 'none')
    expect(status == 0 and "Let's create" not in out, 'no questions without a terminal',
           out + err)
    expect(out == 'Created app `Sub-Tool` in sub_tool\n', 'named from its directory', out)
    expect(not (root / 'sub_tool' / '.git').exists(), '--vcs none makes no repository')

# In C and in C++: an app unless it says otherwise, a tool, and what is not made yet.
with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
    root = Path(temporary)
    common = ['project.json', 'CMakeLists.txt', 'cmake/badger.cmake', 'README.md', 'LICENSE', '.gitignore', '.gitattributes',
              'src/main.c']
    game = ['src/game.c', 'src/game.h']
    player = ['data/player.png', 'src/player/player.c', 'src/player/player.h',
              'src/player/player_test.c']
    window = ['src/window.c', 'src/window.h', 'src/window_test.c']
    words = ['src/words/words.c', 'src/words/words.h', 'src/words/words_test.c']
    greeting = ['src/greeting/greeting.c', 'src/greeting/greeting.h',
                'src/greeting/greeting_test.c']

    def in_cpp(files):
        return [file.replace('.c', '.cpp') if file.endswith('.c') else file for file in files]

    for name, kind, options, files in [
            ('Word-Pad', 'app', [], common + window + words),
            ('Bare-Pad', 'app', ['--no-scaffold'], common + window),
            ('Star-Road', 'game', ['--type', 'game'], common + game + player),
            ('Bare-Road', 'game', ['--type', 'game', '--no-scaffold'],
             common + game + ['src/game_test.c']),
            ('Word-Count', 'tool', ['--type', 'tool'], common + greeting),
            ('Bare-Count', 'tool', ['--type', 'tool', '--no-scaffold'], common + ['src/project_test.c']),
            ('Cpp-Pad', 'app', ['--language', 'cpp'], in_cpp(common + window + words)),
            ('Cpp-Road', 'game', ['--language', 'cpp', '--type', 'game'],
             in_cpp(common + game + player)),
            ('Cpp-Count', 'tool', ['--language', 'c++', '--type', 'tool'],
             in_cpp(common + greeting))]:
        language = 'cpp' if '--language' in options else 'c'
        status, out, err = run(root, 'new', '--name', name, '--vcs', 'none', '--yes', *options)
        expect(status == 0 and out == f'Created {kind} `{name}` in ./{name}\n' and err == '',
               f'{name}: status {status}', out + err)
        made = sorted(path.relative_to(root / name).as_posix()
                      for path in (root / name).rglob('*') if path.is_file())
        expect(made == sorted(files), f'the files of {name}', made)
        manifest = json.loads((root / name / 'project.json').read_text(encoding='utf-8'))
        # A game is an app that begins with another program, and is listed among the games.
        expect(manifest['type'] == ('app' if kind == 'game' else kind) and manifest['language'] == language, name,
               manifest)
        expect(manifest['engine'] == 'latest', name, manifest)
        listed = manifest['platforms']['linux']['categories']
        expect(manifest['platforms']['linux']['project_license'] == manifest['license'] == 'MIT',
               name, manifest)
        expect(listed == (['Utility'] if kind == 'app' else ['Game']), name, manifest)
    for options in [['--type', 'library', '--language', 'ruby'], ['--type', 'plugin'],
                    ['--type', 'app', '--language', 'ruby'],
                    ['--type', 'game', '--language', 'ruby']]:
        status, out, err = run(root, 'new', '--name', 'Later', '--yes', *options)
        expect(status == 2 and 'not implemented yet' in err, f'{options}: {status}', out + err)
    expect(not (root / 'Later').exists(), 'nothing made of a kind that is not implemented')

# git off PATH: the project is made, with a warning that says what to do; asked
# for by name, git is an error, and nothing is made.
with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
    root = Path(temporary)
    no_git = without_git()

    status, out, err = run(root, 'new', *RUBY, '--name', 'Lonely', '--yes', environment=no_git)
    expect(status == 0 and out == 'Created tool `Lonely` in ./Lonely\n',
           f'made without git: status {status}', out + err)
    expect(err.startswith('warning: git was not found, so the project has no repository.')
           and 'run `git init` in the project' in err and err.count('\n') == 1,
           'one warning, on standard error, naming the fix', err)
    expect((root / 'Lonely' / 'project.json').is_file()
           and (root / 'Lonely' / '.gitignore').is_file()
           and not is_repository(root / 'Lonely'), 'the project, ready for git init', err)

    status, out, err = run(root, 'new', *RUBY, '--name', 'Wanted', '--vcs', 'git', '--yes',
                           environment=no_git)
    expect(status == 2 and err.startswith('error: --vcs "git": git was not found.'),
           f'--vcs git without git: status {status}', out + err)
    expect(not (root / 'Wanted').exists() and sorted(entry.name for entry in root.iterdir())
           == ['Lonely'], 'nothing made, nothing left beside it')

    status, out, err = run(root, 'new', *RUBY, '--name', 'Unwanted', '--vcs', 'none', '--yes',
                           environment=no_git)
    expect(status == 0 and err == '', '--vcs none without git: nothing to warn of', out + err)

# git found, but failing: its reason is a warning, and the project is kept.
if shutil.which('git') is not None:
    with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
        root = Path(temporary)
        status, out, err = run(root, 'new', *RUBY, '--name', 'Stubborn', '--yes',
                               environment=with_failing_git())
        expect(status == 0 and out == 'Created tool `Stubborn` in ./Stubborn\n',
               f'made though git init failed: status {status}', out + err)
        expect(err.startswith('warning: git init failed: ') and 'GIT_CONFIG_PARAMETERS' in err
               and 'The project was made without a repository' in err,
               "git's reason, as a warning", err)
        expect((root / 'Stubborn' / 'project.json').is_file()
               and not is_repository(root / 'Stubborn'),
               'the project, without the half-made repository', err)
        expect(sorted(entry.name for entry in root.iterdir()) == ['Stubborn'],
               'nothing left beside it')

    # Around the project, a repository already: one line says none was made.
    with tempfile.TemporaryDirectory(prefix='tb-badger-new-') as temporary:
        root = Path(temporary)
        made = subprocess.run(['git', 'init', '--quiet'], cwd=root, capture_output=True,
                              timeout=60)
        expect(made.returncode == 0, 'a repository to make the project in',
               made.stderr.decode('utf-8'))
        status, out, err = run(root, 'new', *RUBY, '--name', 'Nested', '--yes')
        expect(status == 0 and err == '' and out == (
            'Created tool `Nested` in ./Nested\n'
            'No git repository is made: the project is inside one already.\n'),
            f'inside a repository: status {status}', out + err)
        expect(not is_repository(root / 'Nested'), 'no repository inside the repository')
print('badger new made projects in C, and a tool in plain Ruby, refused what it should, and said what '
      'became of its repository.')
