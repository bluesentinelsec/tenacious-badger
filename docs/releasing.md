# Native desktop releases

`VERSION` is the only version definition. Work through a feature branch and pull
request. Before publishing, require CI and sanitizer checks to pass on the final
commit, then merge the pull request and tag that commit as `v` plus `VERSION`.
Push the annotated tag using the repository's SSH remote. The release workflow
checks the version, reruns all CI and sanitizers on the tag, verifies all twelve
exports, and publishes them with release notes and `SHA256SUMS`.

CI produces Windows x86_64 ZIP, macOS Apple silicon ZIP containing `Badger.app`,
and Linux x86_64 tar.gz exports of `badger`, the studio and toolchain
([decision 0008](decisions/0008-badger-is-the-studio.md)). It also publishes six
SDK archives: Debug and Release for each desktop platform, with dynamic/static
libraries, headers, and relocatable CMake metadata. Debug SDKs include available
symbols. See [library consumption](consuming.md) for integration details. Each
archive has native product metadata and icons, its engine library,
license/notice, launch instructions, and build metadata:

- **Windows:** `badger.exe` and `badger.dll`, with version resources (product
  Tenacious Badger, file description Tenacious Badger Studio) and the icon. The
  C runtime is statically linked.
- **macOS:** `Badger.app`, with `Contents/MacOS/badger`, the engine library in
  `Contents/Frameworks`, the icon and badger's files in `Contents/Resources`,
  and an `Info.plist` naming the executable, the identifier
  `io.github.bluesentinelsec.badger`, the version, the copyright and the
  minimum system.
- **Linux:** `badger` and `lib/`, found through `$ORIGIN/lib`, with a desktop
  entry, AppStream metadata and icons under `share/`.

**One executable, a GUI and a command line.** `badger` opens the studio when
it is given no command, and runs a command when it is given one (`badger new`,
`badger run`, `badger test`). It is therefore one plain executable in the build
tree on every platform, run from a terminal as any toolchain is, its engine
library in `bin/lib` on macOS and Linux and beside it on Windows. The macOS
export assembles `Badger.app` around that executable instead of building the
bundle in the tree: opened from the Finder, the bundle starts the studio, and
from a terminal `Badger.app/Contents/MacOS/badger` takes every command. Its
run path names `@executable_path/../Frameworks` first, the bundle's library,
then `@executable_path/lib`, the build tree's. badger finds its files beside
itself, or in `../Resources` when it runs in a bundle.

**The engine.** The export carries the compiled engine in `Engine/`, or in
`Badger.app/Contents/Resources/Engine`: the libraries, the public headers, the
CMake package and `badger-pack`, as an install has them. `badger build`, `run`
and `test` link a [project in C](projects.md) with it, so that a compiler and
CMake are all it needs. The export's check has the extracted badger make four
projects, and build, test and run them. On Windows and Linux a CI job does so
again with nothing of this repository but the archive.

