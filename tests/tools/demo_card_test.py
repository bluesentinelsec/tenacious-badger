"""Capture a demo's card twice, as the build does, and check that both are the same.

    python demo_card_test.py <badger-demo executable> [badger-demo options...]

badger-demo --card plays the demo by itself, one tick a frame, with no home
screen, fades or overlays, so that the frame --frames ends on shows the
demo at the same simulated time on every run, whatever the machine's speed.
The two captures must be PNG files of the same bytes, and a third, later,
must differ: the demo moved. --card without --demo is refused. Where there
is no display, as on a headless CI runner, the test is skipped with exit
status 77, which CTest reports as skipped.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

DEMO = sys.argv[1]
OPTIONS = sys.argv[2:]
SKIPPED = 77
PNG = b'\x89PNG\r\n\x1a\n'


def capture(path, frames):
    result = subprocess.run([DEMO, '--demo=spinning_shapes', '--card', f'--frames={frames}',
                             f'--capture={path}', *OPTIONS], capture_output=True, timeout=120)
    output = result.stdout.decode('utf-8') + result.stderr.decode('utf-8')
    if result.returncode != 0 and 'no window' in output:
        print(f'skipped: no display: {output.strip()}')
        sys.exit(SKIPPED)
    assert result.returncode == 0, output
    return path.read_bytes()


with tempfile.TemporaryDirectory(prefix='tb-demo-card-') as temporary:
    directory = Path(temporary)
    first = capture(directory / 'first.png', 31)
    second = capture(directory / 'second.png', 31)
    later = capture(directory / 'later.png', 61)
    assert first.startswith(PNG), 'a card is a PNG file'
    assert first == second, 'the same frame of a card is the same on every run'
    assert first != later, 'a later frame shows the demo moved'

    refused = subprocess.run([DEMO, '--card', '--frames=2'], capture_output=True, timeout=60)
    assert refused.returncode == 2, refused
    assert b'--card needs --demo' in refused.stderr, refused
print('A card captured twice is the same, and a later one differs.')
