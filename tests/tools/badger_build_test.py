"""Ship a tool with `badger build`, then run it from its archive, as a user would.

    python badger_build_test.py <badger> <work directory>

`badger new` makes a project, given a data file and a main.rb that reads
it; `badger build` ships it; and the archive is extracted into a directory
of its own, away from the project and the source tree, where the program
runs with arguments and is checked for its output and its exit code. That
is done in both data modes and with obfuscation by each source of a key.
The archive's layout, its checksum and the dist manifest are checked, and
so are the checks a build makes before it builds.

The runtime is built once, into a cache in the work directory that later
runs reuse (BADGER_CACHE), so only the first run pays for it.
"""
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

badger = sys.argv[1]
# A tool in Ruby, which this tests; a project is in C unless it says otherwise.
RUBY = ('--language', 'ruby')
work = Path(sys.argv[2])
work.mkdir(parents=True, exist_ok=True)
environment = dict(os.environ)
environment['BADGER_CACHE'] = str(work / 'cache')
environment.pop('BADGER_PACKAGE_PASSWORD', None)
environment['NO_COLOR'] = '1'


def run(directory, *arguments, extra=None, timeout=1500):
    env = dict(environment)
    if extra is not None:
        env.update(extra)
    result = subprocess.run([badger, *arguments], cwd=directory, capture_output=True,
                            stdin=subprocess.DEVNULL, env=env, timeout=timeout)
    out = result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n')
    err = result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n')
    return result.returncode, out, err


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


MAIN = '''require("internal/cli/app")

def main(args)
  puts(Badger::Data.read("words/hello.txt"))
  if args.length > 0 && args[0] == "fail"
    exit(3)
  end
  app = WeatherReport::Internal::Cli::App.new
  values = app.run(args)
  log = Badger::Log.get("Weather-Report")
  name = values[:name]
  log.info("Hello, #{name}!")
end
'''


def make_project(root):
    status, out, err = run(root, 'new', *RUBY, '--name', 'Weather Report', '--vcs', 'none', '--yes')
    expect(status == 0, f'badger new: status {status}', out + err)
    project = root / 'Weather-Report'
    (project / 'data/words').mkdir(parents=True)
    (project / 'data/words/hello.txt').write_bytes(b'Howdy')
    (project / 'main.rb').write_text(MAIN, encoding='utf-8', newline='\n')
    return project


def target():
    """The host's target, as badger names it."""
    system = {'win32': 'windows', 'darwin': 'macos'}.get(sys.platform, 'linux')
    machine = 'arm64' if platform.machine().lower() in ('arm64', 'aarch64') else 'x64'
    return f'{system}-{machine}'


def extract(archive, destination):
    """Extract as a user would, keeping the program executable."""
    if archive.suffix == '.zip':
        with zipfile.ZipFile(archive) as opened:
            opened.extractall(destination)
        return
    with tarfile.open(archive) as opened:
        if hasattr(tarfile, 'data_filter'):
            opened.extractall(destination, filter='data')
        else:
            opened.extractall(destination)


