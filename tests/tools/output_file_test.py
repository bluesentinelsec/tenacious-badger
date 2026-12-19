"""Check that tb_process_write_output_to() sends both standard streams to a file,
and that the standard streams are read and written.

    python output_file_test.py <tb_probe executable>

A game run from a launcher, or under Proton, has no standard output or error
that anything reads, so its log is lost unless the streams go to a file. A
command-line tool reads its standard input, and writes its results, in order.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

probe = str(Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory(prefix='tb-output-file-') as temporary:
    result = subprocess.run([probe, 'process_probe.both_streams_go_to_the_file'],
                            capture_output=True, cwd=temporary, timeout=20)
    assert result.returncode == 0, result
    written = (Path(temporary) / 'output.log').read_bytes().replace(b'\r\n', b'\n')
    expected = b'output 1\nerror 2\nnative error 3\noutput 4\n'
    assert expected in written, written
    for line in expected.splitlines():
        assert line not in result.stdout + result.stderr, result

with tempfile.TemporaryDirectory(prefix='tb-output-file-') as temporary:
    result = subprocess.run([probe, 'process_probe.a_file_that_cannot_be_made_moves_nothing'],
                            capture_output=True, cwd=temporary, timeout=20)
    assert result.returncode == 0, result
    assert b'still on standard output' in result.stdout, result
    assert b'still on standard error' in result.stderr, result
    assert not (Path(temporary) / 'missing').exists()
# A launcher can start a process with neither stream connected.
def close_output():
    os.close(1)
    os.close(2)


with tempfile.TemporaryDirectory(prefix='tb-detached-output-') as temporary:
    detached = ({'creationflags': subprocess.DETACHED_PROCESS} if os.name == 'nt'
                else {'preexec_fn': close_output})
    result = subprocess.run([probe, 'process_probe.both_streams_go_to_the_file'],
                            cwd=temporary, timeout=20, **detached)
    assert result.returncode == 0, result
    written = (Path(temporary) / 'output.log').read_bytes().replace(b'\r\n', b'\n')
    assert expected in written, written
# Standard input, in more pieces than one read takes, comes back on standard
# output byte for byte, after what tb_fmt_print() wrote; a pipe is given as
# its bytes, UTF-8 included.
typed = b'first line\nl\xc3\xa9 second, longer than one read of sixteen bytes\nend'
result = subprocess.run([probe, 'process_probe.standard_input_is_echoed_to_standard_output'],
                        input=typed, capture_output=True, timeout=20)
assert result.returncode == 0, result
output = result.stdout.replace(b'\r\n', b'\n')
assert b'before the input\n' + typed.replace(b'\r\n', b'\n') in output, result
assert b'to standard error' in result.stderr, result
# No input at all is its end, at once.
result = subprocess.run([probe, 'process_probe.standard_input_is_echoed_to_standard_output'],
                        stdin=subprocess.DEVNULL, capture_output=True, timeout=20)
assert result.returncode == 0, result
assert b'before the input\n' in result.stdout.replace(b'\r\n', b'\n'), result
# The same through the standard streams opened as streams, read three bytes
# at a time: every byte comes back, a character of UTF-8 split across reads
# included.
result = subprocess.run([probe, 'process_probe.the_standard_streams_carry_input_to_output'],
                        input=typed, capture_output=True, timeout=20)
assert result.returncode == 0, result
assert typed in result.stdout, result
assert b'by the error stream' in result.stderr, result
print('Inherited and detached streams went to the log, a refused file moved neither, '
      'and standard input came back on standard output, by the process and by its streams.')
