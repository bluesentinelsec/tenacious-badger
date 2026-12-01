"""Exercise Burrow's cooked shaders or read back a textured frame of the studio's demo, played as a card, on a native renderer."""
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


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
        raise RuntimeError(output)
    if 'could not be made' in output:
        raise RuntimeError(output)
    return output


with tempfile.TemporaryDirectory(prefix='badger-metal-') as temporary:
    directory = Path(temporary)
    options = ['--set', 'display.window_mode=windowed', '--set', 'display.window_width=640',
               '--set', 'display.window_height=360']
    if '--software' in sys.argv:
        sys.argv.remove('--software')
        options.append('--software')
    if sys.platform == 'win32' or (sys.argv[-1] in ('opengl', 'vulkan') and
                                   sys.platform.startswith('linux')):
        options += ['--set', 'display.vsync=off', '--set', 'gameplay.pause_when_unfocused=false']
    if sys.argv[1] == 'burrow':
        diagnostic = '--' + sys.argv[3]
        backend = sys.argv[4] if len(sys.argv) > 4 else ('opengl' if diagnostic == '--switch-renderer-on-pause=metal' else 'metal')
        output = draw(sys.argv[2], [f'--renderer={backend}', '--frames=6', '--navigate=accept,back,wait,accept',
                                    diagnostic,
                                    '--settings-file', str(directory / 'settings.cfg'), '--set',
                                    'shaders.runtime_compile=false', '--set',
                                    'gameplay.pause_when_unfocused=false', *options], directory)
        for line in (f'drawing with {backend} on ', 'menu: main', 'menu: playing', 'menu: pause'):
            if line not in output:
                raise AssertionError(output)
        hashes = re.search(r'paused frame ([0-9a-f]{16}) -> ([0-9a-f]{16})', output)
        software = re.search(r'restored software OpenGL, (\d+) of (\d+) pixels differ by over 4, total channel error (\d+)', output)
        if backend == 'opengl' and 'on Apple Software Renderer' in output:
            if not software:
                raise AssertionError(output)
            edges, count, total = map(int, software.groups())
            if count == 0 or edges > count // 10000 or total > count // 5:
                raise AssertionError(output)
        elif not hashes or hashes[1] != hashes[2]:
            raise AssertionError(output)
        if not hashes or output.count('menu: playing') != 2:
            raise AssertionError(output)
        if diagnostic.startswith('--switch-renderer'):
            target = diagnostic.split('=')[1]
            middle = re.search(rf'drew paused scene with {target}, frame [0-9a-f]{{16}}, (\d+) of (\d+) pixels', output)
            if not middle or int(middle[2]) == 0 or int(middle[1]) > int(middle[2]) // 200:
                raise AssertionError(output)
        if diagnostic == '--stage-scene-on-pause' and 'staged scene resources on a second device' not in output:
            raise AssertionError(output)
        if diagnostic == '--lose-device-on-pause' and 'recovered graphics device from CPU scene data' not in output:
            raise AssertionError(output)
    else:
        capture = directory / 'checker.bmp'
        backend = sys.argv[3] if len(sys.argv) > 3 else 'metal'
        output = draw(sys.argv[2], ['--renderer', backend, '--demo', 'textured', '--card',
                                    '--frames', '3', '--capture', str(capture), '--set',
                                    'shaders.runtime_compile=' + ('false' if backend == 'opengl' else 'true'), *options], directory)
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
