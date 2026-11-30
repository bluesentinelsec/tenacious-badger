"""Play Burrow through badger-demo's scene interface, by navigation alone.

    python demo_burrow_test.py <badger-demo executable>

Burrow's game, from the burrow_game library, is a demo of the host: the
host's shell replaces Burrow's own menus. The test starts it at once with
--demo, plays some frames, pauses it into the host's pause menu, opens the
host's options and goes back, resumes, pauses again and returns home; then
it finds Burrow's card on the home screen, plays it a second time, pauses,
and exits to the desktop. It follows the scene's lifecycle as the host
writes it, and Burrow's own lines: the mouse is let go on each pause and
taken again on each resume. The host runs in a window with the null
renderer. Where there is no display, as on a headless CI runner, the test is
skipped with exit status 77, which CTest reports as skipped.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

DEMO = sys.argv[1]
SKIPPED = 77

# The home screen's rows, in this order, one for each category with a demo
# (TB_DEMO_CATEGORIES in demo/CMakeLists.txt).
CATEGORIES = ['3D Rendering', '2D Rendering', 'Input Devices', 'Audio', 'GUI', 'Games', 'Misc']

# Frames played before each pause, once nothing fades.
PLAYED = ['wait'] * 30


def run(*arguments):
    result = subprocess.run([DEMO, *arguments], capture_output=True, timeout=120)
    return result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8')


def expect(condition, message, output):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def lines(output, prefix):
    return [line[len(prefix):] for line in output.splitlines() if line.startswith(prefix)]


def path_to_burrow():
    """The actions that move the home screen's selection from the first
    card of the first row to Burrow's: down to the Games row, then along it
    to Burrow's card, the cards of a row being in the order of their
    titles."""
    status, out, err = run('list')
    expect(status == 0, f'listing: status {status}', out + err)
    demos = []
    for line in out.splitlines():
        name, category, title = line[:21].strip(), line[21:50].strip(), line[50:].strip()
        demos.append((name, category.split('/')[0], title))
    rows = [category for category in CATEGORIES if any(top == category for _, top, _ in demos)]
    games = sorted(title for _, top, title in demos if top == 'Games')
    return ['down'] * rows.index('Games') + ['right'] * games.index('Burrow')


with tempfile.TemporaryDirectory(prefix='tb-demo-burrow-') as temporary:
    player = Path(temporary) / 'settings.cfg'
    common = ['--settings-file', str(player), '--renderer=null', '--no-audio',
              '--set', 'display.window_mode=windowed', '--set', 'display.window_width=960',
              '--set', 'display.window_height=540', '--set', 'gameplay.pause_when_unfocused=false',
              '--set', 'demo.fade_seconds=0.05', '--set', 'display.frame_limit=240']
    script = [
        # Play, pause, open the options (the pause menu's second button),
        # go back to the pause menu, and resume (its first).
        *PLAYED, 'menu', 'down', 'accept', 'back', 'accept',
        # Play again, pause, and return home (the third button).
        *PLAYED, 'menu', 'down', 'down', 'accept',
        # Burrow's card, from the first: play it a second time.
        *path_to_burrow(), 'accept',
        # Play, pause, and exit to the desktop (the fourth), answering Yes.
        *PLAYED, 'menu', 'down', 'down', 'down', 'accept', 'accept',
    ]
    status, out, err = run(*common, '--demo=burrow', '--frames=3000',
                           '--navigate=' + ','.join(script))
    if status != 0 and 'no window' in err:
        print(f'skipped: no display: {err.strip()}')
        sys.exit(SKIPPED)
    expect(status == 0, f'playing: status {status}', out + err)
    expect('no controls' not in out + err, "Burrow's controls loaded from the demo's files",
           out + err)
    once = ['create', 'enter', 'pause', 'resume', 'pause', 'leave', 'destroy']
    again = ['create', 'enter', 'pause', 'leave', 'destroy']
    scenes = lines(out, 'badger-demo: scene burrow: ')
    expect(scenes == once + again,
           'Burrow is made, entered, paused, resumed, left and destroyed, then again', out)
    said = lines(out, 'badger-demo: burrow: ')
    playing = [line for line in said if line.startswith('playing; the mouse is ')]
    paused = [line for line in said if line.startswith('paused; ')]
    expect(len(playing) == 3, 'Burrow takes the mouse as it enters and resumes', out)
    expect(paused == ['paused; the mouse is free'] * 3, 'Burrow lets the mouse go on each pause',
           out)
    shell = lines(out, 'badger-demo: shell: ')
    expect('screen options' in shell, "the host's options showed over Burrow", out)
    expect(shell.count('return home') == 1 and 'exit confirmed' in shell,
           'Burrow returned home once, then the host exited', out)
    phases = lines(out, 'badger-demo: phase ')
    expect(phases[-1:] == ['exited'], 'the host faded out, then exited', out)
