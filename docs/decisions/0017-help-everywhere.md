# 0017: Every command shows its help on `--help` or `-h`, in any case, wherever it is given

**Date:** 2026-12-01

**Decision:**
- **Every command and subcommand shows its help** on `--help` or `-h`,
  matched without regard to case: `--HELP`, `--Help` and `-H` are help too.
  This holds for every program built on `badger/cli.h`, and so for every
  command of `badger` and every command registered later.
- **Only help ignores case.** It is a safety net for a person who reaches
  for help, not a rule for flags: every other flag, `--version` included,
  is matched exactly. A command that declares `-H` for itself, as curl does
  for its headers, keeps it.
- **Help wins wherever it is given**, before `--` or a terminator such as
  `--args`: after other flags, and after a mistake, as GNU's programs have
  it. It writes the command's help and does nothing else: it never asks a
  question and never writes a file. `--version` wins the same way.
- **`badger help COMMAND` and `badger COMMAND --help` write the same text.**
- **Help and the version go to standard output, with status 0.** A wrong
  command line goes to standard error as the usage, one line of error, and
  where to learn more (`Run 'badger new --help' for more.`), with status 2,
  as [clig.dev](https://clig.dev) and GNU's coding standards advise.
- **Examples keep their lines.** A help paragraph that begins with a space
  is preformatted; prose around it is still wrapped.

**Why:** In the author's words (issue #549): "all CLI commands and
sub-commands should surface help menu text after receiving either '--help'
or '-h' not case sensitive. ... We should be following CLI best practices
in this domain."

**Rules out:**
- A command that runs, asks or writes anything when help is asked for.
- Matching any flag other than help without regard to case.
- Declaring an option whose long name is `help` in any case.
