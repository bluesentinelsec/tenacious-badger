/** @file dependencies.h
 * @brief A project's dependencies on packages: read from its manifest,
 * versioned by git tags, fetched into a cache, chosen by minimal version
 * selection, pinned in `badger.lock`, and checked against a checksum of
 * their source (decision 0036).
 *
 * A **package** is a directory with a `project.json`, named by its module
 * path (`github.com/someone/kit/audio`) and versioned as a whole. Its
 * repository's tags are its versions: `v1.2.0` for packages that release
 * with the repository, `audio/v1.2.0` for one that releases alone in
 * `audio/`. Every package of a build gets the highest version that anything
 * in the build asks for (Go's minimal version selection), Ruby and native
 * packages alike, and the lock pins each to a commit and a checksum.
 *
 * **Primitives**, each usable alone:
 * - the manifest's dependencies, read from a project document
 *   (tb_dependencies_manifest_read()) and changed in one
 *   (tb_dependencies_manifest_set(), tb_dependencies_manifest_remove());
 * - versions from tags (tb_dependencies_tag_version(),
 *   tb_dependencies_tag_name());
 * - module paths split into a repository and a directory
 *   (tb_dependencies_split_module(), tb_dependencies_repository_url());
 * - a source of versions, a function table (#tb_dependency_source), with two
 *   implementations: git, the developer's own, run as a child process
 *   through badger/vcs.h (tb_dependencies_git_create()), and one in memory
 *   (tb_dependencies_memory_create());
 * - the checksum of a package's source (tb_dependencies_checksum_files(),
 *   tb_dependencies_checksum_directory());
 * - minimal version selection over a graph the caller supplies
 *   (tb_dependencies_select());
 * - the lock file (tb_dependencies_lock_read(), tb_dependencies_lock_write());
 * - the cache under `BADGER_HOME` (tb_dependencies_cache_fill(),
 *   tb_dependencies_cache_verify()).
 *
 * **Productivity:** tb_dependencies_resolve() takes a project's directory
 * and leaves it resolved: what is missing fetched into the cache, the graph
 * selected, the lock written or checked, and every package listed with its
 * version, its directory and what changed. It is built from the primitives
 * above and nothing else; each opinion it holds is a field of
 * #tb_dependencies_options. `badger get`, `update`, `tidy`, `outdated`,
 * `build` and `run` stand on it.
 *
 * @code
 * tb_dependencies_options options = TB_DEPENDENCIES_OPTIONS_INIT;
 * tb_dependencies_resolution *resolution = NULL;
 * char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
 * if (tb_dependencies_resolve("/home/me/weather", &options, &resolution, message,
 *                             sizeof(message)) != TB_DEPENDENCIES_OK)
 * {
 *     tb_fmt_print_error("%s\n", message);
 * }
 * for (size_t index = 0; index < tb_dependencies_resolution_count(resolution); index++)
 * {
 *     const tb_dependency_resolved *package = tb_dependencies_resolution_at(resolution, index);
 *     tb_fmt_print("%s %s in %s\n", package->module, package->version, package->directory);
 * }
 * tb_dependencies_resolution_destroy(resolution);
 * @endcode
 *
 * @par Threading
 * Functions that take no object are thread-safe. An object (a manifest, a
 * selection, a lock, a resolution, a source) is externally synchronized:
 * one thread uses it at a time. The cache is shared by processes: what is
 * written to it is written whole, then renamed into place, so two processes
 * that fill it at once never see a part of an entry.
 */
#ifndef TB_DEPENDENCIES_H
#define TB_DEPENDENCIES_H

#include "badger/api.h"
#include "badger/data.h"
#include "badger/semver.h"
#include "badger/sha256.h"
#include "badger/stream.h"
#include "badger/vcs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The name of a project's lock file, beside its `project.json`. */
#define TB_DEPENDENCIES_LOCK_FILE_NAME "badger.lock"

/** @brief Bytes enough for a message of this module. */
#define TB_DEPENDENCIES_MESSAGE_CAPACITY 1024

/** @brief Bytes of a checksum's text, `sha256:` and 64 hexadecimal digits, with its NUL. */
#define TB_DEPENDENCIES_CHECKSUM_CAPACITY 72

/** @brief Bytes enough for a path this module makes, with its NUL. */
#define TB_DEPENDENCIES_PATH_CAPACITY 4096

/** @brief Why an operation on dependencies failed. */
typedef enum tb_dependencies_result
{
    TB_DEPENDENCIES_OK,        /**< Success. */
    TB_DEPENDENCIES_INVALID,   /**< An argument or an input is malformed: a manifest with errors, a
                                  lock that is not one, a module path or a version that is not one. */
    TB_DEPENDENCIES_NOT_FOUND, /**< A package, a version, a library or a file is not there. */
    TB_DEPENDENCIES_CONFLICT,  /**< Two major versions of one package are asked for. */
    TB_DEPENDENCIES_RETRACTED, /**< Every version that would do is retracted. */
    TB_DEPENDENCIES_ENGINE_TOO_OLD,    /**< A package needs a newer engine than this one. */
    TB_DEPENDENCIES_CHECKSUM_MISMATCH, /**< Source does not match the checksum or the commit locked
                                          for it: a moved tag, or a rewritten repository. */
    TB_DEPENDENCIES_LOCKED,            /**< The lock would change, and changing it was refused. */
    TB_DEPENDENCIES_OFFLINE,       /**< What is needed is not in the cache, and fetching is off. */
    TB_DEPENDENCIES_UNAVAILABLE,   /**< The source cannot be used here: git is not installed. */
    TB_DEPENDENCIES_SOURCE_FAILED, /**< The source failed: the network, authentication, git. */
    TB_DEPENDENCIES_TOO_LARGE,     /**< A path or a file is over a limit. */
    TB_DEPENDENCIES_OS_ERROR       /**< The file system refused: see the message. */
} tb_dependencies_result;

