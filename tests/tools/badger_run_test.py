"""Run tool projects with `badger run`, as `go run .` and `cargo run` run theirs.

    python badger_run_test.py <badger>

Each fixture is a project `badger new` makes, its main.rb replaced; and
projects `badger new` makes run as they are, with the examples and without. The
program's arguments are what follows `--args`, word for word, and nothing
else: a word or `--` before it is a usage error that names `--args`. Its
exit code is badger's; its standard input, output
and error are badger's own; a project elsewhere runs with -C; and a
missing main, a feature it does not declare and a directory with no
project are diagnostics that exit 1.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

badger = sys.argv[1]
# A tool in Ruby, which this tests; a project is in C unless it says otherwise.
RUBY = ('--language', 'ruby')


def run(directory, *arguments, input_text=None):
    result = subprocess.run([badger, *arguments], cwd=directory, capture_output=True,
                            input=None if input_text is None else input_text.encode('utf-8'),
                            stdin=subprocess.DEVNULL if input_text is None else None,
                            timeout=120)
    out = result.stdout.decode('utf-8').replace('\r\n', '\n')
    err = result.stderr.decode('utf-8').replace('\r\n', '\n')
    return result.returncode, out, err


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def make_tool(root, name, main_rb, features=None):
    status, out, err = run(root, 'new', *RUBY, '--name', name, '--vcs', 'none', '--yes')
    expect(status == 0, f'making {name}: status {status}', out + err)
    project = root / name
    (project / 'main.rb').write_text(main_rb, encoding='utf-8')
    if features is not None:
        manifest_path = project / 'project.json'
        manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
        manifest['features'] = features
        manifest_path.write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    return project


ECHO = '''def main(args)
  args.each do |argument|
    puts("[#{argument}]")
  end
  STDERR.puts("to the error stream")
  if args.length > 0
    if args[0] == "fail"
      exit(7)
    end
  end
end
'''

READ = '''def main(args)
  line = gets
  puts("read #{line}")
end
'''

RAISE = '''def main(args)
  raise ArgumentError, "it went wrong"
end
'''

NO_MAIN = '''def helper(args)
  return args
end
'''

with tempfile.TemporaryDirectory(prefix='tb-badger-run-') as temporary:
    root = Path(temporary)
    echo = make_tool(root, 'Echo', ECHO)

    # Everything after --args is the program's, word for word; and its
    # streams are badger's.
    status, out, err = run(echo, 'run', '--args', 'Seattle', 'two words', '--flag', '-x', '--',
                           '--args', '')
    expect(status == 0, f'echo: status {status}', out + err)
    expect(out == '[Seattle]\n[two words]\n[--flag]\n[-x]\n[--]\n[--args]\n[]\n',
           'the arguments', out)
    expect('to the error stream' in err, 'standard error is badger\'s', err)

    # --args last, or none at all: no arguments.
    status, out, err = run(echo, 'run', '--args')
    expect(status == 0 and out == '', '--args last', out + err)

    # A word or -- before --args points to --args.
    for line in [['run', 'Seattle'], ['run', '--', 'Seattle'], ['run', 'a', '--args', 'b']]:
        status, out, err = run(echo, *line)
        expect(status == 2 and 'use --args to pass arguments to the program' in err,
               f'{line}: status {status}', out + err)

    # The program's exit code is badger's.
    status, out, err = run(echo, 'run', '--args', 'fail')
    expect(status == 7, f'exit(7): status {status}', out + err)

    # -C runs a project elsewhere.
    status, out, err = run(root, '-C', 'Echo', 'run', '--args', 'elsewhere')
    expect(status == 0 and out.startswith('[elsewhere]\n'), '-C', out + err)

    # Standard input is badger's.
    reader = make_tool(root, 'Reader', READ)
    status, out, err = run(reader, 'run', input_text='hello\n')
    expect(status == 0 and out == 'read hello\n', 'standard input', out + err)

    # What cannot run is a diagnostic, and exits 1.
    raising = make_tool(root, 'Raiser', RAISE)
    status, out, err = run(raising, 'run')
    expect(status == 1 and 'it went wrong' in err, 'an exception main does not rescue',
           out + err)
    missing = make_tool(root, 'Missing', NO_MAIN)
    status, out, err = run(missing, 'run')
    expect(status == 1 and 'main' in err, 'a missing main', out + err)
    undeclared = make_tool(root, 'Undeclared', ECHO, features=[])
    status, out, err = run(undeclared, 'run', '--args', 'x')
    expect(status == 1 and 'console' in err, 'a feature it does not declare', out + err)
    status, out, err = run(root, 'run')
    expect(status == 1 and err != '', 'a directory with no project', out + err)

    # A project as badger new makes it runs as it is. The greeting is a log
    # line on standard error, with the greeter and without it.
    for name, extra in [('Fresh', []), ('Plain', ['--no-scaffold'])]:
        status, out, err = run(root, 'new', *RUBY, '--name', name, '--vcs', 'none', '--yes', *extra)
        expect(status == 0, f'making {name}: status {status}', out + err)
        status, out, err = run(root / name, 'run', '--args', 'Seattle')
        expect(status == 0 and f'[INFO] [{name}] Hello, Seattle!' in out
               and f'[WARNING] [{name}] warning: greeting Seattle' in out
               and f'[ERROR] [{name}] error: greeting Seattle' in err
               and '[DEBUG]' not in out, f'{name} greets', out + err)
        status, out, err = run(root / name, 'run', '--args', '--version')
        expect(status == 0 and out == f'{name} 0.1.0\n', f'{name}\'s version', out + err)
        status, out, err = run(root / name, 'run')
        expect(status == 2 and f'usage: {name}' in err, f'{name} without a name', out + err)

    # badger's own wrong command line is a usage error, 2.
    status, out, err = run(echo, 'run', '--frobnicate', '--args', 'x')
    expect(status == 2 and "unknown option '--frobnicate'" in err, 'a wrong option', out + err)
print('badger run ran tool projects with their arguments, exit codes and streams.')
