# Dependencies: packages resolved, locked and cached

`badger/dependencies.h` is how a project takes code that others share
([decision 0036](decisions/0036-packages.md)): what its manifest asks for,
the versions there are, which one the build takes, the commit and checksum
that pin it in `badger.lock`, and a read-only copy of its source in the cache
under `BADGER_HOME`. It is a C API in the runtime; the commands that stand on
it (`badger get`, `update`, `tidy`, `outdated`, `vendor`) are #499's.

```c
tb_dependencies_options options = TB_DEPENDENCIES_OPTIONS_INIT;
tb_dependencies_resolution *resolution = NULL;
char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

if (tb_dependencies_resolve("/home/me/weather", &options, &resolution, message,
                            sizeof(message)) != TB_DEPENDENCIES_OK)
{
    tb_fmt_print_error("%s\n", message);   /* why, and what to do next */
    return 1;
}
for (size_t index = 0; index < tb_dependencies_resolution_count(resolution); index++)
{
    const tb_dependency_resolved *package = tb_dependencies_resolution_at(resolution, index);
    tb_fmt_print("%s %s in %s\n", package->module, package->version, package->directory);
}
tb_dependencies_resolution_destroy(resolution);
```

## Two layers

| Layer | Functions | What it decides |
| --- | --- | --- |
| Productivity | `tb_dependencies_resolve()` and its resolution | Everything below, in order: reads `project.json`, fetches what is missing, selects, checks against the lock and writes it. Each opinion is a field of `tb_dependencies_options`: the cache's directory, the source, the registry, offline, `locked`, which dependencies to update, and the selection's options |
| Primitive | `tb_dependencies_manifest_*` | Reads what a manifest says of packages; adds, moves and removes a dependency in a document |
| Primitive | `tb_dependencies_tag_version()`, `tb_dependencies_tag_name()` | Whether a tag is a version of a package, and the tag of a version |
| Primitive | `tb_dependencies_split_module()`, `tb_dependencies_repository_url()` | A module path's repository and directory; the URL git is given |
| Primitive | `tb_dependency_source`, `tb_dependencies_git_*`, `tb_dependencies_memory_*` | Where tags, files and trees come from |
| Primitive | `tb_dependencies_hash_content()`, `tb_dependencies_checksum_files()`, `tb_dependencies_checksum_directory()` | The checksum of a package's source |
| Primitive | `tb_dependencies_select()` and its selection | Minimal version selection over a graph the caller supplies |
| Primitive | `tb_dependencies_lock_*` | The lock file, read, written, changed and compared |
| Primitive | `tb_dependencies_home()`, `tb_dependencies_cache_*` | Where the cache is, and a commit's tree in it, filled and verified |

Every primitive works alone: selection needs no source, the lock no cache,
the checksum no git. The productivity call is built from them and nothing
else, so a tool that wants one decision of its own (a cache of its own, a
source over HTTP, selection for another platform) replaces that one field
and keeps the rest.

## The manifest