/**
 * @brief Name a result, for a log or a message: "checksum mismatch".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL.
 */
TB_API const char *tb_dependencies_result_name(tb_dependencies_result result);

/* -------------------------------------------------------------------------
 * The manifest's dependencies. Primitive.
 * ------------------------------------------------------------------------- */

/** @brief How a native package is linked into the program that uses it. */
typedef enum tb_dependency_link
{
    TB_DEPENDENCY_LINK_STATIC, /**< Into the program: the default (decision 0036). */
    TB_DEPENDENCY_LINK_SHARED  /**< As a shared library beside it. */
} tb_dependency_link;

/** @brief When a dependency is part of a build. */
typedef enum tb_dependency_scope
{
    TB_DEPENDENCY_SCOPE_BUILD,   /**< Always: `dependencies`. */
    TB_DEPENDENCY_SCOPE_TEST,    /**< For the project's tests only, never shipped:
                                    `test_dependencies`. */
    TB_DEPENDENCY_SCOPE_WINDOWS, /**< On Windows only: `platform_dependencies.windows`. */
    TB_DEPENDENCY_SCOPE_MACOS,   /**< On macOS only: `platform_dependencies.macos`. */
    TB_DEPENDENCY_SCOPE_LINUX    /**< On Linux only: `platform_dependencies.linux`. */
} tb_dependency_scope;

/** @brief What a library of a package is. */
typedef enum tb_dependency_kind
{
    TB_DEPENDENCY_RUBY,  /**< Ruby code, embedded in what uses it. */
    TB_DEPENDENCY_NATIVE /**< A native module of C, built by CMake (decision 0033). */
} tb_dependency_kind;

/** @brief A dependency, as a manifest asks for it. Its strings are its manifest's. */
typedef struct tb_dependency
{
    const char *module;           /**< The package's module path: `github.com/someone/kit/audio`. */
    const char *version;          /**< The version asked for, a semantic version: `1.2.0`. */
    tb_dependency_link link;      /**< How a native package is linked; ignored for Ruby. */
    tb_dependency_scope scope;    /**< When it is part of a build. */
    const char *const *libraries; /**< The libraries it takes, by name; none for all. */
    size_t library_count;         /**< Number of `libraries`. */
} tb_dependency;

/** @brief A library a package offers. Its strings are its manifest's. */
typedef struct tb_dependency_library
{
    const char *name;        /**< Its name, which an importer takes it by. */
    tb_dependency_kind kind; /**< Ruby or native. */
    const char *entry;       /**< For Ruby: the file required, from the package's root. */
    const char *target;      /**< For native: its CMake target. */
} tb_dependency_library;

/** @brief A version not to use, and why (Go's `retract`). Its strings are its manifest's. */
typedef struct tb_dependency_retraction
{
    const char *version; /**< The version retracted. */
    const char *reason;  /**< Why, for a message; may be empty. */
} tb_dependency_retraction;

/** @brief A package taken from a local directory, for development (Go's `replace`). */
typedef struct tb_dependency_replacement
{
    const char *module;    /**< The module path replaced. */
    const char *directory; /**< The directory, relative to the manifest's or absolute. */
} tb_dependency_replacement;

/** @brief A package a repository's root manifest lists, by its directory. */
typedef struct tb_dependency_member
{
    const char *directory; /**< Its directory, relative to the repository's root: `audio`. */
    bool releases_alone;   /**< Tagged `audio/v1.2.0`, rather than with the repository. */
} tb_dependency_member;

/**
 * @brief What a manifest says of packages: its identity and the dependencies
 * of every scope. Zero-initialize with #TB_DEPENDENCY_MANIFEST_INIT; release
 * with tb_dependencies_manifest_release(). Every string and array belongs to
 * it, valid until it is released.
 */
typedef struct tb_dependency_manifest
{
    const char *module;  /**< Its module path; empty for none. */
    const char *type;    /**< Its project type: `library`, `app`, `tool` or `plugin`. */
    const char *version; /**< Its `project_version`. */
    const char *license; /**< Its `license`; empty for none. */
    const char *engine;  /**< The engine it names; a release is the lowest it works with. */
    const tb_dependency *dependencies;      /**< Every dependency, of every scope, in file order. */
    size_t dependency_count;                /**< Number of `dependencies`. */
    const tb_dependency_library *libraries; /**< The libraries it offers. */
    size_t library_count;                   /**< Number of `libraries`. */
    const tb_dependency_retraction *retractions;   /**< Versions of it not to use. */
    size_t retraction_count;                       /**< Number of `retractions`. */
    const tb_dependency_replacement *replacements; /**< Packages it takes from directories. */
    size_t replacement_count;                      /**< Number of `replacements`. */
    const tb_dependency_member *members; /**< The packages of its repository, at its root. */
    size_t member_count;                 /**< Number of `members`. */
    void *storage;                       /**< Private: what the strings live in. */
} tb_dependency_manifest;

/** @brief A manifest before it is read. */
#define TB_DEPENDENCY_MANIFEST_INIT                                                                \
    {NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL}

