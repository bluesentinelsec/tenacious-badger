"""Run `badger new --github` and `--ci github` as a user would, with a program in place of
gh that reaches no network, and check what was asked of it and what the user is told.

    python badger_github_test.py <badger> <fake gh>

Skipped, with 77, where there is no git.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

badger, fake = sys.argv[1], Path(sys.argv[2]).resolve()
if shutil.which('git') is None:
    print('skipped: no git')
    sys.exit(77)


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


with tempfile.TemporaryDirectory(prefix='tb-badger-github-') as temporary:
    root = Path(temporary)
    # git's settings of the test's own: a name to commit with, and no hook or signature.
    settings = root / 'gitconfig'
    settings.write_text('[user]\n\tname = Some One\n\temail = someone@example.com\n')
    nobody = root / 'nobody'
    nobody.write_text('[user]\n\tuseConfigOnly = true\n')
    log = root / 'gh.log'

    def new(name, *arguments, mode='', path=None, **more):
        """Makes a project; its status, its output and what gh was asked."""
        log.write_text('')
        environment = {**os.environ, 'GIT_CONFIG_GLOBAL': str(settings), 'GIT_CONFIG_NOSYSTEM': '1',
                       'FAKE_GH': mode, 'FAKE_GH_LOG': str(log),
                       'PATH': path or str(fake.parent) + os.pathsep + os.environ['PATH'], **more}
        result = subprocess.run([badger, 'new', '--name', name, '--yes', *arguments], cwd=root,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=120,
                                env=environment)
        return (result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8'),
                [line.split('|') for line in log.read_text(encoding='utf-8').splitlines()])

    def git(name, *arguments):
        return subprocess.run(['git', *arguments], cwd=root / name, capture_output=True, text=True,
                              timeout=60).stdout.strip()

    # Unasked, gh is never run, and nothing is committed.
    status, out, err, asked = new('Quiet Road')
    expect(status == 0 and asked == [] and err == '', 'gh is not run unasked', out + err)
    expect(git('Quiet-Road', 'log', '--oneline') == '', 'nothing is committed unasked')

    # Alone, --github is private; the module path is the user's on GitHub.
    status, out, err, asked = new('Star Road', '--github', '--description', 'A road, "starry".')
    expect(status == 0 and err == '', f'--github: {status}', out + err)
    expect(out == 'Created app `Star-Road` in ./Star-Road\n'
           'Pushed it to https://github.com/someone/star-road (private)\n', 'what it says', out)
    expect(asked[-1] == ['repo', 'create', 'someone/star-road', '--private', '--source', '.',
                         '--remote', 'origin', '--push', '--description', 'A road, "starry".'],
           'what gh is asked', asked)
    expect('"github.com/someone/star-road"' in (root / 'Star-Road/project.json').read_text(),
           'its module path')
    expect(git('Star-Road', 'log', '--format=%s') == 'Create Star Road', 'one commit')
    expect(git('Star-Road', 'status', '--porcelain') == '', 'everything is committed')
    expect(not (root / 'Star-Road/.github').exists(), 'no workflow unasked')

    # Public, to the repository --module names, before another flag.
    status, out, err, asked = new('Open Road', '--github', 'public', '--module',
                                  'github.com/roads/open')
    expect(status == 0 and asked[-1][2:4] == ['roads/open', '--public'], 'public', out + err)
    status, out, err, asked = new('Dry Road', '--github', '--dry-run')
    expect(status == 0 and 'make a private repository of it on GitHub' in out
           and not any('create' in line for line in asked), 'a dry run', out + err)

    # Any name gives a repository that GitHub takes, with no more of its description than it does.
    status, out, err, asked = new('2048 \u65e5\u672c $(x) */', '--github', '--description', '\u00e9' * 400)
    expect(status == 0 and asked[-1][2] == 'someone/app-2048-x' and asked[-1][-1] == '\u00e9' * 350,
           'a name and a description of any kind', out + err)

    # A workflow, which gh needs a permission to push unless it pushes by SSH.
    status, out, err, asked = new('Checked Road', '--github', '--ci', 'github')
    checked = root / 'Checked-Road'
    expect(status == 0 and sorted(path.relative_to(checked).as_posix()
                                  for path in (checked / '.github').rglob('*.yml'))
           == ['.github/actions/badger/action.yml', '.github/workflows/ci.yml',
               '.github/workflows/release.yml'], 'with its workflows', out + err)
    readme = (checked / 'README.md').read_text(encoding='utf-8')
    quiet = (root / 'Quiet-Road/README.md').read_text(encoding='utf-8')
    expect('## Release it' in readme and '`badger release`' in readme and '@' not in readme
           and 'Release it' not in quiet and '@' not in quiet, 'the README says how to', readme)
    status, out, err, asked = new('Shell Road', '--github', '--ci', 'github', mode='no-workflow',
                                  FAKE_GH_PROTOCOL='ssh')
    expect(status == 0, 'SSH needs no permission', out + err)
    status, out, err, asked = new('Token Road', '--github', '--ci', 'github', mode='no-scopes')
    expect(status == 0, 'a token that does not say is tried', out + err)

    # Whatever stops it, the project is made and committed, and what to run is said.
    path = os.pathsep.join(entry for entry in os.environ['PATH'].split(os.pathsep)
                           if entry and shutil.which('gh', path=entry) is None)
    if shutil.which('git', path=path) is None:
        # gh and git lie in one directory: a link to git alone.
        (root / 'only-git').mkdir()
        (root / 'only-git/git').symlink_to(shutil.which('git'))
        path = str(root / 'only-git') + os.pathsep + path
    for name, mode, arguments, reason, command in [
            ('No Gh', '', [], 'https://cli.github.com', 'create no-gh --private'),
            ('No Login', 'signed-out', [], 'Run `gh auth login`', 'create no-login --private'),
            ('Old Login', 'expired', [], 'Run `gh auth login`', 'create old-login --private'),
            ('No Net', 'offline', [], 'error connecting', 'create no-net --private'),
            ('No Scope', 'no-workflow', ['--ci', 'github'], 'gh auth refresh',
             'create someone/no-scope --private'),
            ('Taken', 'taken', [], 'Name already exists', 'create someone/taken --private'),
            ('No Push', 'no-push', [], 'https://github.com/someone/star-road was made',
             'git push --set-upstream origin HEAD')]:
        status, out, err, asked = new(name, '--github', *arguments, mode=mode,
                                      path=path if name == 'No Gh' else None)
        directory = name.replace(' ', '-')
        expect(status == 1 and out == f'Created app `{directory}` in ./{directory}\n'
               and err.startswith('error: ') and reason in err and command in err,
               f'{name}: {status}', out + err)
        expect(git(directory, 'log', '--format=%s') == f'Create {name}', f'{name} is committed')
    status, out, err, asked = new('No Name', '--github', GIT_CONFIG_GLOBAL=str(nobody))
    expect(status == 1 and 'git commit failed' in err and 'Commit it, then run' in err
           and not any('create' in line for line in asked), 'no name to commit with', out + err)

    # What cannot be is a usage error, and makes nothing.
    for arguments, reason in [
            (['--github', 'secret'], '"secret" does not say who may see it'),
            (['--github', '--vcs', 'none'], '--vcs none makes none'),
            (['--github', '--module', 'example.com/a/b'], 'github.com/OWNER/NAME'),
            (['--ci', 'jenkins'], '"jenkins" is not a CI service'),
            (['--ci', 'github', '--type', 'tool', '--language', 'ruby'], 'not implemented yet')]:
        status, out, err, asked = new('Wrong', *arguments)
        expect(status == 2 and reason in err and not (root / 'Wrong').exists(),
               f'{arguments}: {status}', out + err)
