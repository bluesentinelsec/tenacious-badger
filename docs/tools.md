# Tools

A **tool** is a command-line program written in Ruby: a project of type
`tool` (decision 0010), whose entrypoint is `main.rb`, defining
`def main(args)`. `badger/tool.h` runs one, and its tests. `tb_tool_run()`
is what `badger run` calls, and what a tool's own executable calls from its
`main`; `tb_tool_test()` is what `badger test` calls.

```ruby
def main(args)
  name = args.fetch(0, "world")
  puts("hello #{name}")
end
```

## A tool project

| File | What it is |
| --- | --- |
| `project.json` | The manifest: its type, `"type": "tool"`, its name, its id, and the features it is granted, `"features": ["console"]` |
| `main.rb` | The one entry point, at the root, which defines `main(args)` |
| `lib/...`, `internal/...` | The rest of its Ruby, required by its path from the project's root: `require("lib/cli/app")` is `lib/cli/app.rb` |
| `data/...` | Its data: any files it reads with `Badger::Data`, which ship with it ([below](#data)) |
| `..._test.rb` | Its tests, beside the code they test, anywhere in the project |

The project's directory is its one script root, so a tool requires nothing
outside it ([scripting](scripting.md#running-scripts)); decision 0011 sets
the layout, and [`badger new`](badger.md#badger-new) writes it.

## Running one

```c
tb_tool_options options = TB_TOOL_OPTIONS_INIT;
options.directory = "/home/me/greet";   /* absolute, as tb_project_load() takes */
options.arguments = arguments.values + 1;
options.argument_count = arguments.count - 1;
int code = tb_tool_run(&options);
```

A run:

1. loads `project.json`, as it is checked to run: a tool needs no
   start-up scene, which only an app or a plugin starts in;
2. checks that its `type` is `tool`;
3. checks the features it declares, and grants its scripts those and no
   others, so a feature it did not declare is missing in development
   exactly as in the program it ships as;
4. mounts the project's directory, and requires `main`;
5. checks that `main` is defined, and calls it with the arguments, an Array
   of Strings, which `ARGV` also holds when `console` is granted.

`options.console` is where the `console` feature reads and writes, and where
the run's own diagnostics go: NULL for the process's standard streams, or a
caller's `tb_script_console`, as the tests' and a GUI's.

## Data

A tool's data is the files under its `data/` directory, any kind and any
depth. Its Ruby reads them by their names under `data/`:

```ruby
words = Badger::Data.read("words/hello.txt")
if Badger::Data.exist?("words/extra.txt")
  # ...
end
```

They are read through the VFS ([decision 0022](decisions/0022-badger-build.md)),
the same way in development and once shipped:

- **In `badger run` and `badger test`**, the VFS is the project's directory,
  so `data/words/hello.txt` is read from disk, as it is now.
- **In a program `badger build` made**, the VFS is its package, which holds
  `data/` whole, by the same names: compiled into the program, or in
  `<binary>.bpk` beside it.

A name that is missing, a directory, or not a path under `data/`, such as
`../main.rb`, raises `Badger::Data::Error`. The
[cheat sheet](ruby-cheatsheet.md#badgerdata) has both methods.

## A shipped tool

`badger build` ships a tool as one native program. Its package, a
[package](packages.md) of the engine's own, holds:

- the bytecode of `main.rb` and of each file under `lib/` and `internal/`,
  `*_test.rb` left out, each beside its source's name: `main.mrb`,
  `lib/cli/app.mrb` (`tb_script_compile()`);
- every file under `data/`, as it is.

The program's `main` calls `tb_tool_run_package()`, which mounts the
package at the root of a VFS, compiled in (`bytes`) or from its file
(`path`, beside the program), with its key when it is obfuscated; grants
the features the project declared, which it was built with; requires
`main` from its bytecode; and calls `main(args)`, with the exit codes
below. A script requires by the source's names, and its backtraces give
them, as in `badger run`.

```c
tb_tool_package_options options = TB_TOOL_PACKAGE_OPTIONS_INIT;
options.name = "Weather-Report";
options.bytes = weather_report_package;      /* or options.path, beside the program */
options.length = weather_report_package_size;
options.features = features;                 /* {"console"} */
options.feature_count = 1;
options.arguments = arguments.values + 1;
options.argument_count = arguments.count - 1;
int code = tb_tool_run_package(&options);
```

A package that is missing, made with another key, or damaged is a
diagnostic that begins with the program's name, under the rule `package`:

```text
Weather-Report: error: its data, /opt/weather/Weather-Report.bpk, is missing or cannot be read: ship it beside the program, as badger build made them [package]
```

## Exit codes

| Code | When |
| --- | --- |
| 0 (`TB_TOOL_EXIT_SUCCESS`) | `main` returns, or a script calls `exit` or `exit(true)` |
| The status | A script calls `exit(status)`, `exit(false)` (1) or `abort` (1), while `main.rb` loads or `main` runs |
| 1 (`TB_TOOL_EXIT_FAILURE`) | An exception `main` does not rescue, written with its backtrace; or a project that cannot run, written as a diagnostic |
| 2 (`TB_TOOL_EXIT_USAGE`) | Reserved for the `badger` command's errors of usage, as Go's tools use 2; a run returns it only for `exit(2)` |

## What it writes when it cannot run

Every diagnostic has decision 0010's one shape, on standard error:
`file:line:column: severity: message [rule]`.

| Rule | What |
| --- | --- |
| `manifest` | `project.json` is missing or has errors |
| `tool-type` | Its `type` is not `tool`: `project.json:1:1: error: a project of type "app" is not a tool, which runs main(args): set "type": "tool" [tool-type]` |
| `feature` | `features` names a feature the engine does not know, one this build does not carry, or one whose requirement it does not declare |
| `tool-main` | There is no `main.rb`, or it does not define `main`: `main.rb:1:1: error: a tool defines main(args): add "def main(args)" to main.rb [tool-main]` |
| `syntax` | A file does not compile |

An exception that `main` does not rescue is written as Ruby writes one:

```text
main.rb:2:in jam: jammed (RuntimeError)
	from main.rb:6:in main
```

## Testing a tool

A tool's tests sit beside the code they test (decision 0011): any
`*_test.rb` in the project, in `lib/`, `internal/` or anywhere else, at any
depth, is a test file. There is no `test/` directory, and `main.rb`, thin,
has no test of its own. `tb_tool_test()` runs them, and `badger test` is its
front end ([the badger command line](badger.md#badger-test)).

```ruby
require("lib/greeting")

module WeatherReport
  class GreetingTest < Badger::Test
    def test_greets_a_name
      assert_equal("Hello, Seattle!", WeatherReport::Greeting.greet("Seattle"))
    end
  end
end
```

```c
tb_tool_test_options options = TB_TOOL_TEST_OPTIONS_INIT;
options.directory = "/home/me/greet";   /* absolute, as tb_tool_run() takes */
options.run = "Greeting";               /* NULL runs every test */
int code = tb_tool_test(&options);      /* 0 when every test passes */
```

A run of tests:

1. opens the project as a run does, with the same checks and diagnostics;
2. finds every `*_test.rb`, depth first and each directory's names in the
   order of their bytes, leaving out directories whose names begin with `.`
   or `_`, and `out/`;
3. requires each in a script state of its own, granted the features the
   manifest declares and no others, with `Badger::Test` defined; a file
   that does not load is an error of its own;
4. runs each test the file defines, in the order `tb_script_test_count()`
   gives, on an instance of its own, with the console captured: what a
   test writes is reported with it.

**`Badger::Test`** is Ruby defined in C (decision 0007), and only a run of
tests defines it: a game's or a tool's own state has no such name. Its
assertions are `assert_equal(expected, actual)`, `assert_true(value)`,
`assert_false(value)`, `assert_includes(collection, item)` and
`assert_raises(error_class) do ... end`; one that does not hold raises
`Badger::Test::Failure`, which reports the file and line of the assertion.
Anything else a test raises is an error. `run_main(args)` requires
`main.rb`, calls `main(args)` with the console captured, `ARGV` set to the
arguments and no input, and returns a `Badger::Test::Result`, whose
`exit_code`, `stdout` and `stderr` are what `badger run` would have ended
with and written:

```ruby
module WeatherReport
  module Cli
    class AppTest < Badger::Test
      def test_it_greets_a_name
        result = run_main(["Seattle"])
        assert_equal(0, result.exit_code)
        assert_includes(result.stdout, "Hello, Seattle!")
      end
    end
  end
end
```

The [cheat sheet](ruby-cheatsheet.md#badgertest) has each method.

### The report

For a person, a line for each test, then a summary, as `go test -v` writes
them:

```text
PASS  lib/cli/app_test.rb WeatherReport::Cli::AppTest#test_it_greets_a_name
FAIL  lib/greeting_test.rb WeatherReport::GreetingTest#test_greets_a_name
    lib/greeting_test.rb:6: expected "Hello, Tacoma!", got "Hello, Seattle!"
ERROR internal/broken_test.rb
    internal/broken_test.rb:3:1: error: syntax error, unexpected "'end'", expecting ')' [syntax]
FAIL  1 passed, 1 failed, 1 errored
```

Under a test that did not pass come where and why, then `wrote:` and what
it wrote. With `--json`, or `tb_tool_test_options::json`, the report is one
JSON document:

```json
{
  "tests": [
    {
      "file": "lib/greeting_test.rb",
      "name": "WeatherReport::GreetingTest#test_greets_a_name",
      "status": "fail",
      "location": "lib/greeting_test.rb:6",
      "message": "expected \"Hello, Tacoma!\", got \"Hello, Seattle!\"",
      "output": ""
    }
  ],
  "passed": 0,
  "failed": 1,
  "errored": 0
}
```

`status` is `pass`, `fail` or `error`; `location` is set for a failure, and
`message` for a failure or an error; a file that does not load has the name
`""`.

## Not yet

`badger test --coverage` (#525), tests of apps that tick a scene with
recorded input (#526), and the studio's test explorer (#527) are to come.