/**
 * @brief Read a manifest's packages from a project document of the data
 * model (`badger-project`), as tb_project_load() or tb_data_load() gave it.
 * @param document Required; read, not kept.
 * @param[out] manifest Required, as #TB_DEPENDENCY_MANIFEST_INIT; filled, the caller's to release
 * with tb_dependencies_manifest_release(). Never fails.
 * @par Errors Running out of memory ends the process.
 */
TB_API void tb_dependencies_manifest_from_document(tb_data_document *document,
                                                   tb_dependency_manifest *manifest);

/**
 * @brief Read a manifest from the text of a `project.json`: load it through
 * the data model, which migrates an older file and checks every key, then
 * take its packages.
 *
 * It is checked as an editor checks a file (#TB_DATA_STAGE_EDIT): a missing
 * required value, such as a package's `id`, is a warning, not an error.
 * @param registry Required; with the engine's types (tb_data_register_engine()).
 * @param text The file's text; NULL only at length zero. Copied.
 * @param length Bytes of `text`.
 * @param file_name The file's name, for diagnostics; NULL for none.
 * @param[out] manifest Required, as #TB_DEPENDENCY_MANIFEST_INIT; filled on success, the caller's
 * to release with tb_dependencies_manifest_release(); left so on failure.
 * @param diagnostics Optional; every error and warning, each with its line.
 * @return OK, or INVALID for a file with errors, said in the diagnostics.
 */
TB_API tb_dependencies_result tb_dependencies_manifest_read(const tb_data_registry *registry,
                                                            const char *text, size_t length,
                                                            const char *file_name,
                                                            tb_dependency_manifest *manifest,
                                                            tb_data_diagnostics *diagnostics);

/**
 * @brief Release what a manifest holds, and make it #TB_DEPENDENCY_MANIFEST_INIT.
 * @param manifest Required; one never read is accepted.
 */
TB_API void tb_dependencies_manifest_release(tb_dependency_manifest *manifest);

/**
 * @brief Add a dependency to a project document, or move the one of its
 * module and scope to the version, link and libraries given, as `badger get`
 * does; save the document with tb_data_save() to write the file.
 * @param document Required; a `badger-project` document.
 * @param dependency Required; its module a module path and its version a
 * semantic version. Copied.
 * @return OK; INVALID for a module path or a version that is not one, or a document of another
 * format.
 */
TB_API tb_dependencies_result tb_dependencies_manifest_set(tb_data_document *document,
                                                           const tb_dependency *dependency);

/**
 * @brief Take a dependency out of a project document, from every scope, as
 * `badger tidy` does.
 * @param document Required; a `badger-project` document. @param module Required.
 * @return Whether the document named it.
 */
TB_API bool tb_dependencies_manifest_remove(tb_data_document *document, const char *module);

/* -------------------------------------------------------------------------
 * Versions from tags, and module paths. Primitive.
 * ------------------------------------------------------------------------- */

/**
 * @brief Whether a tag is a version of a package, and which.
 *
 * A package that releases with its repository has tags `v1.2.0`; one that
 * releases alone in a directory has tags with the directory before them,
 * `audio/v1.2.0`. Any other tag, and a version with build metadata, is not
 * a version.
 * @param tag The tag's name, without `refs/tags/`; required.
 * @param directory The package's directory when it releases alone, `audio`;
 * NULL or empty for one that releases with its repository.
 * @param[out] version Required; the version on true, pointing into `tag`; #TB_SEMVER_INIT on false.
 * @return Whether `tag` is a version of the package.
 */
TB_API bool tb_dependencies_tag_version(const char *tag, const char *directory, tb_semver *version);

/**
 * @brief The tag of a version of a package: `v1.2.0`, or `audio/v1.2.0`.
 * @param directory As tb_dependencies_tag_version(). @param version Required; `1.2.0`.
 * @param[out] buffer Required; the tag, terminated, when it fits. @param capacity Bytes of
 * `buffer`.
 * @return Whether it fit.
 */
TB_API bool tb_dependencies_tag_name(const char *directory, const char *version, char *buffer,
                                     size_t capacity);

/** @brief A tag, for a function that lists them. */
typedef void tb_dependency_tag_visitor(void *context, const char *tag, const char *commit);

/* Declared below. */
typedef struct tb_dependency_source tb_dependency_source;

/**
 * @brief Split a module path into its repository and the package's directory
 * in it: `github.com/someone/kit/audio` is the repository
 * `github.com/someone/kit` and the directory `audio`.
 *
 * On `github.com`, `gitlab.com`, `codeberg.org` and `bitbucket.org` a
 * repository is the first three elements. On another host, the longest
 * prefix that the source says is a repository is, tried longest first, as Go
 * tries them.
 * @param module Required; a module path (tb_name_check_module()).
 * @param source Optional; asked of another host. NULL takes the whole path
 * as the repository there.
 * @param[out] repository Required; terminated. @param repository_capacity Bytes of it.
 * @param[out] directory Required; terminated; empty for the repository's root.
 * @param directory_capacity Bytes of it.
 * @param[out] message Optional; on failure, why. @param message_capacity Bytes of it.
 * @return OK; INVALID for a path that is not a module path, or too short for its host; NOT_FOUND
 * when no prefix is a repository; TOO_LARGE when a buffer is too small.
 */
TB_API tb_dependencies_result
tb_dependencies_split_module(const char *module, const tb_dependency_source *source,
                             char *repository, size_t repository_capacity, char *directory,
                             size_t directory_capacity, char *message, size_t message_capacity);

