/** @file project_new.h
 * @brief A new project, planned and written: every value it needs, the
 * defaults derived from what is given, each checked, and the files of its
 * fixed layout written at once (decision 0010, `docs/badger-new.md`).
 *
 * This is what `badger new` does, as a C API, so that the command line and
 * the studio's GUI ask the same questions and make the same project. A plan
 * holds one value for each field. A field the caller set keeps its value;
 * every other field takes a default, derived afresh each time it is read
 * from the fields it depends on:
 *
 * | Field | Flag | Default |
 * | --- | --- | --- |
 * | Name | `--name` | "My Game" or "My Tool", or the name of `--directory` when it is given |
 * | Type | `--type` | `app`; `tool` for a language that has no `app` |
 * | Language | `--language` | `c` |
 * | Version | `--version` | `0.1.0` |
 * | Description | `--description` | "A game made with badger.", or a tool's |
 * | Publisher | `--publisher` | The version-control system's user name, or "Unknown Publisher" |
 * | License | `--license` | `MIT` |
 * | Binary | `--binary` | Derived from the name (badger/naming.h) |
 * | Copyright | `--copyright` | "Copyright <year> <publisher>" |
 * | Identifier | `--id` | `io.github.<handle>.<binary, lowercase>` |
 * | Module path | `--module` | `github.com/<handle>/<binary, lowercase>` |
 * | Directory | `--directory` | `./<binary>` |
 * | Version control | `--vcs` | `git` when it is available and the directory is not inside a
 * repository; `none` otherwise |
 * | GitHub | `--github` | `none`: the project is put on GitHub only when asked, `private` or
 * `public` |
 * | CI | `--ci` | `none`: a workflow is written only when asked, `github` |
 *
 * The handle is the user's name on GitHub for a project that goes there; or
 * else the version-control system's user handle (git's `github.user`), or the
 * publisher's name made a handle.
 *
 * **What is made**: a desktop application (`app`), a game (`game`, whose manifest's
 * type is `app` too), a command-line tool and a shared library, each in C or in C++; and
 * a command-line tool in Ruby. The others in Ruby, and a plugin, are refused as not
 * implemented yet.
 *
 * **What is written** for every project:
 * - `project.json`, the manifest, written in full by the data model
 *   (decision 0002), and `README.md`;
 * - the version-control system's ignore file, written whatever the version
 *   control: badger's own `.badger/` and `out/` at the root, what operating
 *   systems and editors leave, and signing keys, each group under a comment;
 *   and its attributes file, which fixes text's line endings and says which
 *   files are art and sound.
 *
 * **In C** (decision 0056), a project that a C compiler, CMake and an
 * installed badger build as it is, and whose first tests pass:
 * - `CMakeLists.txt`, which lists no file: `badger_project()` finds them
 *   (docs/projects.md);
 * - `src/main.c`, the entry point; for an app, `src/window.c` and `src/window.h`, and for a
 *   game, `src/game.c` and `src/game.h`;
 * - unless the examples are left out (`--no-scaffold`), a directory of code with
 *   its test beside it, `src/words/`, `src/player/` or `src/greeting/`, and for a game a
 *   picture it draws, `data/player.png`.
 *
 * **In C++** (decision 0057), the same, with `.cpp` for `.c`, for a C++ compiler
 * beside the C one.
 *
 * **In Ruby** (decision 0011):
 * - `main.rb`, the one entry point: `def main(args)`, which only hands the
 *   arguments to the application;
 * - `internal/cli/app.rb`, the command-line application,
 *   `<Namespace>::Internal::Cli::App`, with its test beside it;
 * - unless the examples are left out, an example public module,
 *   `lib/greeting.rb`, with its test beside it.
 *
 * The namespace is the project's binary name as a constant
 * (tb_name_namespace()): "Weather Report" gives `WeatherReport`, and a
 * class's constant follows its path. Every file of Ruby is written in
 * the project's plain style, as the formatter writes it.
 *
 * **Where.** The directory must not exist, or must be empty. One that holds
 * only a version-control system's own directory (`.git`) counts as empty: its
 * repository is reused, and none is made. A directory that holds
 * `project.json` is already a project. Everything is written into a
 * temporary directory beside the destination, the repository made there,
 * and the whole moved into place at the end, so a failure, or an interrupted
 * run, leaves nothing where the project was to be.
 *
 * **The repository** is a convenience, not the project: when the
 * version-control system cannot make one, the project is written without
 * it, and the write says why (#TB_PROJECT_WRITE_UNVERSIONED). Why a plan
 * makes no repository, by default or by request, is
 * tb_project_plan_repository()'s answer, for a warning or a note.
 *
 * **On GitHub**, when asked: tb_project_plan_publish(), after the project is
 * written, commits it, makes the repository its module path names, and
 * pushes. It is a step of its own because it reaches the network and makes
 * something others may see; when it fails, the project is still whole.
 *
 * **The workflow**, when asked: `.github/workflows/ci.yml`, which builds, tests
 * and packages a project in C on Windows, macOS and Linux with the release of
 * badger that this library is of.
 *
 * @par Threading
 * Externally synchronized: a plan is used by one thread at a time.
 */
