"""The foundry demo as what it also is, a project: test it, package it and play it.

    python foundry_project_test.py <cmake> <build> <configuration> <work directory>
        [--output DIRECTORY] [--draw ARGUMENTS...]

The build is installed in the work directory, and the installed badger tests and
packages a copy of demo/scenes/foundry, as its author would. The program in the archive
is then copied alone into an empty directory, and there: it says that it is whole;
it plays, is paused, opens its options, resumes and exits from its menu, which has no
return to a home screen; and where nothing reads its output it keeps a log beside its
player's settings. It draws nothing, unless --draw says with what: then a picture of it
is looked at too. --output keeps the archive and its checksum. Where there is no display,
what needs a window is skipped, and the test exits with 77.
"""
import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import platform
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile

SKIPPED = 77
FOUNDRY = Path(__file__).resolve().parents[2] / 'demo/scenes/foundry'
# The fewest different colors a picture of a scene has; a frame that was only cleared
# has one.
FEWEST_COLORS = 64

parser = argparse.ArgumentParser()
for name in ['cmake', 'build', 'configuration', 'work']:
    parser.add_argument(name)
parser.add_argument('--output', type=Path)
parser.add_argument('--draw', nargs=argparse.REMAINDER, default=[])
options = parser.parse_args()
RENDERER = options.draw or ['--renderer=null']


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def put_back(home, kept):
    shutil.rmtree(home, ignore_errors=True)
    if kept.exists():
        shutil.move(kept, home)


def package():
    """The program in the archive that `badger package` makes, unpacked."""
    work = Path(options.work).resolve()
    prefix, project, unpacked = work / 'prefix', work / 'foundry', work / 'unpacked'
    for directory in [project, unpacked]:
        shutil.rmtree(directory, ignore_errors=True)
    subprocess.run([options.cmake, '--install', options.build, '--config', options.configuration,
                    '--prefix', str(prefix)], check=True, stdout=subprocess.DEVNULL)
    shutil.copytree(FOUNDRY, project, ignore=shutil.ignore_patterns('out', '.badger'))
    environment = dict(os.environ, NO_COLOR='1')
    environment['PATH'] = os.pathsep.join([str(Path(options.cmake).resolve().parent),
                                           environment.get('PATH', '')])
    # The engine that was installed, compiled already, in place of the tree the foundry is in.
    environment['BADGER_ENGINE'] = str(prefix)
    badger = prefix / 'bin' / ('badger.exe' if os.name == 'nt' else 'badger')
    for command in [['test', '--release'], ['package']]:
        made = subprocess.run([str(badger), *command], cwd=project, env=environment, timeout=600,
                              capture_output=True, text=True, encoding='utf-8', errors='replace')
        expect(made.returncode == 0, f'badger {command[0]}: {made.returncode}',
               made.stdout + made.stderr)
    expect('warning' not in made.stderr, 'badger package warns', made.stderr)
    archive = Path(made.stdout.strip())
    if options.output is not None:
        options.output.mkdir(parents=True, exist_ok=True)
        for path in [archive, Path(f'{archive}.sha256')]:
            shutil.copy2(path, options.output)
    unpacked.mkdir()
    if platform.system() == 'Darwin':
        subprocess.run(['ditto', '-x', '-k', str(archive), str(unpacked)], check=True)
    elif archive.suffix == '.zip':
        with zipfile.ZipFile(archive) as stream:
            stream.extractall(unpacked)
    else:
        with tarfile.open(archive) as stream:
            stream.extractall(unpacked)
    folder, = unpacked.iterdir()
    return folder / {'Windows': 'foundry.exe', 'Linux': 'foundry',
                     'Darwin': 'Foundry.app/Contents/MacOS/foundry'}[platform.system()]


def colors_of(picture):
    """How many colors a 24- or 32-bit BMP has."""
    data = picture.read_bytes()
    start, = struct.unpack_from('<I', data, 10)
    width, height, _, bits = struct.unpack_from('<iiHH', data, 18)
    size = bits // 8
    stride = (width * size + 3) // 4 * 4
    return len({data[start + row * stride + column * size:][:3]
                for row in range(0, abs(height), 4) for column in range(0, width, 4)})