/**
 * @brief The URL `badger` fetches a repository from: `https://<repository>.git`.
 * git's own `url.<base>.insteadOf` maps it to SSH, or to a local directory,
 * so `badger` keeps no mapping of its own.
 * @param repository Required: `github.com/someone/kit`.
 * @param[out] buffer Required. @param capacity Bytes of `buffer`.
 * @return Whether it fit.
 */
TB_API bool tb_dependencies_repository_url(const char *repository, char *buffer, size_t capacity);

/* -------------------------------------------------------------------------
 * A source of versions. Primitive.
 * ------------------------------------------------------------------------- */

/** @brief A path of a tree, for a function that names some. */
typedef void tb_dependency_path_visitor(void *context, const char *path);

/**
 * @brief Where packages come from: a table of what fetching needs of a
 * repository, by its name without a scheme (`github.com/someone/kit`).
 *
 * Each function writes why it failed to `message`, terminated, when it fails.
 */
struct tb_dependency_source
{
    const char *name; /**< Its name, for messages: "git", "memory". */
    uint32_t version; /**< The version of the table's contract it was written for; 1. */
    void *context;    /**< Given to every function. */
    /** Visit every tag of a repository with the commit it names, peeled.
     * Required. NOT_FOUND when there is no such repository; UNAVAILABLE or
     * SOURCE_FAILED when it could not be asked. */
    tb_dependencies_result (*list_tags)(void *context, const char *repository,
                                        tb_dependency_tag_visitor *visit, void *visit_context,
                                        char *message, size_t capacity);
    /** Read a file of a repository at a commit, `path` from its root with
     * `/` between names. Required. On OK, `*text` is the caller's, for
     * tb_free(), terminated, `*length` bytes before the terminator.
     * NOT_FOUND when the commit has no such file. */
    tb_dependencies_result (*read_file)(void *context, const char *repository, const char *commit,
                                        const char *path, char **text, size_t *length,
                                        char *message, size_t capacity);
    /** Write a repository's whole tree at a commit into `directory`, an
     * existing empty directory, and visit each file it made executable.
     * Required. Runs nothing of the repository's, and leaves no metadata of
     * the source in `directory`. */
    tb_dependencies_result (*export_tree)(void *context, const char *repository, const char *commit,
                                          const char *directory,
                                          tb_dependency_path_visitor *executable,
                                          void *visit_context, char *message, size_t capacity);
};

/** @brief A source that runs git, as #tb_dependency_source. Opaque. */
typedef struct tb_dependency_git tb_dependency_git;

/**
 * @brief Make a source that runs the developer's own `git` through a
 * version-control backend: `git ls-remote` for tags, a fetch of one commit
 * into a bare repository kept in `store`, and an export of a commit's tree.
 * It runs no hook, and writes nothing into a project.
 * @param backend Required; with list_tags, fetch_commit, read_file and export_tree, as
 * tb_vcs_git() has. Borrowed while the source lives.
 * @param store Required; the directory its bare repositories are kept in, made when missing:
 * `<cache>/git`. Copied.
 * @return The source; never NULL. Release it with tb_dependencies_git_destroy().
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_dependency_git *tb_dependencies_git_create(const tb_vcs_backend *backend,
                                                     const char *store);

/** @brief Release a git source. @param git A source, or NULL to do nothing. */
TB_API void tb_dependencies_git_destroy(tb_dependency_git *git);

/**
 * @brief A git source's table. @param git Required.
 * @return The table, the source's, valid until it is destroyed. Never NULL.
 */
TB_API const tb_dependency_source *tb_dependencies_git_source(tb_dependency_git *git);

/** @brief A source held in memory, for tests and tools, as #tb_dependency_source. Opaque. */
typedef struct tb_dependency_memory tb_dependency_memory;

/**
 * @brief Make an empty source in memory: repositories of files at commits,
 * and tags that name the commits, each added by a call.
 * @return The source; never NULL. Release it with tb_dependencies_memory_destroy().
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_dependency_memory *tb_dependencies_memory_create(void);

/** @brief Release a source in memory. @param memory A source, or NULL to do nothing. */
TB_API void tb_dependencies_memory_destroy(tb_dependency_memory *memory);

/**
 * @brief Put a file into a repository at a commit, making both when they are new.
 * @param memory Required. @param repository Required: `github.com/someone/kit`.
 * @param commit Required; any name. @param path Required; from the root, `/` between names.
 * @param text Required; copied. @param executable Whether it is exported executable.
 */
TB_API void tb_dependencies_memory_add_file(tb_dependency_memory *memory, const char *repository,
                                            const char *commit, const char *path, const char *text,
                                            bool executable);

/**
 * @brief Tag a commit of a repository, or move the tag of that name to it.
 * @param memory Required. @param repository Required. @param tag Required: `v1.2.0`.
 * @param commit Required.
 */
TB_API void tb_dependencies_memory_add_tag(tb_dependency_memory *memory, const char *repository,
                                           const char *tag, const char *commit);

/**
 * @brief How many times the source has been asked anything, to check that
 * an offline resolution asks nothing.
 * @param memory Required. @return The count.
 */
TB_API size_t tb_dependencies_memory_calls(const tb_dependency_memory *memory);

/**
 * @brief A source in memory's table. @param memory Required.
 * @return The table, the source's, valid until it is destroyed. Never NULL.
 */
TB_API const tb_dependency_source *tb_dependencies_memory_source(tb_dependency_memory *memory);

