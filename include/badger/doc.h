/** @file doc.h
 * @brief Documentation of a project's Ruby, as `go doc` gives Go's: an index
 * of what the project declares, each with its doc comment, looked up by
 * name, and rendered for a terminal or as JSON.
 *
 * The index is read from the source with the engine's own mruby parser,
 * whose token hook reports every token and comment it reads, as the
 * formatter's does (badger/ruby_format.h). Nothing is run. It holds:
 *
 * - modules and classes, with a class's superclass;
 * - methods, instance and class, with their parameters as written;
 * - constants, with their values as written;
 * - attributes (`attr_reader`, `attr_writer`, `attr_accessor`);
 * - an actor's `property` and `signal` declarations, with a property's
 *   type and its `doc:`.
 *
 * Each has its doc comment: the comment lines directly above it, with no
 * blank line between, as Go's are (decision 0012, docs/doc.md). A doc
 * comment's first sentence is its summary.
 *
 * What is exported is what another project may use: what is declared in
 * `main.rb` or `lib/`, outside any `internal/` directory (decision 0011),
 * with public access, inside a module or class that is exported. Lookup and
 * rendering show only what is exported, unless asked to show everything, as
 * `go doc -u` does.
 *
 * Extraction, lookup and rendering are separate, so the studio's GUI reads
 * the same index the terminal shows:
 *
 * @code
 * tb_doc_index *index = tb_doc_index_create();
 * tb_doc_result result = tb_doc_index_load_project(index, "Weather-Report");
 * const tb_doc_entry *found = NULL;
 * size_t count = 0;
 * tb_doc_lookup_result lookup = tb_doc_lookup(index, "Greeting.greet", false, &found, 1, &count);
 * if (lookup == TB_DOC_LOOKUP_FOUND)
 * {
 *     tb_doc_render_options options = {.width = 80};
 *     size_t length = 0;
 *     char *text = tb_doc_render_entry(index, found, &options, &length);
 *     tb_fmt_print("%s", text);
 *     tb_free(text);
 * }
 * tb_doc_index_destroy(index);
 * @endcode
 *
 * @par Threading
 * An index is externally synchronized while it is being filled: by
 * tb_doc_index_add_source(), tb_doc_index_load_project() and
 * tb_doc_index_set_project(). Once filled, it is read-only, and lookup and
 * rendering are thread-safe on it, from any number of threads. Separate
 * indexes share nothing.
 */
#ifndef TB_DOC_H
#define TB_DOC_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What filling an index did, or why not. */
typedef enum tb_doc_result
{
    TB_DOC_OK,           /**< Read; problems with single files, if any, are the index's problems. */
    TB_DOC_INVALID,      /**< The source is not UTF-8. */
    TB_DOC_SYNTAX_ERROR, /**< The source is not Ruby the engine's parser reads. */
    TB_DOC_NO_MEMORY,    /**< The parser could not have the memory it needs. */
    TB_DOC_TOO_LARGE,    /**< A source has more lines than the parser counts, or a file
                            is over the size the index reads. */
    TB_DOC_NOT_FOUND,    /**< The project's directory is not there. */
    TB_DOC_OS_ERROR,     /**< The operating system could not list or read the project. */
    TB_DOC_BAD_MANIFEST, /**< The project's project.json is not a JSON object. */
} tb_doc_result;

/** @brief What an entry of the index declares. */
typedef enum tb_doc_kind
{
    TB_DOC_MODULE,          /**< `module Name` */
    TB_DOC_CLASS,           /**< `class Name < Superclass` */
    TB_DOC_INSTANCE_METHOD, /**< `def name(parameters)`, also one at the top level, as `main` */
    TB_DOC_CLASS_METHOD,    /**< `def self.name(parameters)`, or a def inside `class << self` */
    TB_DOC_CONSTANT,        /**< `NAME = value` */
    TB_DOC_ATTRIBUTE,       /**< One name of `attr_reader`, `attr_writer` or `attr_accessor` */
    TB_DOC_PROPERTY,        /**< `property(:name, :type, ...)`, an actor's property */
    TB_DOC_SIGNAL,          /**< One name of `signal(:name, ...)`, an actor's signal */
} tb_doc_kind;

/** @brief A method's access, as `private`, `protected` and `public` set it. */
typedef enum tb_doc_access
{
    TB_DOC_PUBLIC,    /**< Public: the default, and all that is not a method. */
    TB_DOC_PROTECTED, /**< Protected. */
    TB_DOC_PRIVATE,   /**< Private. */
} tb_doc_access;

