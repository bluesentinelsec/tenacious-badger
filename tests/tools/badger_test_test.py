"""Test tool projects with `badger test`, as `go test` and `cargo test` test theirs.

    python badger_test_test.py <badger>

A project `badger new` makes passes `badger test` as it is, with the examples
and without the greeter (--no-scaffold): its tests sit beside the code they test,
in lib/ and internal/, and internal/cli/app_test.rb runs main(args) through
run_main. A test made to fail exits 1, and says the file and line of the
assertion; --run selects tests by name; --json reports for a program; -C
tests a project elsewhere; and a directory with no project is a
diagnostic that exits 1.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

badger = sys.argv[1]
# A tool in Ruby, which this tests; a project is in C unless it says otherwise.
RUBY = ('--language', 'ruby')


def run(directory, *arguments):
    result = subprocess.run([badger, *arguments], cwd=directory, stdin=subprocess.DEVNULL,
                            capture_output=True, timeout=120)
    out = result.stdout.decode('utf-8').replace('\r\n', '\n')
    err = result.stderr.decode('utf-8').replace('\r\n', '\n')
    return result.returncode, out, err


def expect(condition, message, output=''):
    if not condition:
        raise AssertionError(f'{message}\n--- output:\n{output}')


def make_tool(root, name, *extra):
    status, out, err = run(root, 'new', *RUBY, '--name', name, '--vcs', 'none', '--yes', *extra)
    expect(status == 0, f'making {name}: status {status}', out + err)
    # The directory is the project's binary: its name, with each space a hyphen.
    return root / name.replace(' ', '-')


with tempfile.TemporaryDirectory(prefix='tb-badger-test-') as temporary:
    root = Path(temporary)

    # What badger new writes passes: the command line's four and the greeter's one.
    fresh = make_tool(root, 'Weather Report')
    status, out, err = run(fresh, 'test')
    expect(status == 0, f'the new project: status {status}', out + err)
    for line in ['PASS  internal/cli/app_test.rb '
                 'WeatherReport::Internal::Cli::AppTest#test_it_greets_a_name',
                 'PASS  internal/cli/app_test.rb '
                 'WeatherReport::Internal::Cli::AppTest#test_it_says_its_version',
                 'PASS  internal/cli/app_test.rb '
                 'WeatherReport::Internal::Cli::AppTest#test_it_logs_at_debug_when_asked',
                 'PASS  internal/cli/app_test.rb '
                 'WeatherReport::Internal::Cli::AppTest#test_without_a_name_it_says_how_to_use_it',
                 'PASS  lib/greeting_test.rb WeatherReport::GreetingTest#test_greets_a_name',
                 'ok    5 passed']:
        expect(line + '\n' in out, f'the new project reports: {line}', out + err)
    expect('[INFO] [Weather-Report] Hello, Seattle!' in out
           and '[WARNING] [Weather-Report] warning: greeting Seattle' in out
           and '[DEBUG] [Weather-Report] debug: greeting Seattle' in out,
           'info, warning and debug are logged', out + err)
    expect(err.count('[ERROR] [Weather-Report] error: greeting Seattle') == 2,
           'error is logged on standard error', err)

    # Without the examples, the application's tests pass alone.
    plain = make_tool(root, 'Plain', '--no-scaffold')
    status, out, err = run(plain, 'test')
    expect(status == 0, f'the plain project: status {status}', out + err)
    expect(out.endswith('ok    4 passed\n'), 'the plain project runs four tests', out + err)

    # A test that fails exits 1, and says where.
    greeting_test = fresh / 'lib' / 'greeting_test.rb'
    text = greeting_test.read_text(encoding='utf-8')
    greeting_test.write_text(text.replace('"Hello, Seattle!"', '"Hello, Tacoma!"'),
                             encoding='utf-8')
    status, out, err = run(fresh, 'test')
    expect(status == 1, f'a failing test: status {status}', out + err)
    expect('FAIL  lib/greeting_test.rb WeatherReport::GreetingTest#test_greets_a_name\n'
           '    lib/greeting_test.rb:6: expected "Hello, Tacoma!", got "Hello, Seattle!"\n' in out,
           'the failure names its file and line', out + err)
    expect(out.endswith('FAIL  4 passed, 1 failed, 0 errored\n'), 'the summary', out + err)

    # --run selects by name: without the failing test, it passes.
    status, out, err = run(fresh, 'test', '--run', 'AppTest')
    expect(status == 0, f'--run AppTest: status {status}', out + err)
    expect(out.endswith('ok    4 passed\n'), '--run runs four tests', out + err)

    # --json, from elsewhere with -C.
    status, out, err = run(root, '-C', str(fresh), 'test', '--json')
    expect(status == 1, f'--json: status {status}', out + err)
    # The greeter's info lines share standard output with the report.
    report = json.loads(out[out.find('{'):out.rfind('}') + 1])
    expect(report['passed'] == 4 and report['failed'] == 1 and report['errored'] == 0,
           'the JSON counts', out)
    failed = [test for test in report['tests'] if test['status'] == 'fail']
    expect(len(failed) == 1 and failed[0]['location'] == 'lib/greeting_test.rb:6',
           'the JSON says where it failed', out)

    # A directory with no project cannot be tested.
    empty = root / 'empty'
    empty.mkdir()
    status, out, err = run(empty, 'test')
    expect(status == 1, f'no project: status {status}', out + err)
    expect('[manifest]' in err, 'no project is a diagnostic', err)

print('badger test ran the tests of tool projects, and reported them.')