**badger's files.** The shader libraries the build writes (`bin/Shaders`,
`d3d12.tbsl` and the rest) travel in `Shaders/`, and badger's content
(`bin/Demo`: the studio's [layout files](gui.md#layout-files) and theme, each
demo's files, and the cards) in `Demo/`, beside the executable or in
`Badger.app/Contents/Resources`. A Release build compiles no shaders at run
time (`shaders.runtime_compile` is off), so it draws only with what the
libraries hold. The export's check requires each shader library and each file
of the content to match the build's, and `badger selftest` builds the home,
pause and options screens from the export's own content. CI then plays the
extracted Windows export on OpenGL, Vulkan and Direct3D, and the Linux export
on EGL, GLX and Vulkan, switching the graphics device while a demo is paused
(`--switch-renderer-on-pause`, [renderer](rhi.md)). Exports contain no
third-party packages, SDKs, tests, or sanitizer runtimes. macOS minimum
deployment is 13; Linux records the build's libc baseline. See
[release notes](release-notes.md) for current scope and signing limitations.

To generate and verify an export locally with Python 3.12+ already installed:

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
python3 tools/package_desktop.py --build build/release --output dist
```

The script stages the native files, validates metadata, runs `badger selftest`, creates
an archive, extracts it to a separate directory, and repeats validation and launch
without development library-path overrides. Windows also checks PE imports for
unwanted runtime dependencies; macOS verifies the bundle's ad-hoc signature.
Linux checks bundled library discovery and desktop metadata. Python's standard
library and tools supplied by the native SDK/OS perform packaging; no packages
are installed. Icons are original geometric assets generated reproducibly by
`python3 tools/make_icons.py`, without image libraries.

Use `gh config set git_protocol ssh --host github.com` and an SSH origin for Git
operations. GitHub API operations (such as creating releases) use `gh`'s normal
account or workflow token; GitHub does not expose those APIs over SSH.

The SDK checks additionally install the libraries, call the public ABI through
Python ctypes, compile/link/run an external static consumer, and build/run a
local FetchContent consumer. Both configurations must pass before publication.

## A program of one file

A program that is one executable ([decision 0055](decisions/0055-one-executable.md)) is
released by itself, without `badger`. The foundry demo is the first, and CI makes it for each
platform:

```sh
python3 tools/package_program.py --build build/release --program foundry --output dist --play vulkan
```

| Platform | `foundry-<version>-...` | Holds |
| --- | --- | --- |
| Windows | `windows-x86_64.zip` | `foundry.exe`, signed, with its version resources and icon; `streamline/`; the signing certificate |
| macOS | `macos-arm64.zip` | `Foundry.app`, signed ad hoc: the executable, the icon and `Info.plist` |
| Linux | `linux-x86_64.tar.gz` | `foundry`, and a desktop entry, AppStream metadata and icons under `share/` |

Each has the licenses, `NOTICE`, `README.txt` and `BUILD-INFO.json`. The script extracts what
it made and checks it: the metadata and the signature, that the executable is linked to
nothing but the system's base libraries (`tools/program_imports.py`), and that
`--selftest` finds it whole. `--play NAME` then draws with that graphics API and checks that
the picture shows something. It needs a display, and `--software` does it with no GPU.

**NVIDIA's libraries.** Where `tools/fetch_streamline.py` has put them in
`vendor/streamline/`, the Windows release has them in `streamline/` beside the executable,
with NVIDIA's licenses, each checked to be signed by NVIDIA; the README attributes them.
CI does not fetch them, so what it makes draws with the engine's own upscaler. Before a
release with them is published, read what NVIDIA's license asks
([DLSS](renderer.md#nvidia-dlss)): its marks in a game's credits, and notice before a commercial
release.

## Windows self-signing

Windows builds enable `TB_WINDOWS_SELF_SIGN=ON` by default. During CMake configure,
`scripts/windows/Sign-Binary.ps1` finds or programmatically creates an RSA-3072,
SHA-256 code-signing certificate for `CN=bluesentinelsec` in `Cert:\CurrentUser\My`.
Its generated private key is non-exportable. There are no prompts, paid services,
network calls, administrator requirements, or changes to certificate trust stores.
The identity is reused for that Windows user across builds and checkouts. Different
users/machines create their own identities; ephemeral CI runners create their own
per-job identities.

CMake invokes the script after linking each project-owned EXE, DLL, or module
library. This includes badger, the engine, tests, sanitizer binaries, and the two
external consumer test programs. Static archives, import libraries, headers, PDBs,
and toolchain-owned binaries are not signed. Signing failures stop the build.

The script writes public `self-signing.cer`, `signing.json`, and a thumbprint file
under `build/<configuration>/signing` (or the chosen binary directory). badger and
SDK archives include the public certificate and signing metadata. Packaging checks
signatures again after staging and extraction, accepting an untrusted chain only
when the embedded signer matches the explicitly supplied certificate. Unsigned,
modified, and unexpected-signer files fail verification. CI also tests certificate
reuse, explicit certificate selection, and signing opt-out.

To use an existing legitimate code-signing certificate, first make it and its
private key available in the current user's Personal certificate store. Then
configure with its thumbprint; its subject does not need to match our generated
certificate's subject:

```powershell
cmake -S . -B build/vs -G "Visual Studio 18 2026" -A x64 `
  -DTB_WINDOWS_SIGNING_THUMBPRINT=YOUR_CERTIFICATE_THUMBPRINT
cmake --build build/vs --config Release
```

To return to automatic local identity selection, clear that cache setting with
`-DTB_WINDOWS_SIGNING_THUMBPRINT=`. To opt out completely, configure with
`-DTB_WINDOWS_SELF_SIGN=OFF`. Opt-out builds can run normally; Windows release
packaging requires signed binaries and the public signing metadata.

Changing the selected certificate causes affected targets to rebuild and re-sign
on the next normal build, including with Visual Studio/MSBuild. CI exercises
certificate replacement in the same build directory without a clean build.

For a single file, the same script can create/reuse the default identity and sign
it directly:

```powershell
powershell -NoProfile -File scripts/windows/Sign-Binary.ps1 `
  -FilePath build/vs/bin/badger.exe
```

Self-signing is our ad-hoc distribution policy; it does not establish external
publisher trust. Certificate/private-key generation is local to the builder, and
only the public certificate ships. The certificate is valid for three years; an
expired selected identity fails with instructions to select a replacement. No
Microsoft Store packaging or submission is involved.
