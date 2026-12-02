"""Check the standard stream handlers: stderr output and failure, apart from stdout, and stdout."""
import subprocess
import sys
import tempfile
from pathlib import Path
probe = sys.argv[1]
result = subprocess.run([probe, 'log_probe.stderr_record'], capture_output=True, timeout=20)
assert result.returncode == 0, result
assert result.stderr.replace(b'\r\n', b'\n').count(b'[INFO] [probe] value 42\n') == 1, result
with tempfile.TemporaryDirectory() as root:
    path = Path(root) / 'read-only.txt'
    path.write_bytes(b'untouched')
    with path.open('rb') as bad:
        result = subprocess.run([probe, 'log_probe.stderr_failure'], stdout=subprocess.PIPE,
                                stderr=bad, timeout=20)
    assert result.returncode == 0, result
    assert path.read_bytes() == b'untouched'
    with path.open('rb') as bad:
        result = subprocess.run([probe, 'log_probe.stderr_record'], stdout=bad,
                                stderr=subprocess.PIPE, timeout=20)
    assert result.returncode == 0, result
    assert b'[INFO] [probe] value 42\n' in result.stderr.replace(b'\r\n', b'\n'), result
result = subprocess.run([probe, 'log_probe.stdout_record'], capture_output=True, timeout=20)
assert result.returncode == 0, result
assert result.stdout.replace(b'\r\n', b'\n').count(b'WARNING:probe:value 7\n') == 1, result
assert b'value 7' not in result.stderr, result
# With color forced on, each level takes the color of the nearest standard
# level at or below it; a styler replaces the color.
result = subprocess.run([probe, 'log_probe.colored_record'], capture_output=True, timeout=20)
assert result.returncode == 0, result
expected = (b'\x1b[2mTRACE\x1b[0m|t\n'
            b'\x1b[2mDEBUG\x1b[0m|d\n'
            b'INFO|i\n'
            b'\x1b[1;33mWARNING\x1b[0m|w\n'
            b'\x1b[1;33mNOTICE\x1b[0m|n\n'
            b'\x1b[1;31mERROR\x1b[0m|e\n'
            b'\x1b[1;31mFATAL\x1b[0m|f\n'
            b'ERROR|styled away\n')
assert result.stderr.replace(b'\r\n', b'\n') == expected, result
print('Standard stream handlers: output, color and isolated failure reporting verified.')
