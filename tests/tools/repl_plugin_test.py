"""The studio's native plugins from its command line, and the Ruby REPL's
plugin run by itself in a window.

    python repl_plugin_test.py <badger executable>

`badger plugins` lists each plugin with its version and what it reads and
writes; `studio --plugin` refuses a name no plugin has, and --demo beside
it; and the REPL's plugin opens by itself with the null renderer, runs its
frames and closes, its scene made, entered and destroyed. Where there is no
display, as on a headless CI runner, the window's part is skipped with
exit status 77, which CTest reports as skipped.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

BADGER = sys.argv[1]
SKIPPED = 77


def run(*arguments):
    result = subprocess.run([BADGER, *arguments], capture_output=True, timeout=120)
    return result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8')


def expect(condition, message, output):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


status, out, err = run('plugins')
expect(status == 0, f'plugins: status {status}', err)
lines = out.splitlines()
repl = [line for line in lines if line.split()[:1] == ['repl']]
expect(len(repl) == 1, 'the REPL is listed once', out)
expect('Ruby REPL' in repl[0], 'with its title', out)
expect(any('reads:' in line and '.rb' in line for line in lines), 'and what it reads', out)

status, out, err = run('studio', '--plugin', 'nope')
expect(status == 2, f'a plugin not registered: status {status}', err)
expect('no plugin is named nope; `badger plugins` names them' in err, 'is named', err)

status, out, err = run('studio', '--plugin', 'repl', '--demo', 'spinning_shapes')
expect(status == 2, f'--plugin and --demo: status {status}', err)
expect('give --demo or --plugin, not both' in err, 'are refused together', err)

with tempfile.TemporaryDirectory(prefix='tb-repl-plugin-') as temporary:
    player = Path(temporary) / 'settings.cfg'
    status, out, err = run('studio', '--plugin', 'repl', '--settings-file', str(player),
                           '--renderer=null', '--no-audio', '--frames=5',
                           '--set', 'display.window_mode=windowed',
                           '--set', 'display.window_width=960',
                           '--set', 'display.window_height=540')
    if status != 0 and 'no window' in err:
        print('skipped: no display')
        sys.exit(SKIPPED)
    both = out + err
    expect(status == 0, f'the REPL by itself: status {status}', both)
    for phase in ('create', 'enter', 'destroy'):
        expect(f'scene repl: {phase}' in both, f'its scene: {phase}', both)
print('ok')