SOURCE = package()
# Windows may hold a program open for a moment after it has ended.
with (tempfile.TemporaryDirectory(prefix='tb-program-', ignore_cleanup_errors=True) as temporary,
      ExitStack() as undo):
    root = Path(temporary).resolve()
    alone = root / 'alone'
    home = root / 'home'
    alone.mkdir()
    home.mkdir()
    program = alone / SOURCE.name
    shutil.copy2(SOURCE, program)
    # A player's directory of the test's own. Windows asks its shell for it, which no
    # variable moves: there it is the user's, put aside while the test runs.
    environment = {**os.environ, 'HOME': str(home), 'XDG_CONFIG_HOME': str(home),
                   'APPDATA': str(home)}

    def run(*arguments):
        result = subprocess.run([str(program), *arguments], capture_output=True, timeout=300,
                                cwd=alone, env=environment)
        return (result.returncode, result.stdout.decode('utf-8', 'replace'),
                result.stderr.decode('utf-8', 'replace'))

    if platform.system() == 'Windows':
        home = Path(os.environ['APPDATA']) / program.stem
        kept = root / 'kept'
        if home.exists():
            shutil.move(home, kept)
        undo.callback(put_back, home, kept)

    expect(b'mruby' not in program.read_bytes(), 'it holds the Ruby it never runs')

    status, out, err = run('--version')
    expect(status == 0 and out.startswith(program.stem + ' '), f'--version: {status}', out + err)
    status, out, err = run('--selftest')
    expect(status == 0, f'--selftest: {status}', out + err)
    status, out, err = run('--no-such-option')
    expect(status == 2, f'a wrong command line: {status}', out + err)
    expect(sorted(path.name for path in alone.iterdir()) == [program.name],
           'it writes files beside itself')

    common = [*RENDERER, '--no-audio', '--set', 'display.window_mode=windowed', '--set',
              'display.window_width=960', '--set', 'display.window_height=540', '--set',
              'gameplay.pause_when_unfocused=false']
    status, out, err = run(*common, '--frames=5')
    if 'no window' in err and not options.draw:
        print('skipped: no display')
        sys.exit(SKIPPED)
    expect(status == 0, f'five frames: {status}', out + err)

    if options.draw:
        # Enough frames that it has loaded.
        picture = root / 'frame.bmp'
        status, out, err = run(*common, '--frames=40', f'--capture={picture}')
        expect(status == 0 and colors_of(picture) >= FEWEST_COLORS, 'its picture is empty', out + err)
        wanted = next((argument.split('=')[1] for argument in options.draw
                       if argument.startswith('--renderer=')), '')
        expect(f'drawing with {wanted}' in out + err, 'it drew with another API', out + err)

    # Pause, down to the options and back, resume, pause again, up past the
    # first item to the last, which is the exit, and answer yes.
    status, out, err = run(*common, '--navigate',
                           'menu,down,accept,back,back,menu,down,down,accept,accept')
    expect(status == 0, f'the menus: {status}', out + err)
    for said in ['screen pause', 'screen options', 'exit asked', 'exit confirmed']:
        expect(said in out, f'the menus never said "{said}"', out + err)
    expect('return home' not in out and 'screen home' not in out, 'it has a home screen', out)

    # Started where nothing reads its output, as from a desktop: given the
    # null device or, where a program can be, no output at all.
    def close_output():
        os.close(1)
        os.close(2)

    unread = [{'stdout': subprocess.DEVNULL, 'stderr': subprocess.DEVNULL}]
    if platform.system() != 'Windows':
        unread.append({'preexec_fn': close_output})
    for how in unread:
        for log in home.rglob('log.txt'):
            log.unlink()
        started = subprocess.run([str(program), *common, '--frames=2'], cwd=alone,
                                 env=environment, timeout=180, **how)
        logs = list(home.rglob('log.txt'))
        text = logs[0].read_text(encoding='utf-8') if logs else ''
        expect(started.returncode == 0 and len(logs) == 1, f'{started} kept {logs}', text)
        expect('drawing with' in text, 'the log is empty', text)