/* -------------------------------------------------------------------------
 * The checksum of a package's source. Primitive.
 * ------------------------------------------------------------------------- */

/** @brief A file of a package, for its checksum. */
typedef struct tb_dependency_file
{
    const char *path;               /**< From the package's root, `/` between names; borrowed. */
    bool executable;                /**< Whether it is executable. */
    uint8_t digest[TB_SHA256_SIZE]; /**< tb_dependencies_hash_content() of its bytes. */
} tb_dependency_file;

/**
 * @brief Hash a file's bytes for a checksum, the same on every platform:
 * a file with no zero byte in its first 8000 is text, as git decides, and
 * each `\r\n` of a text is hashed as `\n`, so that a checkout that converted
 * its line endings hashes as one that did not.
 * @param bytes NULL only at length zero. @param length Bytes of `bytes`.
 * @param[out] digest Required.
 */
TB_API void tb_dependencies_hash_content(const void *bytes, size_t length,
                                         uint8_t digest[TB_SHA256_SIZE]);

/**
 * @brief The checksum of a package's files: the SHA-256 of their listing, a
 * line `<digest in hex> <x or -> <path>\n` for each, sorted by path, written
 * `sha256:<hex>`. Nothing of the platform, the files' times or their line
 * endings enters it.
 * @param files Required unless `count` is 0; sorted in place.
 * @param count Number of `files`.
 * @param[out] checksum Required; terminated.
 * @return OK; INVALID for two files of one path, or a path that is empty, absolute, or holds a
 * `\` or a line break.
 */
TB_API tb_dependencies_result tb_dependencies_checksum_files(
    tb_dependency_file *files, size_t count, char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY]);

/** @brief Whether the file at `path`, from a package's root, is executable. */
typedef bool tb_dependency_executable_function(void *context, const char *path);

/**
 * @brief The checksum of a directory's files, as tb_dependencies_checksum_files()
 * says, every directory named `.git` left out.
 * @param directory Required. @param executable Optional; says which files are executable. NULL
 * for none: the platform is not asked, so that every platform gives the same checksum.
 * @param context Given to `executable`.
 * @param[out] checksum Required; terminated.
 * @param[out] message Optional; on failure, why. @param message_capacity Bytes of it.
 * @return OK; NOT_FOUND for a directory not there; TOO_LARGE for a path too long; OS_ERROR for a
 * file that could not be read.
 */
TB_API tb_dependencies_result tb_dependencies_checksum_directory(
    const char *directory, tb_dependency_executable_function *executable, void *context,
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY], char *message, size_t message_capacity);

/* -------------------------------------------------------------------------
 * Minimal version selection. Primitive.
 * ------------------------------------------------------------------------- */

/** @brief A version of a package there is, for a function that lists them. */
typedef void tb_dependency_version_visitor(void *context, const char *version);

/**
 * @brief The packages selection may ask about, as a table: what versions
 * there are, and what each version's manifest says.
 */
typedef struct tb_dependency_graph
{
    void *context; /**< Given to every function. */
    /** Visit every version of a package there is. Required. */
    tb_dependencies_result (*versions)(void *context, const char *module,
                                       tb_dependency_version_visitor *visit, void *visit_context,
                                       char *message, size_t capacity);
    /** Give the manifest of a package at a version, or, with `directory`
     * not NULL, the manifest in that directory, for a replacement. Required.
     * `*manifest` is the graph's, valid until the selection is destroyed. */
    tb_dependencies_result (*manifest)(void *context, const char *module, const char *version,
                                       const char *directory,
                                       const tb_dependency_manifest **manifest, char *message,
                                       size_t capacity);
} tb_dependency_graph;

/** @brief A platform, whose dependencies are followed. */
typedef enum tb_dependency_platform
{
    TB_DEPENDENCY_PLATFORM_HOST,    /**< The one this program runs on. */
    TB_DEPENDENCY_PLATFORM_WINDOWS, /**< Windows. */
    TB_DEPENDENCY_PLATFORM_MACOS,   /**< macOS. */
    TB_DEPENDENCY_PLATFORM_LINUX    /**< Linux. */
} tb_dependency_platform;

/** @brief How to select. Zero-initialize with #TB_DEPENDENCY_SELECT_OPTIONS_INIT. */
typedef struct tb_dependency_select_options
{
    /** The platform whose `platform_dependencies` are followed. */
    tb_dependency_platform platform;
    /** The engine's version, which a package's `engine` may not be above;
     * NULL for this runtime's (tb_runtime_version_string()). Borrowed. */
    const char *engine_version;
    /** Leave out the root's test dependencies, as a build that ships does.
     * Those of other packages are never followed. */
    bool without_tests;
    /** A lock whose versions were checked when they were pinned: a package
     * selected at the version this lock pins is not asked again whether it
     * is retracted, so that a build of a locked project asks the source
     * nothing. NULL asks of every package. Borrowed for the call. */
    const struct tb_dependency_lock *lock;
} tb_dependency_select_options;

/** @brief Options with every field at its default. */
#define TB_DEPENDENCY_SELECT_OPTIONS_INIT {TB_DEPENDENCY_PLATFORM_HOST, NULL, false, NULL}