#ifndef TB_PROJECT_NEW_H
#define TB_PROJECT_NEW_H

#include "badger/api.h"
#include "badger/forge.h"
#include "badger/vcs.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief Bytes enough for any message of a plan. */
#define TB_PROJECT_MESSAGE_CAPACITY 512

/** @brief Bytes enough for the message of tb_project_plan_publish(). */
#define TB_PROJECT_PUBLISH_CAPACITY 4096

/** @brief The most files a plan writes. */
#define TB_PROJECT_MOST_FILES 16

/** @brief A value of a new project. The first seven are asked for when not given. */
typedef enum tb_project_field
{
    TB_PROJECT_FIELD_NAME,     /**< The display name, free text. */
    TB_PROJECT_FIELD_TYPE,     /**< The type: `app`, `game`, `tool` or `library`. */
    TB_PROJECT_FIELD_LANGUAGE, /**< What it is written in: `c`, `cpp` or `c++`, which is `cpp`; or
                                  `ruby` for a tool. */
    TB_PROJECT_FIELD_VERSION,  /**< The starting version, a semantic version. */
    TB_PROJECT_FIELD_DESCRIPTION, /**< One line about it. */
    TB_PROJECT_FIELD_PUBLISHER,   /**< Who publishes it. */
    TB_PROJECT_FIELD_LICENSE,     /**< An SPDX license, or `proprietary`. */
    TB_PROJECT_FIELD_BINARY,      /**< The program's file name, and the directory's. */
    TB_PROJECT_FIELD_COPYRIGHT,   /**< Its copyright line. */
    TB_PROJECT_FIELD_ID,          /**< Its reverse-DNS identifier. */
    TB_PROJECT_FIELD_MODULE,      /**< Its module path. */
    TB_PROJECT_FIELD_DIRECTORY,   /**< Where it is made, as given: `./Weather-Report`. */
    TB_PROJECT_FIELD_VCS,         /**< The version-control system, by backend name. */
    TB_PROJECT_FIELD_GITHUB,      /**< `private` or `public` on GitHub; `none` for not there. */
    TB_PROJECT_FIELD_CI,          /**< `github` for a workflow; `none` for none. */
    TB_PROJECT_FIELD_ENGINE,      /**< The engine it is built with: `latest`, a release such as
                                     `0.14.0`, or a commit; empty for Ruby, which has none. */
    TB_PROJECT_FIELD_COUNT        /**< The number of fields. */
} tb_project_field;

/** @brief What a plan needs of its surroundings. Each pointer is borrowed
 * for the plan's life. */
typedef struct tb_project_plan_options
{
    /** Required: the absolute directory a relative `--directory` is from. */
    const char *working_directory;
    /** Required: the version-control backends, `--vcs` names one. */
    const tb_vcs_registry *vcs;
    /** The year of the copyright line, as 2026. */
    int year;
    /** Where TB_PROJECT_FIELD_GITHUB puts the project; NULL for tb_forge_github().
     * Asked nothing unless that field is given. */
    const tb_forge *forge;
} tb_project_plan_options;

/** @brief A new project's values. Opaque. */
typedef struct tb_project_plan tb_project_plan;

/** @brief How writing a plan ended. */
typedef enum tb_project_write_result
{
    TB_PROJECT_WRITE_OK,      /**< Written, and its repository made. */
    TB_PROJECT_WRITE_INVALID, /**< A value breaks its rule; the message says which. */
    TB_PROJECT_WRITE_TAKEN,   /**< The directory exists and is not empty, or is a project. */
    TB_PROJECT_WRITE_FAILED,  /**< A file or a directory could not be made; nothing is left. */
    /** Written, but its repository could not be made: the message gives the
     * version-control system's reason, for a warning. The project is whole,
     * and holds nothing of the failed repository. */
    TB_PROJECT_WRITE_UNVERSIONED
} tb_project_write_result;