/**
 * @brief One thing a project declares, with its documentation.
 *
 * Every string is UTF-8, terminated, and owned by the index; an absent one
 * is "", never NULL. A module or class opened in several files is one
 * entry, at the first declaration that has a doc comment, or the first.
 */
typedef struct tb_doc_entry
{
    /** What it declares. */
    tb_doc_kind kind;
    /** Its own name: "App", "greet", "USAGE", "speed". */
    const char *name;
    /** Its full path: "WeatherReport::Cli::App", "WeatherReport::Greeting.greet" for a class
     * method, "WeatherReport::Cli::App#run" for an instance method, attribute, property or
     * signal, "WeatherReport::Cli::App::USAGE" for a constant, and "main" for a method at the
     * top level. */
    const char *path;
    /** The module or class it is declared in, or NULL at the top level. */
    const struct tb_doc_entry *parent;
    /** Its declaration on one line, as written with its spaces made single: "def
     * self.greet(name)", "class App < Base", "USAGE = \"usage\"", "property(:speed, :float,
     * default: 12.0)". A long constant's value or argument list is cut, and ends in "...". */
    const char *declaration;
    /** A method's parameters as written, with their parentheses: "(name, loud: false)"; ""
     * without any. */
    const char *parameters;
    /** A class's superclass as written: "Badger::Actor"; "" without one. */
    const char *superclass;
    /** A property's type, without its colon: "float". */
    const char *type;
    /** Its doc comment: the comment's lines without their `#` and the one space after it,
     * joined by "\n"; a line of the comment that is only `#` is an empty line. A property's
     * `doc:` comes first, then the comment, a paragraph apart. */
    const char *doc;
    /** The doc's first sentence, on one line: "Greets a name." "" without a doc. */
    const char *summary;
    /** The file it is declared in, relative to the project, with "/" between directories:
     * "lib/greeting.rb". */
    const char *file;
    /** The line of the file it is declared on, from 1. */
    uint32_t line;
    /** The line its source ends on: the `end` of a module, class or method, or the last
     * line of any other statement; at least `line`. */
    uint32_t end_line;
    /** Its access. */
    tb_doc_access access;
    /** Whether it is declared in an `internal/` directory. */
    bool internal;
    /** Whether another project may use it: public, not internal, and its parent exported. */
    bool exported;
} tb_doc_entry;

/** @brief Who a project is: what project.json says, or what a caller sets. */
typedef struct tb_doc_project
{
    /** The display name: "Weather Report". */
    const char *name;
    /** The Ruby namespace every class of it lives under: "WeatherReport". */
    const char *namespace_name;
    /** The module path: "github.com/bluesentinelsec/weather-report". */
    const char *module;
    /** The one-line description. */
    const char *description;
    /** Its version: "0.1.0". */
    const char *version;
} tb_doc_project;

/** @brief A file the index could not read, and why. */
typedef struct tb_doc_problem
{
    /** The file, relative to the project. */
    const char *file;
    /** The line, from 1; 0 for the file as a whole. */
    uint32_t line;
    /** What is wrong, in one line. */
    const char *message;
} tb_doc_problem;

/** @brief What a project declares, with its documentation. Owned by the caller. */
typedef struct tb_doc_index tb_doc_index;

/**
 * @brief Make an empty index.
 * @return The index, which the caller releases with tb_doc_index_destroy();
 * never NULL.
 * @par Errors Running out of memory ends the process, as allocation does.
 * @par Threading Thread-safe.
 */
TB_API tb_doc_index *tb_doc_index_create(void);

/**
 * @brief Release an index, its entries and their strings. NULL is accepted.
 * @param index The index, which the caller does not use again.
 * @par Threading Externally synchronized with every use of the index.
 */
TB_API void tb_doc_index_destroy(tb_doc_index *index);

/**
 * @brief Say who the project is, for the header of its summary.
 * @param index Required.
 * @param project Required; its strings are copied, and NULL ones taken as "".
 * @par Threading Externally synchronized.
 */
TB_API void tb_doc_index_set_project(tb_doc_index *index, const tb_doc_project *project);

