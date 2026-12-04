"""Check the console handler: info on stdout, error on stderr, and a broken stream."""
import subprocess
import sys
import tempfile
from pathlib import Path
probe = sys.argv[1]
result = subprocess.run([probe, 'log_probe.stdout_default'], capture_output=True, timeout=20)
assert result.returncode == 0, result
stdout = result.stdout.replace(b'\r\n', b'\n')
assert stdout.count(b'[INFO] [probe] value 42\n') == 1, result
assert b'[DEBUG] [probe] detail\n' in stdout and b'[WARNING] [probe] slow\n' in stdout, result
assert b'value 42' not in result.stderr and b'detail' not in result.stderr, result
result = subprocess.run([probe, 'log_probe.stderr_record'], capture_output=True, timeout=20)
assert result.returncode == 0, result
assert result.stderr.replace(b'\r\n', b'\n').count(b'[ERROR] [probe] failed 7\n') == 1, result
assert b'failed 7' not in result.stdout, result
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
    assert b'[ERROR] [probe] failed 7\n' in result.stderr.replace(b'\r\n', b'\n'), result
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
# A handler that keeps failing is reported once on standard error, with no
# record of its own logged about it, however many records it fails.
result = subprocess.run([probe, 'log_probe.failures_are_reported_once'], capture_output=True,
                        timeout=20)
assert result.returncode == 0, result
expected = (b'log: a handler failed to write a record of "disk" (failures so far: 1); logging '
            b'carries on, and says this at most once every 10 seconds for each handler\n')
assert result.stderr.replace(b'\r\n', b'\n') == expected, result
print('Standard stream handlers: output, color, failure reports and isolated failure reporting '
      'verified.')