/** @brief A package selected. Its strings are its selection's. */
typedef struct tb_dependency_selected
{
    const char *module;      /**< Its module path. */
    const char *version;     /**< The version selected. */
    tb_dependency_kind kind; /**< Native when any library of it is native; Ruby otherwise. */
    tb_dependency_link link; /**< Shared when anything that uses it asks so; static otherwise. */
    /** The directory it is taken from, by the root's `replace`; NULL for none. */
    const char *replacement;
    /** The retracted version passed over, and why: "1.1.0: it deletes saves";
     * NULL for none. */
    const char *skipped;
    /** Reached only through the root's test dependencies: never shipped. */
    bool test_only;
    /** Its manifest at the version, the graph's. */
    const tb_dependency_manifest *manifest;
} tb_dependency_selected;

/** @brief The packages of a build, each at its version. Opaque. */
typedef struct tb_dependency_selection tb_dependency_selection;

/**
 * @brief Select a version of every package a root needs, as Go's minimal
 * version selection does: each gets the highest version that anything in
 * the build asks for.
 *
 * Every version reached is asked for its manifest, and its dependencies are
 * followed: always those of `dependencies`; those of the platform's
 * `platform_dependencies`; the root's `test_dependencies`, and no other's.
 * The root's `replace` takes a package from a directory. A version that the
 * newest version of its package retracts is passed over for the next that
 * is not, and the selection says why.
 * @param root Required; the project's manifest. Borrowed for the call.
 * @param graph Required; borrowed until the selection is destroyed.
 * @param options Optional; NULL for #TB_DEPENDENCY_SELECT_OPTIONS_INIT.
 * @param[out] selection Required; on OK, the caller's, for tb_dependencies_selection_destroy();
 * NULL otherwise.
 * @param[out] message Optional; on failure, why, naming the packages. @param capacity Bytes of it.
 * @return OK; CONFLICT when two major versions of a package are asked for, naming both dependents
 * and both versions; RETRACTED when every version that would do is retracted, with the reason;
 * ENGINE_TOO_OLD with the version a package needs; NOT_FOUND for a version, or a library an
 * importer names, that is not there; INVALID for a version that is not one; or what the graph
 * returned.
 */
TB_API tb_dependencies_result tb_dependencies_select(const tb_dependency_manifest *root,
                                                     const tb_dependency_graph *graph,
                                                     const tb_dependency_select_options *options,
                                                     tb_dependency_selection **selection,
                                                     char *message, size_t capacity);

/** @brief Release a selection. @param selection A selection, or NULL to do nothing. */
TB_API void tb_dependencies_selection_destroy(tb_dependency_selection *selection);

/** @brief Packages selected. @param selection Required. @return The count. */
TB_API size_t tb_dependencies_selection_count(const tb_dependency_selection *selection);

/**
 * @brief A package selected, in the order of module paths.
 * @param selection Required. @param index Below tb_dependencies_selection_count().
 * @return The package, the selection's, valid until it is destroyed. Never NULL.
 */
TB_API const tb_dependency_selected *tb_dependencies_selection_at(
    const tb_dependency_selection *selection, size_t index);

/**
 * @brief A package selected, by module path.
 * @param selection Required. @param module Required.
 * @return The package, the selection's, valid until it is destroyed; NULL when it is not in it.
 */
TB_API const tb_dependency_selected *tb_dependencies_selection_find(
    const tb_dependency_selection *selection, const char *module);

/* -------------------------------------------------------------------------
 * The lock file. Primitive.
 * ------------------------------------------------------------------------- */

/** @brief A package pinned by a lock. Its strings are copied in, and are the lock's. */
typedef struct tb_dependency_locked
{
    const char *module;      /**< Its module path. */
    const char *version;     /**< Its version: `1.2.0`. */
    const char *commit;      /**< The commit its version's tag named. */
    const char *checksum;    /**< tb_dependencies_checksum_directory() of its source. */
    tb_dependency_kind kind; /**< Ruby or native. */
    tb_dependency_link link; /**< For native: how it is linked. */
} tb_dependency_locked;

/** @brief `badger.lock`: every package of a build, pinned. Opaque. */
typedef struct tb_dependency_lock tb_dependency_lock;

/**
 * @brief Make an empty lock.
 * @return The lock; never NULL. Release it with tb_dependencies_lock_destroy().
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_dependency_lock *tb_dependencies_lock_create(void);

/** @brief Release a lock. @param lock A lock, or NULL to do nothing. */
TB_API void tb_dependencies_lock_destroy(tb_dependency_lock *lock);

/**
 * @brief Pin a package, or pin the package of its module path again.
 * @param lock Required. @param package Required; every string required; copied.
 */
TB_API void tb_dependencies_lock_put(tb_dependency_lock *lock, const tb_dependency_locked *package);

/**
 * @brief Take a package out of a lock.
 * @param lock Required. @param module Required.
 * @return Whether the lock held it.
 */
TB_API bool tb_dependencies_lock_remove(tb_dependency_lock *lock, const char *module);

/** @brief Packages pinned. @param lock Required. @return The count. */
TB_API size_t tb_dependencies_lock_count(const tb_dependency_lock *lock);

/**
 * @brief A package pinned, in the order of module paths.
 * @param lock Required. @param index Below tb_dependencies_lock_count().
 * @return The package, the lock's, valid until the lock changes or is destroyed. Never NULL.
 */
TB_API const tb_dependency_locked *tb_dependencies_lock_at(const tb_dependency_lock *lock,
                                                           size_t index);

/**
 * @brief A package pinned, by module path.
 * @param lock Required. @param module Required.
 * @return The package, the lock's, valid until the lock changes or is destroyed; NULL for none.
 */
TB_API const tb_dependency_locked *tb_dependencies_lock_find(const tb_dependency_lock *lock,
                                                             const char *module);