/**
 * @brief Who the project is.
 * @param index Required.
 * @return The project, owned by the index and valid until it is destroyed; its strings are ""
 * until set. Never NULL.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API const tb_doc_project *tb_doc_index_project(const tb_doc_index *index);

/**
 * @brief Read one Ruby source into the index.
 *
 * Lines may end in "\n" or "\r\n". The source is parsed, never run. A source
 * that is not read adds nothing, and the index keeps it as a problem.
 * @param index Required.
 * @param file The file's path relative to the project, with "/" between
 * directories: "lib/cli/app.rb". It says whether what the file declares is
 * internal, by an `internal` directory in it. Required; copied.
 * @param source Required unless `length` is 0: borrowed for the call; need
 * not be terminated.
 * @param length Bytes of `source`.
 * @return OK, INVALID, SYNTAX_ERROR, NO_MEMORY or TOO_LARGE.
 * @par Threading Externally synchronized.
 */
TB_API tb_doc_result tb_doc_index_add_source(tb_doc_index *index, const char *file,
                                             const char *source, size_t length);

/**
 * @brief Read a project into the index: its project.json, and every `.rb`
 * file under its directory but its tests.
 *
 * Every directory is read, in the order of its names, except those whose
 * names begin with ".", and `out`; files named `*_test.rb` are tests, and
 * are left out. project.json sets the project (tb_doc_index_set_project()):
 * its name, its namespace made from its binary (tb_name_namespace()), its
 * module, description and version. A project without one is read all the
 * same, with no project set.
 *
 * A file that cannot be read or parsed does not stop the rest: it is a
 * problem of the index (tb_doc_index_problem_at()), for the caller to list.
 * @param index Required.
 * @param directory The project's directory, UTF-8; required.
 * @return OK when the directory was read, even with problems; NOT_FOUND,
 * OS_ERROR, TOO_LARGE (a project.json over 4 MiB) or BAD_MANIFEST when it
 * was not, with no entry added.
 * @par Threading Externally synchronized.
 */
TB_API tb_doc_result tb_doc_index_load_project(tb_doc_index *index, const char *directory);

/**
 * @brief How many entries the index has.
 * @param index Required.
 * @return The count.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API size_t tb_doc_index_count(const tb_doc_index *index);

/**
 * @brief One entry, in the order the files were read and, in each, the
 * order of the source.
 * @param index Required.
 * @param position Less than tb_doc_index_count().
 * @return The entry, owned by the index, which keeps it where it is while the index lives, as more
 * is added too. Never NULL.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API const tb_doc_entry *tb_doc_index_at(const tb_doc_index *index, size_t position);

/**
 * @brief How many files the index could not read.
 * @param index Required.
 * @return The count.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API size_t tb_doc_index_problem_count(const tb_doc_index *index);

/**
 * @brief One file the index could not read.
 * @param index Required.
 * @param position Less than tb_doc_index_problem_count().
 * @return The problem, owned by the index: valid until the index records another problem or is
 * destroyed. Never NULL.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API const tb_doc_problem *tb_doc_index_problem_at(const tb_doc_index *index, size_t position);

/** @brief What a lookup found. */
typedef enum tb_doc_lookup_result
{
    TB_DOC_LOOKUP_FOUND,      /**< One entry. */
    TB_DOC_LOOKUP_PROJECT,    /**< The query is empty: the project as a whole. */
    TB_DOC_LOOKUP_AMBIGUOUS,  /**< Several entries, given as candidates. */
    TB_DOC_LOOKUP_NOT_FOUND,  /**< Nothing. */
    TB_DOC_LOOKUP_UNEXPORTED, /**< Only entries that are not exported, given as candidates. */
    TB_DOC_LOOKUP_INVALID,    /**< The query is not a name, a path or a method of either. */
} tb_doc_lookup_result;

