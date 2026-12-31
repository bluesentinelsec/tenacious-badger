"""Run what a new project's workflow runs, on this machine, with badger's archive from a
directory in place of its releases.

    python project_workflow_test.py <directory> <new project's directory>

The directory holds the archives a release would, as CI's build makes them. The badger in
this system's is asked for a game with `--ci github`; then each step of the workflow that
runs commands is run as GitHub would, in order, in the project: badger is downloaded,
its checksum compared, and the project tested and packaged. A checksum that is wrong has to
stop it. The engine is fetched too, from an archive of this repository's commit, and
compiled with the project. bash has to be on PATH, as it is on GitHub's machines.
"""
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import zipfile

ENDING = {'Windows': 'windows-x86_64.zip', 'Darwin': 'macos-arm64.zip',
          'Linux': 'linux-x86_64.tar.gz'}[platform.system()]
source, work = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
# On Windows, `bash` by itself may be WSL's.
BASH = shutil.which('bash')
if platform.system() == 'Windows':
    BASH = next(str(directory / 'bin/bash.exe')
                for directory in Path(shutil.which('git')).resolve().parents
                if (directory / 'bin/bash.exe').is_file())


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def steps_of(workflow):
    """The name and the commands of each step that has some, in order."""
    found = []
    lines = workflow.splitlines()
    for index, line in enumerate(lines):
        named = re.fullmatch(r'      - name: (.+)', line)
        if named is None:
            continue
        run = lines[index + 1].removeprefix('        run: ')
        if run == '|':
            block = []
            for following in lines[index + 2:]:
                if following and not following.startswith(' ' * 10):
                    break
                block.append(following[10:])
            run = '\n'.join(block)
        found.append((named.group(1), run))
    return found


def value_of(workflow, name):
    return re.search(rf'^  {name}: "?([^"\n]+)"?$', workflow, re.MULTILINE).group(1)


archives = [path for path in source.glob(f'tenacious-badger-[0-9]*-{ENDING}')]
expect(len(archives) == 1, f'one archive of {ENDING} in {source}', archives)
archive = archives[0]
shutil.rmtree(work, ignore_errors=True)
work.mkdir(parents=True)

# The badger that makes the project is the one its workflow will install.
first = work / 'first'
first.mkdir()
if platform.system() == 'Darwin':
    subprocess.run(['ditto', '-x', '-k', str(archive), str(first)], check=True)
elif archive.suffix == '.zip':
    with zipfile.ZipFile(archive) as stream:
        stream.extractall(first)
else:
    with tarfile.open(archive) as stream:
        stream.extractall(first)
badger, = [path for path in first.rglob('badger*') if path.is_file()
           and path.name == ('badger.exe' if os.name == 'nt' else 'badger')]
made = subprocess.run([str(badger), 'new', '--name', 'Star Road', '--vcs', 'none', '--ci', 'github',
                       '--yes'], cwd=work, capture_output=True, text=True, timeout=120)
expect(made.returncode == 0, 'badger new', made.stdout + made.stderr)
project = work / 'Star-Road'
workflow = (project / '.github/workflows/ci.yml').read_text(encoding='utf-8')
version = value_of(workflow, 'BADGER_VERSION')
expect(archive.name == f'tenacious-badger-{version}-{ENDING}', 'it names this badger', version)
expect(f'archive: {ENDING}' in workflow, 'it names this archive')

releases = work / 'releases'
(releases / f'v{version}').mkdir(parents=True)
shutil.copy2(archive, releases / f'v{version}')
checksum = hashlib.sha256(archive.read_bytes()).hexdigest()


# What GitHub would give as the newest release's source.
repository = work / 'repository'
(repository / 'archive/refs/heads').mkdir(parents=True)
subprocess.run(['git', 'archive', '--format=tar.gz', '--prefix=badger/',
                f'--output={repository / "archive/refs/heads/latest.tar.gz"}', 'HEAD'],
               cwd=Path(__file__).resolve().parents[2], check=True)


def run_steps(name, digest):
    """Runs the steps, each with what those before it put on PATH; how the last ended."""
    (releases / f'v{version}/SHA256SUMS').write_text(f'{digest}  {archive.name}\n', newline='\n')
    temporary = work / name
    temporary.mkdir()
    added = temporary / 'path'
    added.write_text('')
    for step, commands in steps_of(workflow):
        script = temporary / 'step.sh'
        script.write_text(commands + '\n', encoding='utf-8', newline='\n')
        environment = {**os.environ, 'RUNNER_TEMP': str(temporary), 'GITHUB_PATH': str(added),
                       'BADGER_VERSION': version, 'BADGER_ARCHIVE': ENDING,
                       'BADGER_RELEASES': releases.as_uri(),
                       'BADGER_REPOSITORY': f'file://{repository.as_posix()}',
                       'PATH': os.pathsep.join([*added.read_text().splitlines()[::-1],
                                                os.environ['PATH']])}
        # As GitHub runs a step whose shell is bash.
        result = subprocess.run([BASH, '--noprofile', '--norc', '-eo', 'pipefail', str(script)],
                                cwd=project, env=environment, capture_output=True, text=True,
                                encoding='utf-8', errors='replace', timeout=900)
        print(f'{name}: {step}: {result.returncode}')
        if result.returncode != 0:
            return step, result.stdout + result.stderr
    return None, ''


expect([step for step, _ in steps_of(workflow)] == ['Install badger', 'Test', 'Package'],
       'the steps', steps_of(workflow))
stopped, output = run_steps('wrong', '0' * 64)
expect(stopped == 'Install badger', 'a wrong checksum stops it', output)
stopped, output = run_steps('right', checksum)
expect(stopped is None, f'it stopped at {stopped}', output)
packages = [path.name for path in (project / 'out/dist').iterdir()
            if path.suffix in ('.zip', '.gz')]
expect(len(packages) == 1, 'one package to keep', packages)

# The engine was compiled in the project's own tree, and none of it is the project's to ship.
if packages[0].endswith('.zip'):
    with zipfile.ZipFile(project / 'out/dist' / packages[0]) as stream:
        shipped = stream.namelist()
else:
    with tarfile.open(project / 'out/dist' / packages[0]) as stream:
        shipped = stream.getnames()
of_engine = [name for name in shipped
             if re.search(r'/(include|lib|licenses|Shaders)/|badger_static', name)]
expect(not of_engine, 'the package holds only the project', of_engine[:10])
print('packaged', packages[0])