def build_and_run(project, label, build_arguments, expect_bpk, extra=None, command='build'):
    status, out, err = run(project, command, *build_arguments, extra=extra)
    expect(status == 0, f'{label}: badger build: status {status}', out + err)
    expect('[icon]' not in err, f'{label}: its icon', err)
    expect('Built Weather-Report 0.1.0' in out, f'{label}: what it built', out + err)
    name = f'Weather-Report-0.1.0-{TARGET}'
    dist = project / 'out/dist'
    suffix = '.zip' if TARGET.startswith('windows') else '.tar.gz'
    archive = dist / (name + suffix)
    expect(archive.is_file(), f'{label}: no archive {archive}')

    # The checksum, as sha256sum writes it.
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    line = (dist / (name + suffix + '.sha256')).read_text(encoding='utf-8')
    expect(line == f'{digest}  {archive.name}\n', f'{label}: checksum line', line)

    # Away from the project and the source tree, in a directory of its own.
    clean = Path(tempfile.mkdtemp(prefix='badger-build-run-'))
    try:
        extract(archive, clean)
        folder = clean / name
        program_name = 'Weather-Report.exe' if TARGET.startswith('windows') else 'Weather-Report'
        names = sorted(path.name for path in folder.iterdir())
        wanted = sorted(['LICENSE', 'NOTICES', 'README.md', program_name] +
                        (['Weather-Report.bpk'] if expect_bpk else []))
        expect(names == wanted, f'{label}: the folder holds {names}, not {wanted}')
        program = folder / program_name
        if not TARGET.startswith('windows'):
            expect(os.access(program, os.X_OK), f'{label}: the program is not executable')
        notices = (folder / 'NOTICES').read_text(encoding='utf-8')
        expect('mruby' in notices and 'Apache License' in notices, f'{label}: NOTICES', notices)

        # The manifest names every file with its checksum, and the archive's.
        manifest = json.loads((dist / (name + '.json')).read_text(encoding='utf-8'))
        expect(manifest['format'] == 'badger-dist' and manifest['target'] == TARGET,
               f'{label}: manifest', json.dumps(manifest))
        expect(manifest['archive']['sha256'] == digest, f'{label}: manifest archive sum')
        listed = {entry['path']: entry for entry in manifest['files']}
        expect(sorted(listed) == wanted, f'{label}: manifest files', json.dumps(manifest))
        for path, entry in listed.items():
            actual = hashlib.sha256((folder / path).read_bytes()).hexdigest()
            expect(entry['sha256'] == actual, f'{label}: manifest sum of {path}')

        # Run from elsewhere: the data is found beside the program, never in
        # the working directory.
        elsewhere = Path(tempfile.mkdtemp(prefix='badger-build-cwd-'))
        result = subprocess.run([str(program), 'Seattle'], cwd=elsewhere, capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=60)
        out = result.stdout.decode('utf-8').replace('\r\n', '\n')
        err = result.stderr.decode('utf-8').replace('\r\n', '\n')
        expect(result.returncode == 0, f'{label}: the program exited {result.returncode}', out + err)
        expect(out == 'Howdy\n[INFO] [Weather-Report] Hello, Seattle!\n',
               f'{label}: what the program wrote', out + err)
        result = subprocess.run([str(program), 'fail'], cwd=elsewhere, capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=60)
        expect(result.returncode == 3, f'{label}: exit(3) gave {result.returncode}')
        shutil.rmtree(elsewhere, ignore_errors=True)

        if expect_bpk:
            # Without its data beside it, the program says so.
            (folder / 'Weather-Report.bpk').unlink()
            result = subprocess.run([str(program)], cwd=folder, capture_output=True,
                                    stdin=subprocess.DEVNULL, timeout=60)
            err = result.stderr.decode('utf-8')
            expect(result.returncode == 1 and 'is missing' in err, f'{label}: missing data', err)
        return program_name
    finally:
        shutil.rmtree(clean, ignore_errors=True)


def checks_before_building(project, root):
    status, out, err = run(project, 'build', '--target', 'plan9-x64')
    expect(status == 1 and 'is not implemented' in err, 'another target', out + err)
    status, out, err = run(project, 'build', '--password', 'swordfish')
    expect(status == 2 and 'not obfuscated' in err and 'shell' in err, 'a key unused', out + err)
    status, out, err = run(project, 'build', '--obfuscate', '--random-key', '--password', 'x')
    expect(status == 2 and 'give one of' in err, 'two keys', out + err)
    status, out, err = run(project, 'package', '--data', 'zip')
    expect(status == 2, 'a data mode it does not know', out + err)
    status, out, err = run(root, 'dist')
    expect(status == 1 and 'project.json' in err, 'no project', out + err)
    broken = root / 'Broken'
    shutil.copytree(project, broken, ignore=shutil.ignore_patterns('out', '.badger'))
    (broken / 'lib/broken.rb').write_text('def broken(\n  1 +\nend\n', encoding='utf-8')
    status, out, err = run(broken, 'build')
    expect(status == 1 and 'lib/broken.rb:' in err and '[syntax]' in err, 'a syntax error',
           out + err)
    bad_key = root / 'bad.key'
    bad_key.write_text('not a key\n', encoding='utf-8')
    status, out, err = run(project, 'build', '--obfuscate', '--key-file', str(bad_key))
    expect(status == 1 and '64 hexadecimal' in err, 'a malformed key file', out + err)
    empty = root / 'empty.txt'
    empty.write_text('', encoding='utf-8')
    status, out, err = run(project, 'build', '--obfuscate', '--password-file', str(empty))
    expect(status == 1 and 'first line is the password' in err, 'an empty password file',
           out + err)
    status, out, err = run(project, 'build', '--help')
    expect(status == 0 and '--obfuscate' in out, 'help', out + err)


