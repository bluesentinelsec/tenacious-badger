"""Drive badger-demo by navigation alone, as a keyboard or a gamepad does.

    python demo_host_test.py <badger-demo executable>

The host runs in a window with the null renderer, which draws nothing, and
is given actions one a frame with --navigate, each once nothing fades; it
writes each scene's lifecycle, each screen and each phase, which the test
follows. It plays three demos from the home screen's rows, pauses each, opens the
options from the pause menu, resumes one, returns home from two, and exits
from the third, answering the question. The player's settings file is the
test's own. Where there is no display, as on a headless CI runner, the test
is skipped with exit status 77, which CTest reports as skipped.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

DEMO = sys.argv[1]
SKIPPED = 77


def run(*arguments):
    result = subprocess.run([DEMO, *arguments], capture_output=True, timeout=120)
    return result.returncode, result.stdout.decode('utf-8'), result.stderr.decode('utf-8')


def expect(condition, message, output):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def lines(output, prefix):
    return [line[len(prefix):] for line in output.splitlines() if line.startswith(prefix)]


with tempfile.TemporaryDirectory(prefix='tb-demo-host-') as temporary:
    player = Path(temporary) / 'settings.cfg'
    common = ['--settings-file', str(player), '--renderer=null', '--no-audio',
              '--set', 'display.window_mode=windowed', '--set', 'display.window_width=960',
              '--set', 'display.window_height=540', '--set', 'gameplay.pause_when_unfocused=false',
              '--set', 'demo.fade_seconds=0.05', '--set', 'display.frame_limit=240']

    # A word that is no action is refused before a window opens.
    status, out, err = run(*common, '--frames=3', '--navigate=down,jump')
    expect(status == 2, f'a wrong action: status {status}', err)
    expect("'jump' is not an action" in err, 'the wrong action is named', err)

    # The home screen's rows, one a top-level category in the registry's
    # order: 3D Rendering, 2D Rendering, Input Devices, Audio, GUI, Misc;
    # the cards of a row by title, and the rows keep the card they had.
    script = [
        # The first row's first demo, Bindless Texture: play it, pause it,
        # return home (the third button).
        'accept', 'menu', 'down', 'down', 'accept',
        # The second row's, Canvas: pause, open the options, go back,
        # resume, pause again, and return home.
        'down', 'accept', 'menu', 'down', 'accept', 'back', 'accept', 'menu', 'down', 'down',
        'accept',
        # The fourth row's second, Quiet Chord, which loads in steps: pause,
        # and exit to the desktop, answering Yes.
        'down', 'down', 'right', 'accept', 'menu', 'down', 'down', 'down', 'accept', 'accept',
    ]
    status, out, err = run(*common, '--frames=3000', '--navigate=' + ','.join(script))
    if status != 0 and 'no window' in err:
        print(f'skipped: no display: {err.strip()}')
        sys.exit(SKIPPED)
    expect(status == 0, f'playing: status {status}', out + err)
    scenes = lines(out, 'badger-demo: scene ')
    expect(scenes == [
        'textured: create', 'textured: enter', 'textured: pause', 'textured: destroy',
        'canvas: create', 'canvas: enter', 'canvas: pause', 'canvas: resume', 'canvas: pause',
        'canvas: destroy',
        'quiet_chord: create'] + ['quiet_chord: load'] * 8 + [
        'quiet_chord: enter', 'quiet_chord: pause', 'quiet_chord: leave',
        'quiet_chord: destroy'],
        'each scene is made, entered, paused, left and destroyed in order', out)
    shell = lines(out, 'badger-demo: shell: ')
    expect('screen options' in shell and 'exit asked' in shell and 'exit confirmed' in shell,
           'the options showed, and exiting asked first', out)
    expect(shell.count('return home') == 2, 'two demos returned home', out)
    phases = lines(out, 'badger-demo: phase ')
    expect(phases[-1:] == ['exited'], 'the host faded out, then exited', out)

    # The list view: a shoulder switches to it, the focus on the first demo
    # by the registry's categories, Skinning (3D Rendering/Animation); Accept plays it, and the list is there
    # again on return. The frame count ends the run.
    status, out, err = run(*common, '--frames=900',
                           '--navigate=tab_next,accept,menu,down,down,accept,wait,wait')
    expect(status == 0, f'the list view: status {status}', out + err)
    expect(lines(out, 'badger-demo: shell: ')[:2] == ['view list', 'open skinning'],
           'the list view played its first demo', out)
    expect('skinning: destroy' in lines(out, 'badger-demo: scene '),
           'the demo was left for home', out)