/**
 * @brief Whether two locks pin the same packages to the same versions,
 * commits, checksums, kinds and links.
 * @param left Required. @param right Required. @return Whether they are equal.
 */
TB_API bool tb_dependencies_lock_equal(const tb_dependency_lock *left,
                                       const tb_dependency_lock *right);

/**
 * @brief Read a lock from its text.
 * @param text NULL only at length zero. @param length Bytes of `text`.
 * @param[out] lock Required; on OK, the caller's, for tb_dependencies_lock_destroy(); NULL
 * otherwise.
 * @param[out] message Optional; on failure, why, with the line. @param capacity Bytes of it.
 * @return OK, or INVALID for text that is not a lock of a version this engine reads.
 */
TB_API tb_dependencies_result tb_dependencies_lock_read(const char *text, size_t length,
                                                        tb_dependency_lock **lock, char *message,
                                                        size_t capacity);

/**
 * @brief Write a lock as its file: JSON, indented, its packages in the order
 * of module paths and each one's keys in one order, so that a diff of the
 * file is the change.
 * @param lock Required. @param sink Required open stream that can write.
 * @return OK, or OS_ERROR when the stream refused.
 */
TB_API tb_dependencies_result tb_dependencies_lock_write(const tb_dependency_lock *lock,
                                                         tb_stream *sink);

/* -------------------------------------------------------------------------
 * The cache. Primitive.
 * ------------------------------------------------------------------------- */

/**
 * @brief Where `badger` keeps what it has for its user: `BADGER_HOME` when
 * it is set, else `.badger` in the user's home directory (`HOME`, else
 * `USERPROFILE`).
 * @param[out] buffer Required; the directory, terminated. @param capacity Bytes of `buffer`.
 * @return OK; NOT_FOUND when neither the variable nor a home directory is set; TOO_LARGE when the
 * path does not fit.
 */
TB_API tb_dependencies_result tb_dependencies_home(char *buffer, size_t capacity);

/**
 * @brief Find a commit's tree of a repository in the cache.
 *
 * The cache holds one read-only copy of each commit's tree, at
 * `<cache>/source/<repository>/<commit>`, shared by every package of the
 * repository.
 * @param cache Required; the cache's directory. @param repository Required.
 * @param commit Required.
 * @param[out] tree Required; the tree's directory, terminated, on OK. @param capacity Bytes of it.
 * @return OK; NOT_FOUND when it is not in the cache; TOO_LARGE when the path does not fit.
 */
TB_API tb_dependencies_result tb_dependencies_cache_find(const char *cache, const char *repository,
                                                         const char *commit, char *tree,
                                                         size_t capacity);

/**
 * @brief Put a commit's tree of a repository into the cache, from a source,
 * unless it is there already.
 *
 * The tree is exported beside its place, made read-only, then renamed into
 * place whole: a process that fills the same commit at once loses the race
 * harmlessly, and nothing reads a part of a tree.
 * @param cache Required. @param source Required. @param repository Required.
 * @param commit Required.
 * @param[out] tree Required; the tree's directory, terminated, on OK. @param capacity Bytes of it.
 * @param[out] message Optional; on failure, why. @param message_capacity Bytes of it.
 * @return OK; what the source returned; TOO_LARGE; or OS_ERROR when the cache could not be written.
 */
TB_API tb_dependencies_result tb_dependencies_cache_fill(const char *cache,
                                                         const tb_dependency_source *source,
                                                         const char *repository, const char *commit,
                                                         char *tree, size_t capacity, char *message,
                                                         size_t message_capacity);

/**
 * @brief The checksum of a package whose commit is in the cache, from the
 * bytes there and the executable files the source named.
 * @param cache Required. @param repository Required. @param commit Required.
 * @param directory The package's directory in the repository; NULL or empty for its root.
 * @param[out] checksum Required; terminated.
 * @param[out] message Optional; on failure, why. @param message_capacity Bytes of it.
 * @return OK; NOT_FOUND when it is not in the cache; or as tb_dependencies_checksum_directory().
 */
TB_API tb_dependencies_result tb_dependencies_cache_checksum(
    const char *cache, const char *repository, const char *commit, const char *directory,
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY], char *message, size_t message_capacity);

/**
 * @brief Check a package in the cache against the checksum a lock holds for it.
 * @param cache Required. @param repository Required. @param commit Required.
 * @param directory As tb_dependencies_cache_checksum(). @param expected Required: `sha256:...`.
 * @param[out] message Optional; on failure, why, with both checksums.
 * @param message_capacity Bytes of it.
 * @return OK; CHECKSUM_MISMATCH, never accepted; or as tb_dependencies_cache_checksum().
 */
TB_API tb_dependencies_result tb_dependencies_cache_verify(
    const char *cache, const char *repository, const char *commit, const char *directory,
    const char *expected, char *message, size_t message_capacity);

/* -------------------------------------------------------------------------
 * A project resolved. Productivity.
 * ------------------------------------------------------------------------- */

/** @brief Which dependencies a resolution moves to their newest release. */
typedef enum tb_dependencies_update
{
    TB_DEPENDENCIES_UPDATE_NONE, /**< None: each stays as the manifest asks. */
    TB_DEPENDENCIES_UPDATE_ALL,  /**< Every dependency the manifest names. */
    TB_DEPENDENCIES_UPDATE_SOME  /**< Those of `modules`. */
} tb_dependencies_update;

/**
 * @brief How to resolve a project. Zero-initialize with
 * #TB_DEPENDENCIES_OPTIONS_INIT; every field is an opinion a caller may
 * replace, and every pointer is borrowed for the call.
 */