def check_unix_toolchain_errors(project, root):
    """Exercise discovery and failed builds without using the machine's toolchain."""
    tools = root / 'toolchain'
    tools.mkdir()
    compiler = tools / 'cc'
    compiler.write_text('#!/bin/sh\necho "fixture compiler"\n', encoding='ascii')
    compiler.chmod(0o755)
    env = {'PATH': str(tools), 'CC': str(compiler), 'BADGER_CACHE': str(root / 'fixture-cache')}
    status, out, err = run(project, 'build', extra=env)
    expect(status == 1 and 'CMake was not found' in err and '3.25' in err, 'missing CMake', out + err)

    cmake = tools / 'cmake'
    cmake.write_text('#!/bin/sh\nprintf "cmake version 3.24.4"\n', encoding='ascii')
    cmake.chmod(0o755)
    status, out, err = run(project, 'build', extra=env)
    expect(status == 1 and 'cmake version 3.24.4 is too old' in err, 'old CMake', out + err)

    cmake.write_text('#!/bin/sh\n'
                     'if [ "$1" = "--version" ]; then echo "cmake version 3.25"; exit 0; fi\n'
                     'printf "configure output"\nprintf "configure diagnostic" >&2\nexit 7\n',
                     encoding='ascii')
    for flags in ([], ['--verbose']):
        status, out, err = run(project, *flags, 'build', extra=env)
        expect(status == 1 and 'configuring the runtime failed' in err and 'exited 7' in err,
               'failed CMake configuration', out + err)
        expect('configure output' in out + err and 'configure diagnostic' in out + err,
               'both CMake output streams are visible', out + err)
        if flags:
            expect('cmake -S ' in out, 'verbose mode prints the configure command', out + err)


TARGET = target()
root = Path(tempfile.mkdtemp(prefix='badger-build-'))
try:
    project = make_project(root)
    checks_before_building(project, root)
    if os.name == 'posix':
        check_unix_toolchain_errors(project, root)
    # Its own icon is found, by a path from the project's directory.
    manifest = project / 'project.json'
    whole = json.loads(manifest.read_text(encoding='utf-8'))
    shutil.copy(Path(__file__).resolve().parents[2] / 'resources/icons/badger.png',
                project / 'icon.png')
    manifest.write_text(json.dumps({**whole, 'icon': '/Game/icon.png'}), encoding='utf-8')
    build_and_run(project, 'embed', [], expect_bpk=False)
    program = build_and_run(project, 'archive, obfuscated with the project key',
                            ['--data', 'archive', '--obfuscate'], expect_bpk=True)
    expect((project / '.badger/package.key').is_file(), 'the project key was made')
    shipped = project / 'out/dist' / f'Weather-Report-0.1.0-{TARGET}'
    # The data is obfuscated: its text is not in the package.
    expect(b'Howdy' not in (shipped / 'Weather-Report.bpk').read_bytes(),
           'the obfuscated data is plain')
    # The key never sits in the program, as text or as bytes.
    key_hex = (project / '.badger/package.key').read_text(encoding='utf-8').strip()
    built = (shipped / program).read_bytes()
    expect(key_hex.encode('ascii') not in built and bytes.fromhex(key_hex)[:8] not in built,
           'the key is in the program')
    explicit_key = root / 'distribution.key'
    explicit_key.write_text('0123456789abcdef' * 4, encoding='ascii')
    build_and_run(project, 'package alias with an explicit key file',
                  ['--obfuscate', '--key-file', str(explicit_key)], expect_bpk=False,
                  command='package')
    build_and_run(project, 'dist alias with a command-line password',
                  ['--obfuscate', '--password', 'fixture password'], expect_bpk=False,
                  command='dist')
    password = root / 'password.txt'
    password.write_text('correct horse\n', encoding='utf-8')
    build_and_run(project, 'embed, obfuscated with a password file',
                  ['--obfuscate', '--password-file', str(password)], expect_bpk=False)
    build_and_run(project, 'archive, obfuscated with a random key',
                  ['-d', 'archive', '--obfuscate', '--random-key'], expect_bpk=True)
    build_and_run(project, 'archive, obfuscated with the environment password',
                  ['--data', 'archive', '--obfuscate'], expect_bpk=True,
                  extra={'BADGER_PACKAGE_PASSWORD': 'correct horse'})
    print('badger build: every check passed')
finally:
    shutil.rmtree(root, ignore_errors=True)
