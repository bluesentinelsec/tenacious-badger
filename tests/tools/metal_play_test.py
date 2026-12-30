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
# by the engine's own shaders, the sky covering the frame as a game's does.
PAUSED_DEMO = 'sky'

# The seconds a run may take. A machine with no GPU for OpenGL draws it with
# Apple's software renderer, which builds each shader the first time it is
# drawn with, and takes minutes over it on a fresh machine.
DRAW_SECONDS = 180
SOFTWARE_OPENGL_SECONDS = 600
# The scene resumes in the seventh frame, and is drawn once more. A frame of the
# interpreted OpenGL is a quarter of a minute.
PAUSED_FRAMES = 8


def draw(executable, arguments, directory, seconds=DRAW_SECONDS):
    process = subprocess.run([executable, *arguments], cwd=directory, capture_output=True,
                             text=True, timeout=seconds)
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
                               f'--frames={PAUSED_FRAMES}', '--navigate=wait,menu,wait,accept', '--trace',
                               '--no-audio', '--' + diagnostic,
                               '--settings-file', str(directory / 'settings.cfg'),
                               '--set', 'demo.fade_seconds=0',
                               '--set', 'shaders.runtime_compile=false',
                               '--set', 'gameplay.pause_when_unfocused=false', *options], directory,
                  SOFTWARE_OPENGL_SECONDS if backend == 'opengl' or diagnostic.endswith('=opengl')
                  else DRAW_SECONDS)
    scene = f'badger: scene {PAUSED_DEMO}: '
    for line in (f'badger: drawing with {backend} on ', scene + 'pause', scene + 'resume'):
        if line not in output:
            raise AssertionError(output)
    # Whether the two frames match, to a GPU's rounding, is badger's to judge: it exits
    # with a failure where they do not, which draw() raises.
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
    if diagnostic.startswith('switch-renderer'):
        target = diagnostic.split('=')[1]
        middle = re.search(rf'drew the paused scene with {target}( on a software rasterizer)?, '
                           rf'frame [0-9a-f]{{16}}, (\d+) of (\d+) pixels', output)
        if not middle or int(middle[3]) == 0:
            raise AssertionError(output)
        # The destination's frame is near the first, but where Apple's
        # software OpenGL is either side of the switch, whose background
        # differs from Metal's (#566), it need only have been drawn.
        apple_software = sys.platform == 'darwin' and (
            middle[1] is not None or 'on Apple Software Renderer' in output)
        if not apple_software and int(middle[2]) > int(middle[3]) // 200:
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
    if mode == 'paused' and backend == 'opengl':
        # Where a Mac has no OpenGL on its GPU, as a CI runner's virtual one
        # has none, Apple's software renderer draws, and until its shader
        # compiler has built a program it interprets it, seconds a draw. The
        # pause check forces the full tier, whose temporal anti-aliasing at
        # the default render scale was most of a run's time (#511). The
        # check turns it off for the frames it compares, and the switch from
        # Metal to OpenGL and back still rebuilds it, so here it is off.
        # Ambient occlusion and the screen's reflections look at many places
        # a pixel, seconds a frame each, and at their lowest level are not
        # drawn. The frame tests of each effect draw them.
        options += ['--set', 'graphics.anti_aliasing=off', '--set', 'graphics.upscaler_mode=native',
                    '--set', 'graphics.directional_occlusion_quality=low',
                    '--set', 'graphics.reflection_quality=low',
                    '--set', 'graphics.motion_blur=off']
    if mode == 'paused' and diagnostic.startswith('switch-renderer-on-pause='):
        # The sun's shadow compares sixteen texels a pixel, which the same
        # interpreted OpenGL, on either side of the switch, takes a minute a
        # frame to do.
        options += ['--set', 'graphics.shadows=false']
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