A package is a directory with a `project.json` whose type is `library`,
named by its module path. Version 3 of the manifest adds these keys, each
described in [the data model](data-model.md#dependency); a version 2 file is
migrated with nothing moved.

```json
{
  "format": "badger-project",
  "version": 4,
  "type": "library",
  "name": "Kit",
  "id": "io.github.someone.kit",
  "module": "github.com/someone/kit",
  "project_version": "1.4.0",
  "license": "MIT",
  "engine": "0.2.0",
  "dependencies": [
    {"module": "github.com/someone/fast", "version": "2.1.0", "link": "shared", "libraries": ["simd"]}
  ],
  "test_dependencies": [
    {"module": "github.com/someone/check", "version": "0.3.0", "link": "static", "libraries": []}
  ],
  "platform_dependencies": {
    "windows": [],
    "macos": [],
    "linux": [{"module": "github.com/someone/wayland", "version": "1.0.0", "link": "static", "libraries": []}]
  },
  "libraries": [
    {"name": "kit", "kind": "ruby", "entry": "lib/kit.rb", "target": ""},
    {"name": "kit_fast", "kind": "native", "entry": "", "target": "kit_fast"}
  ],
  "retract": [{"version": "1.1.0", "reason": "it deletes saves"}],
  "replace": [{"module": "github.com/someone/fast", "directory": "../fast"}],
  "packages": [{"directory": "audio", "release": "alone"}]
}
```

- **`packages`** is for a repository's root: the packages it holds in
  directories. A root that lists them is not a package itself. Each member
  names its own module path in its own manifest, and is found by that name,
  so an author may move it.
- **`replace`** counts only in the project being resolved, as Go's does.
- Every fault is a diagnostic with its file, line and JSON path, as the data
  model gives them: a module path that is not one, a version that is not a
  semantic version, a package directory outside its repository.

## Versions and module paths

A repository's tags are its versions. `v1.2.0` is a version of every package
that releases with the repository; `audio/v1.2.0` is a version of the package
in `audio`, which releases alone. A package releases alone when any tag of
its repository has its directory before the version; every other tag is
ignored, and so is a version with build metadata. Before 1.0.0 a version
promises nothing; the major version is what one program may not hold two of.

On `github.com`, `gitlab.com`, `codeberg.org` and `bitbucket.org` a
repository is a module path's first three elements; on another host the
longest prefix the source lists tags for is. A repository is fetched from
`https://<repository>.git`, and git's own `url.<base>.insteadOf` maps that to
SSH, a mirror or a local directory: `badger` keeps no mapping of its own.

## Sources

A source is a table of three functions: the tags of a repository with their
commits, a file of a repository at a commit, and a commit's whole tree into a
directory with the files it made executable.

- **git** (`tb_dependencies_git_create()`) runs the developer's own `git`
  through a version-control backend (`badger/vcs.h`), whose table gained
  `list_tags`, `fetch_commit`, `read_file` and `export_tree` in its version 2.
  It runs `git ls-remote --tags`, fetches one commit at depth 1 into a bare
  repository of its own in `<cache>/git/<repository>.git`, and exports a tree
  with `read-tree` and `checkout-index` into a private index: no hook runs, no
  line ending is converted, a link becomes a file of its target, and nothing
  is checked out into a project. Authentication is git's, however the
  developer set it up.
- **memory** (`tb_dependencies_memory_create()`) holds repositories of files
  and tags added by calls, for tests and tools; it counts what it is asked,
  so a test proves that an offline resolution asks nothing.

## The checksum

A package's checksum is `sha256:` and the SHA-256 of a listing of its files,
one line each, sorted by path:

```
<SHA-256 of the file's bytes, in hex> <x if executable, else -> <path from the package's root>
```

`.git` is left out. A file with no zero byte in its first 8000 is text, as
git decides, and each `\r\n` of it is hashed as `\n`, so a checkout that
converted line endings gives the same checksum. Times and the platform never
enter it: whether a file is executable comes from the repository's modes,
kept beside the tree in the cache, never from the file system, which on
Windows has no such bit. The tests check fixed values, so every platform must
give them.

A package's files are everything under its directory, packages in
directories below it included: the lock pins a commit too, so nothing is
lost by counting them.

## Selection

`tb_dependencies_select()` is Go's minimal version selection. Every version
reached is asked for its manifest; each package gets the highest version
anything in the build asks for, and the build is what the root reaches
through the versions selected.

| Rule | What happens |
| --- | --- |
| Highest wins | A diamond takes the highest version any dependent asks for, never a newer one no one asked for |
| One major | Two major versions of a package asked for by the build are refused, naming both dependents and both versions |
| Retraction | A version that the newest release of its package retracts is passed over for the lowest later one of its major that is not; the selection says which was skipped and why. With none left, it is refused with the reason |
| Engine | A package whose `engine` is a release above this engine's version is refused with the version it needs. One that names `latest`, a commit or a directory asks for none |
| Tests | The root's `test_dependencies` are followed, and marked test-only when nothing else reaches them; another package's never are |
| Platforms | `platform_dependencies` of the platform selected for, the host's by default, are followed |
| Replace | The root's `replace` takes a package's manifest from a directory, whatever version is asked |
| Libraries | A library an importer names that the version selected does not offer is refused before anything is built |
| Kind and link | A package with any native library is native; it is linked shared when anything that uses it asks so, statically otherwise |

A selection given a lock does not ask again whether a version that lock pins
is retracted, so a build of a locked project with its cache filled asks the
source nothing.

## The lock

`badger.lock` sits beside `project.json`. It is written with its packages in
the order of module paths and each one's keys in one order, so a diff of it
is the change:

```json
{
  "format": "badger-lock",
  "version": 1,
  "packages": [
    {
      "module": "github.com/someone/kit",
      "version": "1.4.0",
      "commit": "9fceb02d0ae598e95dc970b74767f19372d61af8",
      "checksum": "sha256:d79d439c8363a181a8d4aafdf6947689c3733b95f5cc4141d2c3788f5e6fc800",
      "kind": "ruby"
    },
    {
      "module": "github.com/someone/fast",
      "version": "2.1.0",
      "commit": "1f7a2b0c5d9e8f7a6b5c4d3e2f1a0b9c8d7e6f5a",
      "checksum": "sha256:1ebc804ab1aad1bc7c06dc3adc7bb9974b529a155b627394e0425889e3d1339c",
      "kind": "native",
      "link": "static"
    }
  ]
}
```

A package taken from a directory by `replace` is never locked. A version the
lock pins to one commit whose tag now names another, and a source whose
checksum is not the lock's, are `TB_DEPENDENCIES_CHECKSUM_MISMATCH`, never
accepted: a moved tag or a rewritten repository is caught.

## The cache

The cache is `cache` in `tb_dependencies_home()`: `BADGER_HOME` when it is
set, else `.badger` in the user's home directory (`HOME`, else
`USERPROFILE`). Every primitive takes its directory as an argument and so
does the productivity call (`options.cache`), so tests never touch the real
one.

