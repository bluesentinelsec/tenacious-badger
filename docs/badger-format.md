# `badger format`: the command-line experience

**Status:** the specification `badger format` is built to (decisions 0010,
0013 and 0014). `badger fmt` is the same command, under Go's name for it.

`badger format` keeps a project's Ruby in one layout, with one spelling of
each thing, as gofmt keeps Go's. A user runs it with no flags and their
project is formatted; CI runs it with `--check` and fails on anything not
formatted. There is nothing to configure: the format is
[the Ruby formatter's](ruby-format.md), and it has no options.

---

## 1. What the other toolchains do

| | `gofmt` | `go fmt` | `cargo fmt` | `rubocop -a` |
| --- | --- | --- | --- | --- |
| **What it formats** | The files and directories named | The packages named, the current one by default | The crate here | The files named, the directory here by default |
| **By default** | Prints the formatted text | Formats in place, lists the files changed | Formats in place | Corrects in place, reports offenses |
| **Lists what is not formatted** | `-l` | `-n -x` (indirectly) | `--check`, with a diff | (reports) |
| **Shows a diff** | `-d` | (no) | `--check` | (no) |
| **Fails CI** | No (exit 0 with `-l`) | No | `--check` exits 1 | Exits 1 on an offense |
| **Rewrites idioms** | `-s` | (no) | (no) | `-a` (safe), `-A` (unsafe) |
| **Configuration** | None | None | `rustfmt.toml` | `.rubocop.yml` |

**Where badger follows:** `go fmt`'s default (format the project here, list
what changed), `cargo fmt --check`'s exit code (CI fails), `gofmt -d`'s diff,
and gofmt's lack of options. It always rewrites idioms, as `gofmt -s` does,
but only where the program stays the same
([decision 0013](decisions/0013-one-form-formatter.md)).

## 2. The shape of the command

```text
badger [-C DIR] format [--check | -c] [--diff | -d]
badger [-C DIR] fmt [--check | -c] [--diff | -d]
```

As every badger command, it takes named flags only, and no positional
arguments (decision 0010); a flag may have a one-letter abbreviation
(decision 0014). It formats the project in the current directory,
the one that holds `project.json`; `-C DIR`, badger's own option, names
another.

## 3. Every flag

| Flag | Does |
| --- | --- |
| (none) | Formats every file in place, atomically, and lists each file it changed, one a line, relative to the project's root. |
| `--check`, `-c` | Lists each file that is not formatted, and changes nothing. It exits 1 when it lists one. `gofmt -l`. |
| `--diff`, `-d` | Writes a unified diff of each file that is not formatted, and changes nothing. It exits 1 when it writes one. `gofmt -d`. |
| `--check --diff`, `-cd` | Both: each file's name, then its diff. |

`-c` and `-d` are the one-letter abbreviations decision 0014 allows, and
group as one-letter flags do: `-cd`. gofmt's `-l` is `-c` here, the
letter of the flag it abbreviates.

## 4. What it formats

Every `.rb` file in the project, tests (`*_test.rb`) included, at any depth,
as `tb_ruby_format_selects()` decides ([the Ruby
formatter](ruby-format.md#a-projects-tree)). Hidden files and directories
(`.git`, `.badger` and its fetched dependencies), directories whose names
begin with `_`, and the root's `out/`, which holds builds and packages, are
left alone, as `badger test` leaves them.

## 5. What it writes

- **Standard output:** the files it changed, or with `--check` those it
  would change; and with `--diff`, the diffs. Nothing else, so a script can
  read it.
- **Standard error:** each diagnostic, in the one shape decision 0010 gives
  diagnostics:

  ```text
  lib/risky.rb:1:15: error: no rescue modifier: write begin, rescue SpecificError => error and end [modifier]
  ```

  A diagnostic is something the formatter cannot fix: [the rules it
  reports](ruby-format.md#the-rules-it-reports), or a file it refuses, such
  as one that does not parse. A refused file is left as it is. A file it
  could not read or write back is an error of its own.

## 6. Exit codes

| Code | Means |
| --- | --- |
| 0 | Every file is formatted, or was formatted now, and nothing was reported. |
| 1 | A file is not formatted (with `--check` or `--diff`), a diagnostic was reported, a file could not be read or written, or there is no project here. |
| 2 | The command line is wrong: an unknown flag. |

So `badger format --check` is the step CI runs, and `badger format` before
a commit leaves it nothing to report but what a person must fix.

## 7. Settled

- **`badger fmt`** is an alias, as `badger init` is of `badger new`.
- **Formatting in place is the default**, as `go fmt`'s is: the command's
  purpose is a formatted project.
- **Any diagnostic fails the command**, in every mode: the style's rules are
  the format's, and a rule the formatter cannot fix still needs a person.
