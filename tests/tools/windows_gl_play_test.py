"""Check Win32 drawables, then play badger's paused scene across WGL, Vulkan and Direct3D.

    python windows_gl_play_test.py <badger>

The textured card on OpenGL and Vulkan, then a demo paused on each backend
while the device switches to another and back. Also checks Vulkan healthy
device recreation and device-loss recovery (metal_play_test.py).
"""
import os
from pathlib import Path
import subprocess
import sys

badger, = sys.argv[1:]
test = Path(__file__).with_name('metal_play_test.py')
# The hosted software driver runs alongside Direct3D's WARP adapter.
adapter = ['--software'] if os.environ.get('TB_OPENGL_DRIVER') else []
for arguments in [('card', badger, 'opengl'),
                  ('paused', badger, 'switch-renderer-on-pause=d3d11', 'opengl'),
                  ('paused', badger, 'switch-renderer-on-pause=opengl', 'd3d11'),
                  ('card', badger, 'vulkan'),
                  ('paused', badger, 'switch-renderer-on-pause=d3d11', 'vulkan'),
                  ('paused', badger, 'switch-renderer-on-pause=vulkan', 'd3d11'),
                  ('paused', badger, 'lose-device-on-pause', 'vulkan'),
                  ('paused', badger, 'recreate-renderer-on-pause', 'vulkan')]:
    result = subprocess.run([sys.executable, test, *arguments, *adapter])
    if result.returncode:
        sys.exit(result.returncode)
