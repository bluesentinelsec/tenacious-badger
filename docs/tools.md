# Tools

A **tool** is a command-line program written in Ruby: a project of kind
`tool` (decision 0010), whose entrypoint is `main.rb`, defining
`def main(args)`. `badger/tool.h` runs one. `tb_tool_run()` is what
`badger run` calls, and what a tool's own executable calls from its `main`.

```ruby
def main(args)
  name = args.fetch(0, "world")
  puts("hello #{name}")
end
```

## A tool project

| File | What it is |
| --- | --- |
| `project.json` | The manifest: its name, its id, and the features it is granted, `"features": ["console"]` |
| `main.rb` | The one entry point, at the root, which defines `main(args)` |
| `lib/...`, `internal/...` | The rest of its Ruby, required by its path from the project's root: `require("lib/cli/app")` is `lib/cli/app.rb` |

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

1. loads `project.json`, as an editor checks it: a tool needs no start-up
   scene;
2. checks the features it declares, and grants its scripts those and no
   others, so a feature it did not declare is missing in development
   exactly as in the program it ships as;
3. mounts the project's directory, and requires `main`;
4. checks that `main` is defined, and calls it with the arguments, an Array
   of Strings, which `ARGV` also holds when `console` is granted.

`options.console` is where the `console` feature reads and writes, and where
the run's own diagnostics go: NULL for the process's standard streams, or a
caller's `tb_script_console`, as the tests' and a GUI's.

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
| `feature` | `features` names a feature the engine does not know, one this build does not carry, or one whose requirement it does not declare |
| `tool-main` | There is no `main.rb`, or it does not define `main`: `main.rb:1:1: error: a tool defines main(args): add "def main(args)" to main.rb [tool-main]` |
| `syntax` | A file does not compile |

An exception that `main` does not rescue is written as Ruby writes one:

```text
main.rb:2:in jam: jammed (RuntimeError)
	from main.rb:6:in main
```

## Not yet

The manifest's version 2, with the kind `tool` (#495), is to come; until it
lands, a run does not check the kind, and loads the manifest as an editor
does (#500). `badger new tool` (#495) makes a tool project, and `badger run`
(#497) runs one.
