"""Draw a known checkerboard and resume a paused demo of badger on one Linux window
system, on OpenGL, and on Vulkan where the window system is Wayland or X11's Xlib,
switching between the two while the demo is paused.

    python linux_gl_play_test.py <wayland|x11|glx> <badger>
"""
import os
from pathlib import Path
import subprocess
import sys


def main():
    transport, badger = sys.argv[1:]
    env = os.environ.copy()
    if transport == 'wayland':
        if not env.get('WAYLAND_DISPLAY'):
            return 77
        env.pop('DISPLAY', None)
    else:
        if not env.get('DISPLAY'):
            return 77
        # An unset WAYLAND_DISPLAY would still open the default wayland-0 socket.
        env['WAYLAND_DISPLAY'] = 'badger-no-wayland-display'
        env['TB_OPENGL_X11'] = 'glx' if transport == 'glx' else 'egl'
    test = Path(__file__).with_name('metal_play_test.py')
    runs = [('card', badger, 'opengl'),
            ('paused', badger, 'switch-renderer-on-pause=opengl', 'opengl')]
    if transport != 'glx':
        runs += [('card', badger, 'vulkan'),
                 ('paused', badger, 'switch-renderer-on-pause=opengl', 'vulkan'),
                 ('paused', badger, 'switch-renderer-on-pause=vulkan', 'opengl'),
                 ('paused', badger, 'lose-device-on-pause', 'vulkan'),
                 ('paused', badger, 'recreate-renderer-on-pause', 'vulkan')]
    for args in runs:
        subprocess.run([sys.executable, test, *args], env=env, check=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
