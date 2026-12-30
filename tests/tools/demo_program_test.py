"""Check a demo built as a program of its own: that it is one file.

    python demo_program_test.py <program> [renderer options...]

It is copied alone into an empty directory, and there: it is linked to nothing
but the system's base libraries; it says that it is whole; it plays, is
paused, opens its options, resumes and exits from its menu, which has no
return to a home screen; and where nothing reads its output it keeps a log
beside its player's settings. Whatever is given after the program is how it
draws; without it, it draws nothing. Where there is no display, what needs a
window is skipped, and the test exits with 77.
"""
from contextlib import ExitStack
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from program_imports import beyond_base

SKIPPED = 77
SOURCE = Path(sys.argv[1]).resolve()
RENDERER = sys.argv[2:] or ['--renderer=null']


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def put_back(home, kept):
    shutil.rmtree(home, ignore_errors=True)
    if kept.exists():
        shutil.move(kept, home)


with tempfile.TemporaryDirectory(prefix='tb-program-') as temporary, ExitStack() as undo:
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

    def run(*arguments, **options):
        result = subprocess.run([str(program), *arguments], capture_output=True, timeout=180,
                                cwd=alone, env=environment, **options)
        return (result.returncode, result.stdout.decode('utf-8', 'replace'),
                result.stderr.decode('utf-8', 'replace'))

    if platform.system() == 'Windows':
        home = Path(os.environ['APPDATA']) / program.stem
        kept = root / 'kept'
        if home.exists():
            shutil.move(home, kept)
        undo.callback(put_back, home, kept)

    needed = beyond_base(program)
    expect(needed == [], f'it is linked to {needed}')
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
    if 'no window' in err:
        print('skipped: no display')
        sys.exit(SKIPPED)
    expect(status == 0, f'five frames: {status}', out + err)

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
