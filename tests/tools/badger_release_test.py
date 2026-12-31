"""Run `badger release` as a developer would, and as the workflow does, with a repository on
this disk in place of GitHub's and a program in place of gh that reaches no network.

    python badger_release_test.py <badger> <fake gh>

Skipped, with 77, where there is no git.
"""
import hashlib
import json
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


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


with tempfile.TemporaryDirectory(prefix='tb-badger-release-') as temporary:
    root = Path(temporary)
    settings = root / 'gitconfig'
    settings.write_text('[user]\n\tname = Some One\n\temail = someone@example.com\n'
                        '[init]\n\tdefaultBranch = main\n')
    log = root / 'gh.log'
    project = root / 'Star-Road'
    environment = {**os.environ, 'GIT_CONFIG_GLOBAL': str(settings), 'GIT_CONFIG_NOSYSTEM': '1',
                   'FAKE_GH_LOG': str(log),
                   'PATH': str(fake.parent) + os.pathsep + os.environ['PATH']}

    def run(program, *arguments, directory=project, **more):
        result = subprocess.run([program, *map(str, arguments)], cwd=directory,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=120,
                                env={**environment, **more})
        return result.returncode, *(stream.decode('utf-8').replace('\r\n', '\n')
                                    for stream in (result.stdout, result.stderr))

    def git(*arguments, directory=project):
        status, out, err = run('git', *arguments, directory=directory)
        expect(status == 0, f'git {arguments}', out, err)
        return out.strip()

    def release(*arguments, **more):
        log.write_text('')
        status, out, err = run(badger, 'release', *arguments, **more)
        return status, out, err, [line.split('|') for line in log.read_text().splitlines()]

    def refused(said, *arguments, status=1, **more):
        tags = git('tag', '--list')
        code, out, err, asked = release(*arguments, **more)
        expect(code == status and out == '' and said in err, f'{arguments} is refused', code, out, err)
        expect(git('tag', '--list') == tags, 'and tags nothing')
        return asked

    def version(text):
        path = project / 'project.json'
        path.write_text(json.dumps({**json.loads(path.read_text(encoding='utf-8')),
                                    'project_version': text}, indent=2), encoding='utf-8')

    # What stands in the way of a tag, one after another.
    status, out, err = run(badger, 'new', '--name', 'Star Road', '--ci', 'github', '--yes',
                           directory=root)
    expect(status == 0, 'made', out, err)
    refused('is not committed')
    git('add', '--all')
    git('commit', '--quiet', '--message', 'Create it')
    refused('no remote named origin')
    git('init', '--quiet', '--bare', root / 'origin.git', directory=root)
    git('remote', 'add', 'origin', root / 'origin.git')
    git('switch', '--quiet', '--detach')
    refused('no branch is checked out')
    git('switch', '--quiet', 'main')
    version('one')
    refused('expected a semantic version')
    git('checkout', '--quiet', 'project.json')
    (project / 'notes.txt').write_text('new')
    refused('notes.txt is not committed')
    (project / 'notes.txt').unlink()

    # A dry run says what it would do; the tag and the branch then go together.
    status, out, err, asked = release('--dry-run')
    expect(status == 0 and out == 'v0.1.0\n' and 'Would tag v0.1.0' in err and asked == [],
           'a dry run', status, out, err)
    expect(git('tag', '--list') == '' and git('ls-remote', 'origin') == '', 'does nothing')
    status, out, err, asked = release()
    expect(status == 0 and out == 'v0.1.0\n' and 'Tagged v0.1.0' in err and 'see Actions' in err,
           'released', status, out, err)
    expect(git('for-each-ref', '--format=%(objecttype) %(contents:subject)', 'refs/tags/v0.1.0')
           == 'tag Star Road 0.1.0', 'an annotated tag')
    head = git('rev-parse', 'HEAD')
    pushed = git('ls-remote', 'origin')
    expect(f'{head}\trefs/heads/main' in pushed and f'{head}\trefs/tags/v0.1.0^{{}}' in pushed,
           'both are pushed', pushed)

    # The same version again; and the next, which origin does not take at first.
    refused('v0.1.0 is released already')
    version('1.0.0-beta.1')
    git('commit', '--quiet', '--all', '--message', 'Raise the version')
    other = root / 'other'
    git('clone', '--quiet', root / 'origin.git', other, directory=root)
    git('commit', '--quiet', '--allow-empty', '--message', 'Another', directory=other)
    git('push', '--quiet', directory=other)
    refused('git push failed')
    git('pull', '--quiet', '--rebase', 'origin', 'main')
    status, out, err, asked = release()
    expect(status == 0 and out == 'v1.0.0-beta.1\n', 'released once it is', out, err)
    git('remote', 'set-url', 'origin', root / 'gone.git')
    refused('ls-remote failed')
    git('remote', 'set-url', 'origin', root / 'origin.git')

    # In a directory of a larger repository.
    inner = project / 'inner'
    inner.mkdir()
    shutil.copy2(project / 'project.json', inner)
    status, out, err = run(badger, 'release', directory=inner)
    expect(status == 1 and 'not the root' in err, 'a project in a directory', out, err)
    shutil.rmtree(inner)

    # What the workflow asks: is the tag the version's?
    status, out, err, asked = release('--check', 'v1.0.0-beta.1')
    expect(status == 0 and out == err == '', 'it is', out, err)
    refused('the tag is v1.0.0, and "project_version" says v1.0.0-beta.1', '--check', 'v1.0.0')

    # Its packages, with what is no part of this version beside them.
    tag = 'v1.0.0-beta.1'
    refused('has no package of Star-Road 1.0.0-beta.1', '--publish', tag)
    dist = project / 'out/dist'
    dist.mkdir(parents=True)
    names = [f'Star-Road-1.0.0-beta.1-{system}' for system in
             ('linux-x64-debug.tar.gz', 'linux-x64.tar.gz', 'windows-x64.zip')]
    for name in [*names, 'Star-Road-0.1.0-windows-x64.zip', 'notes.txt']:
        (dist / name).write_text(name)
    (dist / 'Star-Road-1.0.0-beta.1-linux-x64').mkdir()
    sums = [f'{hashlib.sha256(name.encode()).hexdigest()}  {name}\n' for name in names]
    (dist / f'{names[0]}.sha256').write_text(sums[0])
    (dist / f'{names[1]}.sha256').write_text(sums[0])
    asked = refused('is not what its checksum', '--publish', tag)
    expect(asked == [], 'and nothing is published', asked)
    (dist / f'{names[1]}.sha256').write_text(sums[1])
    status, out, err, asked = release('--publish', tag, '--dry-run')
    expect(status == 0 and out == '' and asked == [] and f'Would publish out/dist/{names[2]}' in err,
           'a dry run publishes nothing', out, err)
    status, out, err, asked = release('--publish', tag)
    expect(status == 0 and out == f'https://github.com/someone/star-road/releases/tag/{tag}\n',
           'published', status, out, err)
    files = [f'out/dist/{name}' for name in [*names, 'SHA256SUMS']]
    expect(asked == [['release', 'create', tag, '--title', 'Star Road 1.0.0-beta.1',
                      '--verify-tag', '--generate-notes', '--prerelease', *files]],
           'what gh is asked', asked)
    expect((dist / 'SHA256SUMS').read_text() == ''.join(sums), 'the checksums of all')
    status, out, err, asked = release('--publish', tag, '--notes', 'README.md')
    expect(status == 0 and asked[0][6:8] == ['--notes-file', 'README.md'], 'notes of its own', asked)
    refused('gh release create failed: a release with the same tag name already exists',
            '--publish', tag, FAKE_GH='taken')

    # What makes no sense together.
    refused('give one of them', '--check', tag, '--publish', tag, status=2)
    refused('--notes is what --publish says', '--notes', 'README.md', status=2)