/** @brief How putting a project on its forge ended. */
typedef enum tb_project_publish_result
{
    TB_PROJECT_PUBLISH_OK,      /**< It is there; the message is its address. */
    TB_PROJECT_PUBLISH_UNREADY, /**< The forge cannot be used yet; nothing was made there. */
    /** The commit, the repository or the push failed; the message says which. */
    TB_PROJECT_PUBLISH_FAILED
} tb_project_publish_result;

/** @brief What a plan does about a repository, and why. */
typedef enum tb_project_repository
{
    TB_PROJECT_REPOSITORY_MADE,   /**< One is made: `git init`. */
    TB_PROJECT_REPOSITORY_REUSED, /**< The destination holds only a repository, which is kept. */
    TB_PROJECT_REPOSITORY_NONE,   /**< None, as `--vcs none` asks. */
    /** None by default: git was not found. Worth a warning: most projects
     * want one, and the fix is to install git and run `git init`. */
    TB_PROJECT_REPOSITORY_UNAVAILABLE,
    /** None by default: the destination is inside a repository already, which
     * holds the project, as Cargo does. */
    TB_PROJECT_REPOSITORY_INSIDE
} tb_project_repository;

/**
 * @brief Make a plan with every field at its default.
 * @param options Required.
 * @return The plan; never NULL. Release it with tb_project_plan_destroy().
 */
TB_API tb_project_plan *tb_project_plan_create(const tb_project_plan_options *options);

/** @brief Release a plan. @param plan A plan, or NULL. */
TB_API void tb_project_plan_destroy(tb_project_plan *plan);

/**
 * @brief Give a field a value, checked by its rule.
 * @param plan Required. @param field Less than TB_PROJECT_FIELD_COUNT.
 * @param value UTF-8, terminated; required; copied.
 * @param message Receives why it was refused, as a sentence for a person:
 * `"1.0" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.0.0.`
 * Required. @param capacity Bytes of `message`.
 * @return Whether it was kept; when false the field is as it was.
 */
TB_API bool tb_project_plan_set(tb_project_plan *plan, tb_project_field field, const char *value,
                                char *message, size_t capacity);

/**
 * @brief A field's value: the one given, or its default as derived now.
 * @param plan Required. @param field Less than TB_PROJECT_FIELD_COUNT.
 * @return The value; never NULL. It stays valid until a field is set, or
 * until this field's derived value changes: reading other fields, which
 * derives them afresh, leaves it as it was.
 */
TB_API const char *tb_project_plan_get(tb_project_plan *plan, tb_project_field field);

/** @brief Whether a field was given a value. @param plan Required. @param field Any field.
 * @return true when tb_project_plan_set() kept a value for the field; false while the field has
 * its default, and for a value that is no field. */
TB_API bool tb_project_plan_given(const tb_project_plan *plan, tb_project_field field);

/**
 * @brief Check a field's value as it stands, a derived one included: a
 * binary derived from a name may break its rules.
 * @param plan Required. @param field Less than TB_PROJECT_FIELD_COUNT.
 * @param message Receives why, as tb_project_plan_set() writes it; required.
 * @param capacity Bytes of `message`.
 * @return Whether it follows its rule.
 */
TB_API bool tb_project_plan_check(tb_project_plan *plan, tb_project_field field, char *message,
                                  size_t capacity);

/**
 * @brief Check where the project is to be made: that the directory does not
 * exist, or is empty, or holds only a repository.
 * @param plan Required. @param message Receives why not; required.
 * @param capacity Bytes of `message`.
 * @return Whether the project can be made there; false too for a directory
 * that cannot be opened or listed, whose contents are not known.
 */
TB_API bool tb_project_plan_check_destination(tb_project_plan *plan, char *message,
                                              size_t capacity);

/**
 * @brief Whether the destination holds a repository already, which the
 * project reuses: a directory that holds only `.git`.
 * @param plan Required.
 * @return true when the directory holds one entry and no other, a version-control backend's own
 * directory; false otherwise, as where the directory does not exist or the directory field is not
 * a path.
 */
TB_API bool tb_project_plan_reuses_repository(tb_project_plan *plan);

/**
 * @brief Whether the plan makes a repository: its version control is not
 * `none`, and the destination has none to reuse.
 * @param plan Required.
 * @return false where the version control is `none`, given or by default, and where the
 * destination's repository is reused; true otherwise.
 */
TB_API bool tb_project_plan_makes_repository(tb_project_plan *plan);

/**
 * @brief What the plan does about a repository, and why: the version control
 * given, or its default as derived now.
 * @param plan Required.
 * @param message Receives a sentence for a person when the answer is
 * UNAVAILABLE or INSIDE, saying so and, for UNAVAILABLE, what to do;
 * otherwise empty. Required. @param capacity Bytes of `message`.
 * @return The answer. UNAVAILABLE and INSIDE come only from the default: a
 * `--vcs` given is used, or refused when its system is not found.
 */