typedef struct tb_dependencies_options
{
    /** The cache's directory; NULL for `cache` in tb_dependencies_home(). */
    const char *cache;
    /** Where packages come from; NULL for git (tb_vcs_git()), its bare
     * repositories in `git` in the cache. */
    const tb_dependency_source *source;
    /** The data model's registry, with the engine's types; NULL for one made
     * for the call. */
    const tb_data_registry *registry;
    /** Fetch nothing: everything must be in the cache already. */
    bool offline;
    /** Refuse any change to the lock, as CI does: `--locked`. */
    bool locked;
    /** Which dependencies move to the newest release of their major version;
     * the manifest is written with their new versions. */
    tb_dependencies_update update;
    /** For #TB_DEPENDENCIES_UPDATE_SOME: the module paths to move. */
    const char *const *modules;
    size_t module_count; /**< Number of `modules`. */
    /** How to select. */
    tb_dependency_select_options select;
} tb_dependencies_options;

/** @brief Options with every field at its default. */
#define TB_DEPENDENCIES_OPTIONS_INIT                                                               \
    {NULL,  NULL,  NULL,                                                                           \
     false, false, TB_DEPENDENCIES_UPDATE_NONE,                                                    \
     NULL,  0,     TB_DEPENDENCY_SELECT_OPTIONS_INIT}

/** @brief What a resolution did to a package, against the lock it found. */
typedef enum tb_dependency_change
{
    TB_DEPENDENCY_UNCHANGED, /**< Pinned as it was. */
    TB_DEPENDENCY_NEW,       /**< Not in the lock before. */
    TB_DEPENDENCY_MOVED,     /**< In the lock at another version. */
    TB_DEPENDENCY_REMOVED,   /**< In the lock before, and needed no more. */
    TB_DEPENDENCY_REPLACED   /**< Taken from a directory by `replace`; never locked. */
} tb_dependency_change;

/** @brief A package of a resolved project. Its strings are its resolution's. */
typedef struct tb_dependency_resolved
{
    const char *module;           /**< Its module path. */
    const char *version;          /**< Its version; for a removed one, the version it had. */
    const char *previous_version; /**< For a moved one, the version the lock had; NULL otherwise. */
    const char *commit;           /**< The commit pinned; empty for a replaced or removed one. */
    const char *checksum;         /**< Its checksum; empty for a replaced or removed one. */
    /** Its source's directory, absolute: in the cache, or a replacement's;
     * empty for a removed one. */
    const char *directory;
    tb_dependency_kind kind;     /**< Ruby or native. */
    tb_dependency_link link;     /**< For native: how it is linked. */
    tb_dependency_change change; /**< What the resolution did to it. */
    bool test_only;              /**< For the project's tests only: never shipped. */
    /** The retracted version passed over, and why; NULL for none. */
    const char *skipped;
} tb_dependency_resolved;

/** @brief A project resolved: its packages, and what changed. Opaque. */
typedef struct tb_dependencies_resolution tb_dependencies_resolution;

/**
 * @brief Leave a project resolved: read its manifest, fetch what is missing
 * into the cache, select every package's version, check each against the
 * lock, and write the lock.
 *
 * A package's commit is the one its version's tag names; a lock that pins
 * the same version to another commit, or a source whose checksum is not the
 * lock's, is CHECKSUM_MISMATCH, never accepted. With `locked`, a lock that
 * would change is LOCKED and nothing is written. The lock is written, whole
 * and at once, only when it changed.
 * @param directory Required; the project's directory, holding `project.json`.
 * @param options Optional; NULL for #TB_DEPENDENCIES_OPTIONS_INIT.
 * @param[out] resolution Required; on OK, the caller's, for tb_dependencies_resolution_destroy();
 * NULL otherwise.
 * @param[out] message Optional; on failure, why and what to do next. @param capacity Bytes of it.
 * @return OK; NOT_FOUND for a project, a package or a version not there; INVALID for a manifest or
 * a lock with errors, or options that contradict; LOCKED; OFFLINE; CHECKSUM_MISMATCH; or as
 * tb_dependencies_select() and the source return.
 * @par Threading
 * Externally synchronized for the project: two resolutions of one project at
 * once may each write its lock. The cache may be shared.
 */
TB_API tb_dependencies_result tb_dependencies_resolve(const char *directory,
                                                      const tb_dependencies_options *options,
                                                      tb_dependencies_resolution **resolution,
                                                      char *message, size_t capacity);

/** @brief Release a resolution. @param resolution A resolution, or NULL to do nothing. */
TB_API void tb_dependencies_resolution_destroy(tb_dependencies_resolution *resolution);

/**
 * @brief Packages of a resolution, those removed from the lock included.
 * @param resolution Required. @return The count.
 */
TB_API size_t tb_dependencies_resolution_count(const tb_dependencies_resolution *resolution);

/**
 * @brief A package of a resolution, in the order of module paths.
 * @param resolution Required. @param index Below tb_dependencies_resolution_count().
 * @return The package, the resolution's, valid until it is destroyed. Never NULL.
 */
TB_API const tb_dependency_resolved *tb_dependencies_resolution_at(
    const tb_dependencies_resolution *resolution, size_t index);

/**
 * @brief Whether the resolution wrote the lock, because it changed.
 * @param resolution Required. @return Whether `badger.lock` was written.
 */
TB_API bool tb_dependencies_resolution_lock_written(const tb_dependencies_resolution *resolution);

#endif
