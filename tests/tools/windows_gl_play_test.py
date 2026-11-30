"""Check Win32 drawables, then round-trip a cooked game between WGL, Vulkan and Direct3D."""
import os
from pathlib import Path
import subprocess
import sys

burrow, sandbox = sys.argv[1:]
test = Path(__file__).with_name('metal_play_test.py')
# The hosted software driver runs alongside Direct3D's WARP adapter.
adapter = ['--software'] if os.environ.get('TB_OPENGL_DRIVER') else []
for arguments in [('sandbox', sandbox, 'opengl'),
                  ('burrow', burrow, 'switch-renderer-on-pause=d3d11', 'opengl'),
                  ('burrow', burrow, 'switch-renderer-on-pause=opengl', 'd3d11'),
                  ('sandbox', sandbox, 'vulkan'),
                  ('burrow', burrow, 'switch-renderer-on-pause=d3d11', 'vulkan'),
                  ('burrow', burrow, 'switch-renderer-on-pause=vulkan', 'd3d11'),
                  ('burrow', burrow, 'lose-device-on-pause', 'vulkan')]:
    result = subprocess.run([sys.executable, test, *arguments, *adapter])
    if result.returncode:
        sys.exit(result.returncode)
