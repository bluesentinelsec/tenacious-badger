# `badger build`: shipping a tool

**Status:** built to the specification of #498, which the author approved
on 2026-12-02; [decision 0022](decisions/0022-badger-build.md) records the
decisions. In a tool in Ruby, `badger package` and `badger dist` are other names
for the same command. A project in C is packaged [another
way](projects.md#packaging-it).

`badger build` ships a `tool` project as one native program, in the way
PyInstaller ships a Python program, or `go build` and `cargo build --release`
ship theirs. The person who receives it needs nothing else: no badger, no
Ruby and no runtime to install.

```text
$ badger build
Compiled 4 Ruby files and packed 1 data files
Building the runtime (Release, windows-x64) once for this feature set; later builds take it from the cache
Linking Weather-Report.exe
Built Weather-Report 0.1.0 for windows-x64:
  C:\Users\me\Weather-Report\out\dist\Weather-Report-0.1.0-windows-x64
  C:\Users\me\Weather-Report\out\dist\Weather-Report-0.1.0-windows-x64.zip
```

---

## 1. What it makes

```text
out/dist/Weather-Report-0.1.0-windows-x64/       the folder that ships
    Weather-Report.exe                           the program
    Weather-Report.bpk                           its data, with --data archive
    LICENSE                                      the project's
    NOTICES                                      badger's runtime and mruby's licenses
    README.md                                    the project's
out/dist/Weather-Report-0.1.0-windows-x64.zip           the folder, as one archive
out/dist/Weather-Report-0.1.0-windows-x64.zip.sha256    its checksum, as sha256sum writes it
out/dist/Weather-Report-0.1.0-windows-x64.json          the dist manifest, for badger get
```

- **Its name** is `<binary>-<version>-<os>-<arch>`. The OS is `windows`,
  `macos` or `linux`, and the architecture is `x64` or `arm64`. A build with `--debug`
  ends in `-debug`.
- **The archive** is a `.zip` on Windows and a `.tar.gz` on macOS and Linux.
  It holds the folder, with the program executable.
- **The folder is made fresh** on every build, so nothing from an earlier
  build is left in it.

| Platform | The program |
| --- | --- |
| Windows | An `.exe` with version resources from the manifest (company, description, version, copyright, product name), its icon (the manifest's `icon` PNG, or badger's own when there is none), and a signature from the user's self-signed identity, as AGENTS.md describes for badger's own binaries |
| macOS | A plain Mach-O executable, not a `.app` bundle, signed ad hoc, which Apple silicon requires; it needs macOS 13 or later |
| Linux | An ELF that is static except for the C library (it needs only `libc.so.6` and `libm.so.6`), so it runs on any distribution whose glibc is as new as the build machine's or newer |

## 2. What the program carries

- **The bytecode** of `main.rb` and of every `.rb` under `lib/` and
  `internal/`. A `*_test.rb` is never shipped, and neither is the source.
  The engine's own compiler makes the bytecode, keeping each file's name
  and lines, so a backtrace from the shipped program reads as one from
  `badger run`.
- **Every file under `data/`**, as it is. The program reads them with
  `Badger::Data`, by the same names as in `badger run`
  ([tools](tools.md#data)).
- **The runtime**, built as a static library with only the features the
  manifest declares (decision 0009).

The Ruby and the data travel together in one [package](packages.md). Each
entry is compressed and carries its CRC.

| `--data` | Where the package goes |
| --- | --- |
| `embed`, the default | Compiled into the program, as an array in its image. It is not appended afterwards, so signing covers it. It is read from memory and never unpacked to disk. |
| `archive` | In `<binary>.bpk` beside the program. The program looks for it in its own directory, never in the working directory. |

## 3. Every flag

Every argument is a named flag (decision 0014).

| Flag | Default | Meaning |
| --- | --- | --- |
| `--data embed\|archive`, `-d` | the manifest's `build.data`, or `embed` | Where the data goes |
| `--obfuscate` | the manifest's `build.obfuscate`, or off; on where a key is given | Obfuscate the package with ChaCha20. This deters casual extraction; it is not security. |
| `--key-file PATH` | `.badger/package.key`, made once | The key, as 64 hexadecimal digits. It is made when it is missing. |
| `--password TEXT` | none | Make the key from a password: the SHA-256 of a fixed label and the password, as `tb_add_package_key` makes it. The password is never compiled in. This flag warns that a shell may keep it in its history. |
| `--password-file PATH` | none | Make the key from the first line of a file |
| `--random-key` | off | A fresh key for this build alone. The program and its `.bpk` must ship together. |
| `--debug` | off | An unoptimized build with symbols, in place of a release build |
| `--out DIR`, `-o` | `out/` | Where results go: the folder and the archive go in `DIR/dist` |
| `--target OS-ARCH` | the host | Reserved: any value other than the host is "not implemented" |

The manifest holds the project's defaults, and the flags override them:

```json
"build": {"data": "embed", "obfuscate": false}
```

**Where the key comes from.** Give at most one of `--key-file`,
`--password`, `--password-file` and `--random-key`. With none of them, the
key is made from `BADGER_PACKAGE_PASSWORD` when that variable is set, and
otherwise read from `.badger/package.key`, which is made once. `badger new`'s
`.gitignore` already ignores `.badger/`. A key that is given asks for
obfuscation by itself.

**How the key is hidden.** The key is compiled in as `tb_add_package_key`
compiles one ([packages](packages.md#the-key)): three parts in arrays of
their own, which the program combines when it runs. So `strings`, or a
search of the program for the key's bytes, does not find it. A debugger
still can.

Badger's own options apply too: `-C DIR` builds a project elsewhere, and
`--verbose` shows each command and what CMake and the compiler write.

## 4. What it needs, and the checks it makes first

**A C compiler and CMake 3.25 or later** (decision 0009). Each check comes
before any work, and each failure says exactly what to install:

| System | The compiler | How badger finds it |
| --- | --- | --- |
| Windows | MSVC, from Visual Studio 2022 or later, or its Build Tools, with "Desktop development with C++" | `vswhere`, which every Visual Studio installs. badger picks the matching Visual Studio generator for CMake, so no developer prompt is needed. When CMake is not on `PATH`, badger uses the copy Visual Studio ships. |
| macOS | Apple's Clang, from the Command Line Tools (`xcode-select --install`) | `$CC`, or `cc` |
| Linux | GCC or Clang (`build-essential` on Debian and Ubuntu) | `$CC`, or `cc` |

**The other checks.** Each is a diagnostic in the usual shape,
`file:line:column: severity: message [rule]`:

| Rule | What it checks |
| --- | --- |
| `target` | `--target` names the host |
| `manifest` | `project.json` loads; its `binary` is a program's name; its `project_version` is a semantic version |
| `tool-type` | The project is a `tool` |
| `feature` | Each feature named is one this badger knows |
| `key` | The key flags agree with one another and with obfuscation; a key file holds 64 hexadecimal digits; a password file has a first line |
| `tool-main` | `main.rb` is there |
| `syntax` | Every file compiles, with the file and line of the first error |
| `toolchain` | The compiler and CMake are there, and CMake and the compiler did not fail. The end of their output is shown when they fail. |
| `license` | A warning when the project has no `LICENSE`: the program then ships one that names the manifest's license alone |

Finding a feature the code uses but the manifest does not declare is #572.
Until that is done, such a call raises `Badger::FeatureMissing` when the
program runs, as it does in `badger run`.

## 5. The runtime and its cache

The runtime is the engine's static library. It is built from the runtime's
source by CMake, with only the project's features, and libraries only: no
studio, tests, shaders or fonts. It is installed into a cache that every
project of the user shares, with one entry for each combination of:

- feature set,
- configuration,
- target,
- generator,
- compiler,
- badger version and source. The version is the release, and `+` the abbreviated commit when that badger was built from a git checkout (`0.13.0+0cdd6bbbb405`). The commit is semver build metadata: it does not change version precedence, and a checkout is matched on the release alone.

The first build of an entry takes minutes. Every later build that uses the
entry takes it from the cache, and only links the program, which takes
seconds. If the runtime's source changes, CMake brings the entry up to
date. MSBuild does not see a header change under the user's application data
or temporary directory, so a source or a project in C that lies there is
compiled anew by every build that compiles. Two builds that need the same entry take turns with a lock file.

| Variable | What it does |
| --- | --- |
| `BADGER_CACHE` | Moves the cache. By default it is the user's cache directory (`%LOCALAPPDATA%`, `~/Library/Caches`, `$XDG_CACHE_HOME`, or `~/.cache`) plus `badger` |
| `BADGER_ROOT` | Names the runtime's source, a checkout of the same version of Tenacious Badger |

**Where the runtime's source comes from.** badger looks in three places,
in this order:

1. `BADGER_ROOT`;
2. `runtime/` beside badger, where an export will carry it (#573);
3. the source tree that a badger built from source names in
   `badger-runtime-source.txt` beside itself. Its one line is that tree,
   the runtime source `badger build` compiles.

**The program** is the generic tool runner, `src/tool/runner`. Its `main`
calls `tb_tool_run_package()` ([tools](tools.md#a-shipped-tool)). badger
build generates the inputs that make one program differ from another: the
package, the name and the features. It configures the runner against the
cached runtime in `.badger/build/<target>-<release|debug>/`, and installs
the program into the folder. The key it compiles in is written there only
for the build, and removed when the build ends.

## 6. The dist manifest

```json
{
  "format": "badger-dist",
  "version": 1,
  "name": "Weather Report",
  "binary": "Weather-Report",
  "project_version": "0.1.0",
  "type": "tool",
  "id": "io.github.bluesentinelsec.weather-report",
  "module": "github.com/bluesentinelsec/weather-report",
  "target": "linux-x64",
  "configuration": "release",
  "badger_version": "0.13.0",
  "entry": "Weather-Report",
  "data": "embed",
  "obfuscated": false,
  "archive": {"file": "Weather-Report-0.1.0-linux-x64.tar.gz", "size": 516416, "sha256": "…"},
  "files": [
    {"path": "LICENSE", "size": 87, "sha256": "…", "executable": false},
    {"path": "Weather-Report", "size": 1185152, "sha256": "…", "executable": true}
  ]
}
```

`badger get` will read it to install a matching release after checking its
sums, or build from source when there is none (#499).

## 7. Exit codes

| Code | When |
| --- | --- |
| 0 | It shipped |
| 1 | It could not: a check failed, or CMake or the compiler did, said as a diagnostic |
| 2 | The command line is wrong: an unknown flag or value, or key flags that contradict one another or the build |

## 8. Not yet

- Undeclared feature use, found before building: #572.
- `badger build` from an exported badger, which needs the runtime's source
  carried with the export: #573.
- Building for another platform. Later, badger may download a pre-published
  runtime for the target, or write an IDE project for it, as Unity does for
  iOS (decision 0022).
- Apps, libraries and plugins: only tools ship yet.