TB_API tb_project_repository tb_project_plan_repository(tb_project_plan *plan, char *message,
                                                        size_t capacity);

/**
 * @brief The files a plan writes, relative to its directory, in the order
 * they are written: `project.json`, `README.md` and the rest.
 * @param plan Required.
 * @param[out] names Receives up to `capacity` names, each valid until the
 * plan changes; required. #TB_PROJECT_MOST_FILES is enough.
 * @param capacity Room in `names`.
 * @return How many there are.
 */
TB_API size_t tb_project_plan_files(tb_project_plan *plan, const char **names, size_t capacity);

/**
 * @brief Leave the examples out, or put them back: the code that shows how a
 * project of its kind is written, and its tests. They are in by default. A project
 * in C without them has one test of what is left, so that it has where to put more.
 * @param plan Required. @param examples Whether to write them.
 */
TB_API void tb_project_plan_set_examples(tb_project_plan *plan, bool examples);

/** @brief Whether the plan writes the examples. @param plan Required.
 * @return true unless tb_project_plan_set_examples() left them out; true for a new plan. */
TB_API bool tb_project_plan_examples(const tb_project_plan *plan);

/**
 * @brief The text a plan writes into one of its files, as it stands: for a
 * preview, or a test.
 * @param plan Required.
 * @param name A name tb_project_plan_files() gives; required.
 * @return The text, valid until the next call or the plan's release; NULL
 * for the manifest, which the data model writes, a picture, or a name not of
 * the plan.
 */
TB_API const char *tb_project_plan_file_text(tb_project_plan *plan, const char *name);

/**
 * @brief Write the project: check every field and the destination, write
 * the files into a temporary directory beside it, make its repository
 * there, and move it into place.
 * @param plan Required.
 * @param message Receives why it failed, or, for UNVERSIONED, why it has no
 * repository; empty for OK. Required. @param capacity Bytes of it.
 * @return OK; INVALID for a value that breaks its rule; TAKEN for a
 * destination that exists and is not empty, or is a project; FAILED when a
 * file or a directory could not be made; UNVERSIONED when the project was
 * written and its repository could not be made. On any but OK and
 * UNVERSIONED, nothing is left at the destination that was not there before.
 */
TB_API tb_project_write_result tb_project_plan_write(tb_project_plan *plan, char *message,
                                                     size_t capacity);

/**
 * @brief Put a project that was written on its forge: commit its files, make
 * the repository its module path names, private or public as
 * TB_PROJECT_FIELD_GITHUB says, and push to it.
 *
 * The primitives below it are tb_vcs_backend::commit_all and the functions of
 * tb_forge. A project whose version control or forge is not ready is still
 * whole, and `message` says what to run once it is.
 * @param plan Required: one whose TB_PROJECT_FIELD_GITHUB is not `none`, which
 * tb_project_plan_write() wrote with TB_PROJECT_WRITE_OK.
 * @param message Receives the repository's address for OK, and otherwise why
 * not and what to do. Required. @param capacity Bytes of it;
 * #TB_PROJECT_PUBLISH_CAPACITY is enough.
 * @return OK; UNREADY when the forge's program is missing, nobody is signed
 * in, or a workflow may not be pushed; FAILED when the commit, the repository
 * or the push failed.
 */
TB_API tb_project_publish_result tb_project_plan_publish(tb_project_plan *plan, char *message,
                                                         size_t capacity);

/** @brief A field's flag: "--name". @param field Less than TB_PROJECT_FIELD_COUNT.
 * @return A string with static storage duration. Never NULL. */
TB_API const char *tb_project_field_flag(tb_project_field field);

/** @brief A field's label, for a question: "Name". @param field Less than TB_PROJECT_FIELD_COUNT.
 * @return A string with static storage duration. Never NULL. */
TB_API const char *tb_project_field_label(tb_project_field field);

/** @brief Whether a field is asked for when it was not given: the first seven.
 * @param field Less than TB_PROJECT_FIELD_COUNT.
 * @return true for #TB_PROJECT_FIELD_NAME through #TB_PROJECT_FIELD_LICENSE; false for the rest. */
TB_API bool tb_project_field_asked(tb_project_field field);

/** @brief The type's description, for a summary: "a command-line program".
 * @param type A type, as `--type` gives it.
 * @return A string with static storage duration; "a project type to come" for any type
 * but `app` and `tool`.
 * Never NULL. */
TB_API const char *tb_project_type_summary(const char *type);

#endif
