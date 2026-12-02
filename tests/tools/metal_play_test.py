"""Play badger on a native renderer, in one of two ways.

    python metal_play_test.py paused <badger> <diagnostic> [backend] [--software]
    python metal_play_test.py card <badger> [backend] [--software]

paused: a 3D demo played from the studio with the engine's cooked shaders
alone, paused, and at the first pause the graphics device changed as the
diagnostic says (recreate-renderer-on-pause, lose-device-on-pause,
stage-scene-on-pause, or switch-renderer-on-pause=NAME), the paused frame
compared before and after, then resumed. The backend is metal unless given.

card: the textured demo captured as its card is, and a textured frame read
back from the capture.

Where there is no window or no driver for the backend, the test is skipped
with exit status 77.
"""
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

# The demo the paused check plays: lit meshes under a procedural sky, drawn
# by the engine's own shaders. The sky covers the whole frame, as a game's
# does, so that the clear color, which software OpenGL on macOS writes
# differently (#566), is never compared.
PAUSED_DEMO = 'sky'


def draw(executable, arguments, directory):
    process = subprocess.run([executable, *arguments], cwd=directory, capture_output=True,
                             text=True, timeout=180)
    output = process.stdout + process.stderr
    if process.returncode:
        if any(reason in output for reason in ('no window:', 'no windowing:',
                                               'Metal: no system default GPU',
                                               'WGL: a desktop OpenGL 4.1 core driver is required')):
            print(output)
            sys.exit(77)
        raise RuntimeError(f'exit status {process.returncode}' + chr(10) + output)
    if 'could not be made' in output:
        raise RuntimeError(output)
    return output


def play_paused(executable, diagnostic, backend, options, directory):
    output = draw(executable, ['studio', f'--renderer={backend}', f'--demo={PAUSED_DEMO}',
                               '--frames=40', '--navigate=wait,wait,menu,wait,accept', '--trace',
                               '--no-audio', '--' + diagnostic,
                               '--settings-file', str(directory / 'settings.cfg'),
                               '--set', 'demo.fade_seconds=0',
                               '--set', 'shaders.runtime_compile=false',
                               '--set', 'gameplay.pause_when_unfocused=false', *options], directory)
    scene = f'badger: scene {PAUSED_DEMO}: '
    for line in (f'badger: drawing with {backend} on ', scene + 'pause', scene + 'resume'):
        if line not in output:
            raise AssertionError(output)
    hashes = re.search(r'paused frame ([0-9a-f]{16}) -> ([0-9a-f]{16})', output)
    software = re.search(r'restored software OpenGL, (\d+) of (\d+) pixels differ by over 4, '
                         r'total channel error (\d+)', output)
    if not hashes:
        raise AssertionError(output)
    if backend == 'opengl' and 'on Apple Software Renderer' in output:
        if not software:
            raise AssertionError(output)
        edges, count, total = map(int, software.groups())
        if count == 0 or edges > count // 10000 or total > count // 5:
            raise AssertionError(output)
    elif hashes[1] != hashes[2]:
        raise AssertionError(output)
    if diagnostic.startswith('switch-renderer'):
        target = diagnostic.split('=')[1]
        middle = re.search(rf'drew the paused scene with {target}, frame [0-9a-f]{{16}}, '
                           rf'(\d+) of (\d+) pixels', output)
        # A destination at another tier, as software OpenGL without the
        # raster lighting mode is, draws without being compared.
        other_tier = re.search(rf'drew the paused scene with {target}, frame [0-9a-f]{{16}}, '
                               r'not compared', output)
        if other_tier is None and (not middle or int(middle[2]) == 0 or
                                   int(middle[1]) > int(middle[2]) // 200):
            raise AssertionError(output)
    expected = {'stage-scene-on-pause': "staged the scene's resources on a second device",
                'lose-device-on-pause': 'lost the graphics device and recovered it',
                'recreate-renderer-on-pause': 'recreated the graphics device'}
    if diagnostic in expected and expected[diagnostic] not in output:
        raise AssertionError(output)


def play_card(executable, backend, options, directory):
    capture = directory / 'checker.bmp'
    draw(executable, ['--renderer', backend, '--demo', 'textured', '--card',
                      '--frames', '3', '--capture', str(capture), '--set',
                      'shaders.runtime_compile=' + ('false' if backend == 'opengl' else 'true'),
                      *options], directory)
    bmp = capture.read_bytes()
    offset, = struct.unpack_from('<I', bmp, 10)
    width, height = struct.unpack_from('<ii', bmp, 18)
    # Rows from the bottom or, with a negative height, from the top; the
    # middle third sampled below is the same either way.
    height = abs(height)
    if width < 3 or height < 3 or len(bmp) != offset + width * height * 4:
        raise AssertionError('Incomplete BGRA capture')
    # The center of the rotating square contains alternating light gray
    # checks and colored checks. Sampling here excludes the HUD and clear.
    light = colored = count = 0
    for y in range(height // 3, 2 * height // 3, 4):
        for x in range(width // 3, 2 * width // 3, 4):
            start = offset + (y * width + x) * 4
            blue, green, red = bmp[start:start + 3]
            light += min(red, green, blue) > 170 and max(red, green, blue) - min(red, green, blue) < 8
            colored += max(red, blue) > green + 16
            count += 1
    if min(light, colored) < count // 10:
        raise AssertionError(f'Missing checkerboard in frame: {light} light, {colored} colored')


def main():
    arguments = sys.argv[1:]
    options = ['--set', 'display.window_mode=windowed', '--set', 'display.window_width=640',
               '--set', 'display.window_height=360']
    if '--software' in arguments:
        arguments.remove('--software')
        options.append('--software')
    mode, executable = arguments[0], arguments[1]
    if mode == 'paused':
        diagnostic = arguments[2]
        default = 'opengl' if diagnostic == 'switch-renderer-on-pause=metal' else 'metal'
        backend = arguments[3] if len(arguments) > 3 else default
    else:
        backend = arguments[2] if len(arguments) > 2 else 'metal'
    if sys.platform == 'win32' or (backend in ('opengl', 'vulkan') and
                                   sys.platform.startswith('linux')):
        options += ['--set', 'display.vsync=off', '--set', 'gameplay.pause_when_unfocused=false']
    with tempfile.TemporaryDirectory(prefix='badger-play-') as temporary:
        directory = Path(temporary)
        if mode == 'paused':
            play_paused(executable, diagnostic, backend, options, directory)
        else:
            play_card(executable, backend, options, directory)
    return 0


if __name__ == '__main__':
    sys.exit(main())