```
<cache>/git/<repository>.git                     bare repositories git fetches into
<cache>/source/<repository>/<commit>/            a commit's tree, read-only, shared by its packages
<cache>/source/<repository>/<commit>.executables the tree's executable files, a path a line
<cache>/versions/<module>/@v/<version>.json      a version's manifest
<cache>/versions/<module>/@v/<version>.info      its commit, repository and directory, a line each
```

A tree is exported beside its place under a unique name, its listing written,
its files made read-only (`tb_fs_set_read_only()`), and then renamed into
place whole: two processes that fill the same commit at once both succeed,
and nothing ever reads a part of a tree. A version's files are written with
`tb_fs_replace_file_cached()`, the manifest before the file a reader goes by.
A version once in the cache is not asked of the source again, as Go treats a
version as immutable; the lock's checksum is what proves the source.

## Resolving a project

`tb_dependencies_resolve()`:

1. Reads `project.json` through the data model (checked as an editor checks
   it) and `badger.lock`, if there is one.
2. With an update, moves each dependency it names to the newest release of
   its major, and writes the manifest when all else succeeds. An update moves
   the project's own dependencies; others move as they require.
3. Selects, over a graph whose versions are the repositories' tags and whose
   manifests are read from the cache or the source.
4. Puts each package's commit in the cache and computes its checksum; a
   version the lock holds must have its commit and checksum.
5. Compares the new lock with the old. With `locked`, any change is
   `TB_DEPENDENCIES_LOCKED`, naming the first, and nothing is written;
   otherwise a changed lock is written whole.

The resolution lists every package with its version, the directory of its
source, its commit and checksum, whether it is test-only, and what changed:
new, moved (with the version before), unchanged, replaced, or removed.

| Option | Default | What it does |
| --- | --- | --- |
| `cache` | `<home>/cache` | Where the cache is |
| `source` | git, its stores in `<cache>/git` | Where packages come from |
| `registry` | one made for the call | The data model's types |
| `offline` | false | Fetches nothing; what is not cached is `TB_DEPENDENCIES_OFFLINE` |
| `locked` | false | Refuses any change to the lock |
| `update`, `modules` | none | Which dependencies move to their newest release |
| `select` | the host's platform, this engine, tests included | How to select |

## What the next slices call

- **The commands (#499):** `badger get` sets a dependency with
  `tb_dependencies_manifest_set()`, saves the document, and resolves;
  `update` resolves with `TB_DEPENDENCIES_UPDATE_ALL` or `_SOME`; `tidy`
  removes with `tb_dependencies_manifest_remove()` and resolves, the removed
  packages listed as such; `outdated` asks the versions of each package, as
  the graph's `versions` does; `vendor` copies each resolved package's
  `directory`; `build` and `run` resolve with `locked` in CI and `offline`
  where asked.
- **`require` of a dependency from Ruby:** a resolved package's `directory`,
  and its manifest's libraries' `entry`.
- **Native modules' FetchContent (#744):** each native package of the
  resolution, with its commit, `link` and the library's `target`.
- **Exports (#745):** the resolution's packages that are not `test_only`, and
  each manifest's `license`.