/**
 * @brief Find what a query names, in go doc's forms.
 *
 * - "" names the project.
 * - "Greeting" names a module, class or constant by its name or by the end
 *   of its path ("Cli::App"), or a method, attribute, property or signal by
 *   its name.
 * - "WeatherReport::Greeting" names one by its path.
 * - "Greeting.greet" names a member of Greeting: a class method first, as
 *   Ruby reads `.`, then an instance method, attribute, property, signal or
 *   constant, as `ri` does.
 * - "Greeting#greet" names an instance method, attribute, property or
 *   signal of Greeting.
 *
 * Case counts first: only when nothing matches as written are names
 * compared without case, as go doc does. A whole path counts before the end
 * of one, and a module, class or constant before a member.
 * @param index Required.
 * @param query The query, UTF-8; required.
 * @param include_unexported Whether entries that are not exported match,
 * as `go doc -u` shows them.
 * @param[out] candidates Receives what was found: the entry when FOUND, the candidates in the
 * order of the index when AMBIGUOUS or UNEXPORTED, at most `capacity` of them. The entries are the
 * index's, valid while it lives. Nothing is written for PROJECT, NOT_FOUND and INVALID. NULL when
 * `capacity` is 0.
 * @param capacity Entries `candidates` holds.
 * @param[out] count Required; how many were found, which may be more than
 * `capacity`; 0 for PROJECT, NOT_FOUND and INVALID.
 * @return What was found: FOUND for one entry; PROJECT for the empty query; AMBIGUOUS for several;
 * UNEXPORTED when `include_unexported` is false and only entries that are not exported match;
 * NOT_FOUND; INVALID for a query that is not a name, a path or a method of either.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API tb_doc_lookup_result tb_doc_lookup(const tb_doc_index *index, const char *query,
                                          bool include_unexported, const tb_doc_entry **candidates,
                                          size_t capacity, size_t *count);

/** @brief How a rendering looks. Zero is go doc's default at 80 columns. */
typedef struct tb_doc_render_options
{
    /** Columns to wrap at; 0 is 80. Doc text is wrapped to it, and so is a summary;
     * a declaration and the lines of a code block are not. */
    size_t width;
    /** Whether to show what is not exported, as `go doc -u` does. */
    bool include_unexported;
    /** Whether to show each member's whole doc, not only its summary, as `go doc -all`. */
    bool all;
} tb_doc_render_options;

/**
 * @brief Render the project's summary, as `go doc` with no argument does:
 * the namespace and module path, the description and the namespace's doc,
 * then each constant, method at the top level, module and class with its
 * summary.
 * @param index Required.
 * @param options NULL for the defaults.
 * @param[out] length Required; the text's bytes, without its terminator.
 * @return The text, terminated UTF-8 ending in "\n", which the caller releases with tb_free().
 * Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API char *tb_doc_render_project(const tb_doc_index *index, const tb_doc_render_options *options,
                                   size_t *length);

/**
 * @brief Render one entry, as `go doc` does a symbol: a module's or class's
 * declaration and doc, then its constants, methods, attributes, properties,
 * signals and the modules and classes inside it, each with its summary; a
 * member's class or module, then its declaration and doc.
 * @param index Required; the index the entry is of.
 * @param entry Required.
 * @param options NULL for the defaults.
 * @param[out] length Required; the text's bytes, without its terminator.
 * @return The text, terminated UTF-8 ending in "\n", which the caller releases with tb_free().
 * Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API char *tb_doc_render_entry(const tb_doc_index *index, const tb_doc_entry *entry,
                                 const tb_doc_render_options *options, size_t *length);

/**
 * @brief Render an entry's source, as `go doc -src` does: the lines of its
 * file from its doc comment to its `end`, as written; for a module or class
 * opened in several files, the declaration that has its doc.
 * @param index Required; the index the entry is of, which keeps every source
 * it read.
 * @param entry Required.
 * @param[out] length Required; the text's bytes, without its terminator.
 * @return The text, terminated UTF-8 ending in "\n", which the caller releases with tb_free(); the
 * entry's declaration alone when the index holds no source of the entry's file. Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API char *tb_doc_render_source(const tb_doc_index *index, const tb_doc_entry *entry,
                                  size_t *length);

/**
 * @brief Render the index as JSON: the project, every entry with every field
 * of tb_doc_entry (its parent as a path, its kind and access as names), and
 * the problems. docs/doc.md has its shape.
 * @param index Required.
 * @param include_unexported Whether to include entries that are not exported.
 * @param[out] length Required; the text's bytes, without its terminator.
 * @return The JSON, indented and terminated, which the caller releases with
 * tb_free(). Never NULL: text of the index that is not UTF-8 is written with
 * U+FFFD in place of each byte that begins no character, as JSON holds only
 * UTF-8.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe once the index is filled.
 */
TB_API char *tb_doc_render_json(const tb_doc_index *index, bool include_unexported, size_t *length);

/**
 * @brief Name a kind for a message or JSON: "module", "class", "instance
 * method", "class method", "constant", "attribute", "property" or "signal".
 * @param kind Any value.
 * @return A string with static storage duration; "unknown kind" for a value that is not a kind.
 * Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_doc_kind_name(tb_doc_kind kind);

/**
 * @brief Name a result for a log or a message, such as "syntax error".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is not a
 * result. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_doc_result_name(tb_doc_result result);

#endif
