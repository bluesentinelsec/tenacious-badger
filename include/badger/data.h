/** @file data.h
 * @brief The data model's files: a registry of typed records, and documents
 * read, checked, migrated and written by it.
 *
 * Games and applications are data: a project of scenes, scenes of actors,
 * actors carrying components. Each is a JSON file with a `format` and a
 * `version`, and every value in it is described by a **type registry**:
 *
 * - **Types** are records of named, typed **fields**, each with a kind, a
 *   default, a requirement, a range, choices and a sentence of
 *   documentation. A type is a *struct*, a record inside a file, or a
 *   *component*, which an actor carries. The engine registers its own; a
 *   game module and scripts register theirs at run time, with the same
 *   calls (see `docs/data-model.md`).
 * - **Formats** name the type of a file's root and its version, and the
 *   **migrations** that bring an older file to the current version.
 * - **Documents** are files read into a tree of **nodes**. Loading parses
 *   the text, migrates it, and checks every value against its field,
 *   filling in what the file leaves out. Every error and warning is
 *   reported at once, each with the file, line, column and JSON path.
 * - **Writing** is deterministic and complete: every key is written,
 *   defaults included, in the order its type declares; maps in the order of
 *   their keys, or of an `order` field; floats in the fewest digits that
 *   read back the same. A document loaded from a file written so is written
 *   back byte for byte.
 * - **Nothing is dropped.** A component whose type is not registered is
 *   kept as it was written, with a warning, and written back unchanged.
 * - **Schemas.** The same descriptions are written as JSON Schema, for an
 *   editor and for checking files by hand.
 * - **C structures.** A table of a structure's members (#tb_data_member)
 *   describes it once for files, for the registry and for the GUI's
 *   inspector: tb_data_struct_save_file() and tb_data_struct_load_file()
 *   keep a structure in a file, each in one call, with no registry at all.
 *
 * @par Threading
 * A registry is externally synchronized while types are added or removed;
 * once registration is done, loading, checking and writing only read it, and
 * may run on any number of threads at once. A document and a diagnostics list
 * are externally synchronized.
 */
#ifndef TB_DATA_H
#define TB_DATA_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;

/** @brief Why an operation of the data model failed. */
typedef enum tb_data_result
{
    TB_DATA_OK,      /**< Success. */
    TB_DATA_INVALID, /**< A registration is malformed, or a file has errors: see the diagnostics. */
    TB_DATA_DUPLICATE,    /**< A type, format or migration of the name is already registered. */
    TB_DATA_NOT_FOUND,    /**< A type, format or file of the name does not exist. */
    TB_DATA_MALFORMED,    /**< The text is not JSON; the one diagnostic says where. */
    TB_DATA_TOO_LARGE,    /**< A file, or nesting, is over the limit. */
    TB_DATA_INPUT_FAILED, /**< A file could not be read. */
    TB_DATA_OUTPUT_FAILED /**< A stream refused what was written. */
} tb_data_result;

/** @brief What a field holds, and how it is written. */
typedef enum tb_data_kind
{
    TB_DATA_KIND_BOOL,   /**< `true` or `false`. */
    TB_DATA_KIND_INT,    /**< An integer, exactly, in 64 bits. */
    TB_DATA_KIND_FLOAT,  /**< A number, as a double; written in its fewest digits. */
    TB_DATA_KIND_STRING, /**< UTF-8 text. */
    TB_DATA_KIND_ENUM,   /**< One of the field's choices, by name. */
    TB_DATA_KIND_VEC2,   /**< An array of two numbers. */
    TB_DATA_KIND_VEC3,   /**< An array of three numbers. */
    TB_DATA_KIND_VEC4,   /**< An array of four numbers. */
    TB_DATA_KIND_COLOR,  /**< An array of four numbers, red, green, blue and alpha, none below 0. */
    TB_DATA_KIND_RESOURCE, /**< A file by its VFS path, `/Game/Sprites/ship.sprites.json`; "" for
                              none. */
    TB_DATA_KIND_SCENE,    /**< A scene file by its VFS path, ending `.scene.json`; "" for none. */
    TB_DATA_KIND_ACTOR,    /**< An actor of the same scene, by its path of IDs, `ship/gun`; "" for
                              none. */
    TB_DATA_KIND_LIST,     /**< An array of values of the element kind. */
    TB_DATA_KIND_MAP,      /**< An object of values of the element kind, by key. */
    TB_DATA_KIND_STRUCT,   /**< An object of a registered struct type. */
    TB_DATA_KIND_COMPONENTS, /**< An object of components by type: `"light"`, `"light#rim"`. */
    TB_DATA_KIND_ANY         /**< Any JSON value, kept as written. */
} tb_data_kind;

/** @brief When a field must hold a value that is not empty. */
typedef enum tb_data_requirement
{
    TB_DATA_OPTIONAL,          /**< Never: its default will do. */
    TB_DATA_REQUIRED,          /**< To run, and so to export. */
    TB_DATA_REQUIRED_TO_EXPORT /**< To export a game: a publisher, an icon. */
} tb_data_requirement;

/** @brief What a document is checked for. Zero is running, what a game does. */
typedef enum tb_data_stage
{
    TB_DATA_STAGE_RUN,   /**< To run: a missing #TB_DATA_REQUIRED value is an error. */
    TB_DATA_STAGE_EDIT,  /**< In an editor: a missing required value is a warning. */
    TB_DATA_STAGE_EXPORT /**< To export: #TB_DATA_REQUIRED_TO_EXPORT values are errors too. */
} tb_data_stage;

/** @brief What a type is. */
typedef enum tb_data_role
{
    TB_DATA_ROLE_STRUCT, /**< A record inside a file, the value of a #TB_DATA_KIND_STRUCT field. */
    TB_DATA_ROLE_COMPONENT /**< A record an actor carries, a member of a #TB_DATA_KIND_COMPONENTS
                              field. */
} tb_data_role;

/** @brief Flags of a field. */
typedef enum tb_data_field_flags
{
    TB_DATA_FIELD_MINIMUM = 1,           /**< `minimum` holds: values below it are errors. */
    TB_DATA_FIELD_MAXIMUM = 2,           /**< `maximum` holds: values above it are errors. */
    TB_DATA_FIELD_EXCLUSIVE_MINIMUM = 4, /**< The minimum itself is an error too. */
    TB_DATA_FIELD_ID_KEYS = 8            /**< A map's keys are IDs: 1 to 64 of `A-Z a-z 0-9 _ -`. */
} tb_data_field_flags;

/**
 * @brief A field of a type, as it is registered and as it is described.
 *
 * Zero-initialize, then give a name and a kind. Every string is copied when
 * the field is added; a described field's strings belong to the registry.
 * For a list or a map, the range, the choices, `type` and `resource`
 * describe its elements; the requirement is of the list or map itself.
 */
typedef struct tb_data_field_info
{
    const char *name;                /**< `a-z 0-9 _`, beginning with a letter; required. */
    tb_data_kind kind;               /**< What it holds. */
    const char *doc;                 /**< A sentence for people and editors; NULL for none. */
    tb_data_requirement requirement; /**< Strings, references, lists, maps and components only. */
    /** The default, as JSON text: `"0.5"`, `"[0, 1, 0]"`, `"\"linear\""`. NULL for
     * the kind's own: false, 0, "", the first choice, zeros, opaque white, an
     * empty list or map, or a struct of its own defaults. */
    const char *default_json;
    unsigned flags; /**< A combination of tb_data_field_flags. */
    double minimum; /**< With #TB_DATA_FIELD_MINIMUM: of numbers, and of each number of a vector. */
    double maximum; /**< With #TB_DATA_FIELD_MAXIMUM. */
    const char *const *choices; /**< The names an enum takes; required for one. */
    size_t choice_count;        /**< Names in `choices`. */
    tb_data_kind element_kind; /**< For a list or a map: what each element is; not a list or map. */
    const char *type;          /**< For a struct, or elements that are: the struct type's name. */
    /** For a resource: what it names, for people and editors, such as
     * `"badger-sprites"` or `".png"`; NULL for anything. */
    const char *resource;
} tb_data_field_info;

/** @brief A registry of types and formats. Opaque. */
typedef struct tb_data_registry tb_data_registry;

/** @brief A registered type. Opaque; it lives as long as the registry, or until removed. */
typedef struct tb_data_type tb_data_type;

/** @brief A document: one file's values. Opaque. */
typedef struct tb_data_document tb_data_document;

/** @brief A value of a document. Opaque; it lives as long as its document. */
typedef struct tb_data_node tb_data_node;

/** @brief The work of one check, given to a type's check function. Opaque. */
typedef struct tb_data_check tb_data_check;

/**
 * @brief A type's own check, called once its fields are checked and filled.
 *
 * It looks at fields together, as one field cannot: an `initial` state that
 * names one of the `states`. It reports with tb_data_check_error() and
 * tb_data_check_warning(), and may change values whose defaults depend on
 * others (tb_data_node_defaulted()).
 * @param check The check under way. @param object The type's object.
 * @param context As registered.
 */
typedef void tb_data_check_function(tb_data_check *check, tb_data_node *object, void *context);

/** @brief A type, as it is registered. Zero-initialize, then give a name. */
typedef struct tb_data_type_info
{
    /** `A-Z a-z 0-9 _ . :`, beginning with a letter: `"light"`, `"game.ship"`,
     * `"Enemy::Turret"`. Required; unique in the registry. */
    const char *name;
    tb_data_role role; /**< A struct or a component. */
    const char *doc;   /**< A sentence for people and editors; NULL for none. */
    const char
        *origin; /**< Who registered it: `"engine"`, `"game"`, `"script"`; NULL is "engine". */
    /** In a map of this type, the integer field written maps are ordered by,
     * and then by key; NULL orders by key alone. */
    const char *order_field;
    tb_data_check_function *check; /**< Its own check, or NULL. */
    void *check_context;           /**< Given to `check`. */
} tb_data_type_info;

/**
 * @brief Bring a document one version forward, from the version it was
 * registered for to the next.
 * @param check The migration's check: report what cannot be migrated with
 * tb_data_check_error(), and the load fails.
 * @param root The file's root object, `format` and `version` taken out of it.
 * @param context As registered.
 */
typedef void tb_data_migration_function(tb_data_check *check, tb_data_node *root, void *context);

/** @brief A file format, as it is registered. */
typedef struct tb_data_format_info
{
    const char *name;      /**< As a file names it: `"badger-scene"`. Required; unique. */
    int64_t version;       /**< The version this engine writes, and the newest it reads; from 1. */
    const char *root_type; /**< The struct type of the root object; required. */
    const char *doc;       /**< A sentence for people and editors; NULL for none. */
} tb_data_format_info;

/**
 * @brief Create an empty registry.
 * @param allocator Where the registry's memory comes from; copied; NULL is
 * the engine's heap. From it come the registry, its types, fields' lists,
 * formats and migrations; each document made with the registry
 * (tb_data_load(), tb_data_document_create()), which takes its registry's
 * allocator and keeps it; what loading, checking, saving and the schema's
 * export allocate while they work, the text of a file read through a VFS
 * among it; and a scene loaded with the registry (badger/scene.h). It is
 * called while the registry is made and filled, by every call that loads,
 * makes, changes the shape of, saves or destroys a document or a scene of
 * it, and when the registry is destroyed, on the thread that makes the
 * call: a registry that is only read is used from several threads, each
 * with documents of its own, and the allocator is then called from each of
 * them and must be thread-safe. What its context points to outlives the
 * registry and everything made with it. A block of the data model's own is
 * asked for at an alignment of 16 bytes, with 16 bytes before it for its size;
 * what another module allocates for it (a stream, a JSON writer) is asked for
 * as that module asks.
 *
 * **Not from it, and most of what a document holds:** every arena. A
 * document's nodes and their text, a type's default values and the names
 * of its fields, and the JSON a file is parsed into live in arenas, whose
 * chunks are the engine's heap's (badger/arena.h takes no allocator). Nor
 * a diagnostics list (tb_data_diagnostics_create()), which is the caller's
 * and the heap's, nor the functions on a structure's members
 * (tb_data_struct_load() and its kin), which have no registry.
 * @return The registry; never NULL. Release it with tb_data_registry_destroy().
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_data_registry *tb_data_registry_create(const tb_allocator *allocator);

/**
 * @brief Release a registry, its types and formats. Documents of it must be
 * destroyed first. @param registry A registry, or NULL to do nothing.
 */
TB_API void tb_data_registry_destroy(tb_data_registry *registry);

/**
 * @brief Register the engine's formats, `badger-project` and `badger-scene`,
 * their struct types, and the engine's components (`docs/data-model.md`).
 * @param registry Required; without types of the same names.
 * @return OK, or DUPLICATE when one of the names is taken.
 */
TB_API tb_data_result tb_data_register_engine(tb_data_registry *registry);

/**
 * @brief Register a type, without fields; add them with tb_data_add_field().
 *
 * Types refer to one another by name, so they may be registered in any
 * order; a field of a type not registered is an error when a file is checked.
 * @param registry Required. @param info Required; its strings are copied.
 * @param[out] type Optional; receives the type on success, the registry's, valid until
 * tb_data_remove_type() removes it or the registry is destroyed. Not written on failure.
 * @return OK; INVALID for a malformed name or order field, a role that is neither struct nor
 * component, or a doc or origin that is not valid text; DUPLICATE for a name taken; TOO_LARGE when
 * the registry's table of types cannot grow.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_data_result tb_data_define_type(tb_data_registry *registry, const tb_data_type_info *info,
                                          tb_data_type **type);

/**
 * @brief Add a field to a type, after the fields it has: files write fields
 * in the order they are added.
 * @param type Required. @param info Required; its strings are copied.
 * @return OK; DUPLICATE for a name the type has; INVALID for a malformed
 * name, a kind out of range, a default that is not JSON of the kind, a
 * requirement on a kind that is never empty, an enum without choices, a
 * range on a kind without numbers, or a list or map of lists or maps;
 * TOO_LARGE when the type's count of fields cannot grow.
 */
TB_API tb_data_result tb_data_add_field(tb_data_type *type, const tb_data_field_info *info);

/**
 * @brief Remove a type, as a script that is reloaded removes the types it
 * registered before it registers them again.
 * @param registry Required; no document of it may be alive.
 * @param name Required.
 * @return OK, or NOT_FOUND.
 */
TB_API tb_data_result tb_data_remove_type(tb_data_registry *registry, const char *name);

/**
 * @brief Register a format. @param registry Required.
 * @param info Required; its strings are copied.
 * @return OK; INVALID for a version below 1 or a missing name or root type;
 * DUPLICATE for a name taken; TOO_LARGE when the count of formats cannot
 * grow.
 */
TB_API tb_data_result tb_data_define_format(tb_data_registry *registry,
                                            const tb_data_format_info *info);

/**
 * @brief Remove a format and its migrations, as a native module that is
 * unloaded removes the formats it registered, so that they are registered
 * again. Its root type stays: remove it with tb_data_remove_type().
 * @param registry Required; no document of the format may be alive.
 * @param name Required; the format's name.
 * @return OK, after which the registry calls none of the format's
 * migrations; or NOT_FOUND with the registry unchanged.
 */
TB_API tb_data_result tb_data_remove_format(tb_data_registry *registry, const char *name);

/**
 * @brief Register the migration of a format from one version to the next.
 * A file of version `from` is given to it, then to the migration from
 * `from + 1`, up to the format's version.
 * @param registry Required. @param format A registered format's name.
 * @param from A version below the format's, from 1.
 * @param function Required. @param context Given to it.
 * @return OK; NOT_FOUND for a format not registered; INVALID for a version
 * out of range; DUPLICATE for a version that has one.
 */
TB_API tb_data_result tb_data_add_migration(tb_data_registry *registry, const char *format,
                                            int64_t from, tb_data_migration_function *function,
                                            void *context);

/**
 * @brief A type by name. @param registry Required. @param name Required.
 * @return The type, the registry's, valid until tb_data_remove_type() removes it or the registry
 * is destroyed; NULL when no type has the name.
 */
TB_API const tb_data_type *tb_data_find_type(const tb_data_registry *registry, const char *name);

/** @brief Types registered. @param registry Required. @return The count. */
TB_API size_t tb_data_type_count(const tb_data_registry *registry);

/**
 * @brief A type by position, in the order of names.
 * @param registry Required. @param index Below tb_data_type_count().
 * @return The type, the registry's, valid until tb_data_remove_type() removes it or the registry
 * is destroyed; never NULL.
 */
TB_API const tb_data_type *tb_data_type_at(const tb_data_registry *registry, size_t index);

/**
 * @brief What a type is.
 * @param type Required. @param[out] info Required; its strings belong to the registry.
 */
TB_API void tb_data_type_describe(const tb_data_type *type, tb_data_type_info *info);

/** @brief Fields of a type. @param type Required. @return The count. */
TB_API size_t tb_data_field_count(const tb_data_type *type);

/**
 * @brief A field of a type, in the order they were added.
 * @param type Required. @param index Below tb_data_field_count().
 * @param[out] info Required; its strings belong to the registry.
 */
TB_API void tb_data_field_describe(const tb_data_type *type, size_t index,
                                   tb_data_field_info *info);

/* -------------------------------------------------------------------------
 * Diagnostics.
 * ------------------------------------------------------------------------- */

/** @brief How bad a diagnostic is. */
typedef enum tb_data_severity
{
    TB_DATA_ERROR,  /**< The file cannot be used at the stage checked. */
    TB_DATA_WARNING /**< The file can be used, but something is likely wrong. */
} tb_data_severity;

/** @brief One error or warning. Its strings belong to its list. */
typedef struct tb_data_diagnostic
{
    tb_data_severity severity; /**< Error or warning. */
    const char *file;          /**< The file's name as given; "" for none. */
    /** The JSON path of the value at fault, `$.actors.ship.components.mesh.mesh`;
     * "" when the fault is not in a value. */
    const char *path;
    size_t line;        /**< In the text, from 1; 0 for a value the file does not hold. */
    size_t column;      /**< Byte in the line, from 1; 0 with `line`. */
    const char *reason; /**< A short phrase: "missing required value". */
    const char *detail; /**< What was named, such as the unknown key; "" for none. */
    /** All of it, for a log: `level.scene.json:12:5: error: $.camera: unknown
     * actor "ship/cam"`. */
    const char *message;
} tb_data_diagnostic;

/** @brief Errors and warnings, in the order they were found. Opaque. */
typedef struct tb_data_diagnostics tb_data_diagnostics;

/** @brief Diagnostics a list keeps at most; one more says the rest were left out. */
#define TB_DATA_MOST_DIAGNOSTICS ((size_t)1000)

/** @brief Create an empty list.
 * @return The list, the caller's, for tb_data_diagnostics_destroy(); never NULL.
 * @par Errors Running out of memory ends the process. */
TB_API tb_data_diagnostics *tb_data_diagnostics_create(void);

/** @brief Release a list. @param diagnostics A list, or NULL to do nothing. */
TB_API void tb_data_diagnostics_destroy(tb_data_diagnostics *diagnostics);

/** @brief Empty a list. @param diagnostics Required. */
TB_API void tb_data_diagnostics_clear(tb_data_diagnostics *diagnostics);

/** @brief Diagnostics in a list. @param diagnostics Required. @return The count. */
TB_API size_t tb_data_diagnostics_count(const tb_data_diagnostics *diagnostics);

/** @brief Errors in a list. @param diagnostics Required. @return The count. */
TB_API size_t tb_data_diagnostics_errors(const tb_data_diagnostics *diagnostics);

/** @brief Warnings in a list. @param diagnostics Required. @return The count. */
TB_API size_t tb_data_diagnostics_warnings(const tb_data_diagnostics *diagnostics);

/**
 * @brief A diagnostic by position.
 * @param diagnostics Required. @param index Below tb_data_diagnostics_count().
 * @param[out] diagnostic Required; valid until the list is cleared or destroyed.
 */
TB_API void tb_data_diagnostics_at(const tb_data_diagnostics *diagnostics, size_t index,
                                   tb_data_diagnostic *diagnostic);

/**
 * @brief Add a diagnostic of a file as a whole, such as one that cannot be
 * read, as a module that reads files of the data model reports them.
 * @param diagnostics A list, or NULL to do nothing. @param severity Error or warning.
 * @param file_name The file's name; NULL for none. Copied.
 * @param reason A short phrase in lower case with static storage duration.
 * @param detail What was named; NULL for none. Copied.
 */
TB_API void tb_data_diagnostics_add(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                                    const char *file_name, const char *reason, const char *detail);

/**
 * @brief Add a diagnostic at a value of a document, with its document's file,
 * the value's line, column and JSON path, as a module that uses a document
 * reports what it refuses of it.
 * @param diagnostics A list, or NULL to do nothing. @param severity Error or warning.
 * @param node Required. @param reason As tb_data_diagnostics_add().
 * @param detail As tb_data_diagnostics_add().
 */
TB_API void tb_data_diagnostics_add_at(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                                       const tb_data_node *node, const char *reason,
                                       const char *detail);

/* -------------------------------------------------------------------------
 * Documents.
 * ------------------------------------------------------------------------- */

/** @brief How to load a file. Zero-initialize for the run stage and any format. */
typedef struct tb_data_load_options
{
    const char *file_name; /**< For diagnostics; NULL for none. Copied. */
    const char *format;    /**< The format the file must be; NULL for any registered. */
    tb_data_stage stage;   /**< What the file is checked for. */
    /** Optional: references to resources and scenes must name files that it
     * has. NULL checks their form only. Borrowed for the load. */
    struct tb_vfs *vfs;
    /** Give the document even when it has errors, as an editor wants it, with
     * the values that failed kept as written. */
    bool keep_on_error;
} tb_data_load_options;

/**
 * @brief Load a file from its text: parse it, migrate it to its format's
 * version, and check it, filling in every value it leaves out.
 *
 * Every error and warning goes to `diagnostics`, not only the first.
 * @param registry Required; it must outlive the document.
 * @param text The text; NULL only at length zero. Copied.
 * @param length Bytes of text; at most 64 MiB.
 * @param options Optional.
 * @param[out] document Required; receives the document on success, and with `keep_on_error` on
 * INVALID once the file's format and version were read, the caller's to release with
 * tb_data_document_destroy(); NULL otherwise.
 * @param diagnostics Optional; what was found is added to it.
 * @return OK, with warnings perhaps; MALFORMED for text that is not JSON;
 * TOO_LARGE; INVALID for a file with errors, a format not registered or not
 * the one asked for, a version newer than the format's, or a migration that
 * failed or is missing.
 */
TB_API tb_data_result tb_data_load(const tb_data_registry *registry, const char *text,
                                   size_t length, const tb_data_load_options *options,
                                   tb_data_document **document, tb_data_diagnostics *diagnostics);

/**
 * @brief tb_data_load() of a file read through a VFS.
 * @param registry Required. @param vfs Required. @param path Required; the
 * file's name in the VFS, and its name in diagnostics unless the options
 * give one. @param options Optional.
 * @param[out] document Required; receives the document as tb_data_load() gives it, the caller's to
 * release with tb_data_document_destroy(); NULL otherwise.
 * @param diagnostics Optional.
 * @return As tb_data_load(), or NOT_FOUND or INPUT_FAILED.
 */
TB_API tb_data_result tb_data_load_file(const tb_data_registry *registry, struct tb_vfs *vfs,
                                        const char *path, const tb_data_load_options *options,
                                        tb_data_document **document,
                                        tb_data_diagnostics *diagnostics);

/**
 * @brief A new document of a format, every value its default, as an editor
 * makes a new file.
 * @param registry Required. @param format A registered format's name.
 * @param[out] document Required; receives the document, the caller's to release with
 * tb_data_document_destroy(); NULL on failure.
 * @return OK, NOT_FOUND, or INVALID when the root type is not registered.
 */
TB_API tb_data_result tb_data_document_create(const tb_data_registry *registry, const char *format,
                                              tb_data_document **document);

/** @brief Release a document. @param document A document, or NULL to do nothing. */
TB_API void tb_data_document_destroy(tb_data_document *document);

/**
 * @brief Check a document again, as after edits, or for another stage:
 * values its types leave out are filled in.
 * @param document Required. @param options Optional; the format is ignored.
 * @param diagnostics Optional.
 * @return OK, or INVALID.
 */
TB_API tb_data_result tb_data_check_document(tb_data_document *document,
                                             const tb_data_load_options *options,
                                             tb_data_diagnostics *diagnostics);

/**
 * @brief Write a document as its file, deterministically: indented two
 * spaces, `format` and `version` first, every field of a type in the order
 * it was added, defaults included, maps by key or by their type's order
 * field, and values not described as they were read.
 * @param document Required. @param sink Required open stream that can write.
 * @return OK; OUTPUT_FAILED when the sink refused; INVALID for text that is
 * not UTF-8, or a number that is not finite, set by a caller.
 */
TB_API tb_data_result tb_data_save(const tb_data_document *document, tb_stream *sink);

/** @brief The format of a document. @param document Required.
 * @return Its name, the document's, valid until the document is destroyed; never NULL. */
TB_API const char *tb_data_document_format(const tb_data_document *document);

/**
 * @brief The version a document's file was written in, before any migration.
 * @param document Required. @return The version; the format's for a new document.
 */
TB_API int64_t tb_data_document_file_version(const tb_data_document *document);

/**
 * @brief The root object, without `format` and `version`. @param document Required.
 * @return The root, the document's, valid until the document is destroyed; never NULL.
 */
TB_API tb_data_node *tb_data_root(tb_data_document *document);

/**
 * @brief Write the JSON Schema (2020-12) of a format: its root type and every
 * type registered, with kinds, defaults, ranges, choices and documentation,
 * and `x-badger-*` keywords for what JSON Schema has no word for.
 * @param registry Required. @param format A registered format's name.
 * @param sink Required open stream that can write.
 * @return OK, NOT_FOUND, or OUTPUT_FAILED.
 */
TB_API tb_data_result tb_data_write_schema(const tb_data_registry *registry, const char *format,
                                           tb_stream *sink);

/* -------------------------------------------------------------------------
 * Nodes.
 * ------------------------------------------------------------------------- */

/** @brief What a node holds. */
typedef enum tb_data_shape
{
    TB_DATA_NULL,   /**< `null`. */
    TB_DATA_BOOL,   /**< `true` or `false`. */
    TB_DATA_NUMBER, /**< A number. */
    TB_DATA_STRING, /**< A string. */
    TB_DATA_ARRAY,  /**< An array. */
    TB_DATA_OBJECT  /**< An object. */
} tb_data_shape;

/** @brief What a node holds. @param node Required.
 * @return Its shape. */
TB_API tb_data_shape tb_data_node_shape(const tb_data_node *node);

/**
 * @brief The field a node is the value of, once checked.
 * @param node Required. @param[out] info Optional; strings belong to the registry.
 * @return false for a node no field describes: the root, a value of `any`, or
 * one inside a component not registered.
 */
TB_API bool tb_data_node_field(const tb_data_node *node, tb_data_field_info *info);

/**
 * @brief The struct or component type of an object node, once checked.
 * @param node Required.
 * @return The type, the registry's, valid until tb_data_remove_type() removes it or the registry
 * is destroyed; NULL for a node no check found to be an object of a type.
 */
TB_API const tb_data_type *tb_data_node_type(const tb_data_node *node);

/**
 * @brief Whether the file left a node out, and the check filled in its default.
 * @param node Required.
 * @return true for a value the check filled in; false for one the file gave.
 */
TB_API bool tb_data_node_defaulted(const tb_data_node *node);

/**
 * @brief The JSON path of a node, `$.actors.ship.components["light#rim"]`.
 * @param node Required. @param buffer Room for it; cut short, always ended
 * with a NUL. @param capacity Bytes of `buffer`, above 0.
 * @return The path's length, which may be more than was written.
 */
TB_API size_t tb_data_node_path(const tb_data_node *node, char *buffer, size_t capacity);

/** @brief A boolean, or false for any other shape. @param node Required.
 * @return The boolean; false for any other shape. */
TB_API bool tb_data_bool(const tb_data_node *node);

/**
 * @brief A number as an integer: exactly, or truncated toward zero; 0 for any other shape.
 * @param node Required.
 * @return The integer; 0 for any other shape and for NaN; INT64_MIN or INT64_MAX, whichever is
 * nearer, for a number outside their range.
 */
TB_API int64_t tb_data_int(const tb_data_node *node);

/** @brief A number as a double; 0 for any other shape. @param node Required.
 * @return The number; 0 for any other shape. */
TB_API double tb_data_float(const tb_data_node *node);

/**
 * @brief A string, with a NUL after it; "" for any other shape.
 * @param node Required. @param[out] length Optional; bytes before the NUL.
 * @return The text, the document's, valid until the node changes; a string with static storage
 * duration for any other shape. Never NULL.
 */
TB_API const char *tb_data_string(const tb_data_node *node, size_t *length);

/**
 * @brief The numbers of an array, as a vector or a color is.
 * @param node Required. @param[out] values Room for `count`.
 * @param count Numbers wanted.
 * @return false, writing nothing, unless the node is an array of exactly `count` numbers.
 */
TB_API bool tb_data_floats(const tb_data_node *node, double *values, size_t count);

/** @brief Values in an array, or members in an object; 0 otherwise. @param node Required.
 * @return The count; 0 for a node that is neither. */
TB_API size_t tb_data_count(const tb_data_node *node);

/**
 * @brief A value of an array, or of an object's member, by position.
 * @param node Required array or object. @param index Below tb_data_count().
 * @return The value, the document's, valid until it is removed or the document is destroyed; never
 * NULL.
 */
TB_API tb_data_node *tb_data_at(const tb_data_node *node, size_t index);

/**
 * @brief The key of an object's member, by position.
 * @param node Required object. @param index Below tb_data_count().
 * @return The key, the document's, valid until the member is renamed or removed; never NULL.
 */
TB_API const char *tb_data_key_at(const tb_data_node *node, size_t index);

/**
 * @brief An object's member by key.
 * @param node Required. @param key Required.
 * @return The value, the document's, valid until it is removed or the document is destroyed; NULL
 * when there is none or the node is not an object.
 */
TB_API tb_data_node *tb_data_get(const tb_data_node *node, const char *key);

/**
 * @brief A node at a path of keys and indexes from another, separated by `.`:
 * `"startup.scene"`, `"flow.states.title.transitions.0.to"`. Keys holding a
 * `.` cannot be named so; use tb_data_get().
 * @param node Required. @param path Required; "" is the node itself.
 * @return The node, the document's, valid until it is removed or the document is destroyed; NULL
 * when a step of the path names nothing.
 */
TB_API tb_data_node *tb_data_find(tb_data_node *node, const char *path);

/** @brief Make a node null. @param node Required; its old value is released with the document. */
TB_API void tb_data_set_null(tb_data_node *node);

/** @brief Make a node a boolean. @param node Required. @param value The value. */
TB_API void tb_data_set_bool(tb_data_node *node, bool value);

/** @brief Make a node an integer. @param node Required. @param value The value. */
TB_API void tb_data_set_int(tb_data_node *node, int64_t value);

/** @brief Make a node a double; a value not finite fails tb_data_save(). @param node Required.
 * @param value The value. */
TB_API void tb_data_set_float(tb_data_node *node, double value);

/**
 * @brief Make a node a string. @param node Required.
 * @param text Copied; NULL only at length zero. @param length Its bytes.
 */
TB_API void tb_data_set_string(tb_data_node *node, const char *text, size_t length);

/**
 * @brief Make a node an array of numbers, as a vector or a color is.
 * @param node Required. @param values Copied. @param count Their number.
 */
TB_API void tb_data_set_floats(tb_data_node *node, const double *values, size_t count);

/** @brief Make a node an empty array. @param node Required. */
TB_API void tb_data_set_array(tb_data_node *node);

/** @brief Make a node an empty object. @param node Required. */
TB_API void tb_data_set_object(tb_data_node *node);

/**
 * @brief Add a null value to the end of an array. @param node Required array.
 * @return The new value, the document's, valid until it is removed or the document is destroyed;
 * never NULL.
 */
TB_API tb_data_node *tb_data_append(tb_data_node *node);

/**
 * @brief An object's member by key, added as null at the end when it has none.
 * @param node Required object. @param key Required; copied.
 * @return The member's value, the document's, valid until it is removed or the document is
 * destroyed; never NULL.
 */
TB_API tb_data_node *tb_data_put(tb_data_node *node, const char *key);

/**
 * @brief Remove an object's member, or an array's value.
 * @param node Required object or array. @param index Below tb_data_count().
 */
TB_API void tb_data_remove_at(tb_data_node *node, size_t index);

/**
 * @brief Remove an object's member by key. @param node Required. @param key Required.
 * @return false when there was none.
 */
TB_API bool tb_data_remove(tb_data_node *node, const char *key);

/**
 * @brief Rename an object's member, keeping its place and value, as a
 * migration renames a key.
 * @param node Required. @param from Required. @param to Required; copied.
 * @return false when there is no `from`, or there is a `to` already.
 */
TB_API bool tb_data_rename(tb_data_node *node, const char *from, const char *to);

/**
 * @brief Move a value to another place, as a migration moves a key into a
 * new object: `to` takes the value of `from`, and `from` becomes null.
 * @param from Required. @param to Required, of the same document.
 */
TB_API void tb_data_move(tb_data_node *from, tb_data_node *to);

/**
 * @brief Make a node a copy of another, and of everything inside it, as a
 * scene's instance copies the actors of the scene it places.
 * @param node Required; its old value is released with its document.
 * @param source Required; of any document, and not inside `node`. Check the
 * document again (tb_data_check_document()) to describe what was copied.
 */
TB_API void tb_data_set_copy(tb_data_node *node, const tb_data_node *source);

/* -------------------------------------------------------------------------
 * Checks, for types' check functions and migrations.
 * ------------------------------------------------------------------------- */

/**
 * @brief Report an error at a node. @param check Required.
 * @param node Required, of the document checked. @param reason A short phrase
 * in lower case with static storage duration. @param detail What was named; NULL for none.
 */
TB_API void tb_data_check_error(tb_data_check *check, const tb_data_node *node, const char *reason,
                                const char *detail);

/** @brief Report a warning at a node; as tb_data_check_error().
 * @param check Required.
 * @param node Required, of the document checked.
 * @param reason A short phrase in lower case with static storage duration; required.
 * @param detail What was named; NULL for none. */
TB_API void tb_data_check_warning(tb_data_check *check, const tb_data_node *node,
                                  const char *reason, const char *detail);

/**
 * @brief Check an object against a type, as a struct field's value is, filling
 * in its defaults: for a component whose values are typed by another
 * registration, as a `script` component's `properties` are by its class.
 * @param check Required. @param object Required. @param type Required.
 */
TB_API void tb_data_check_as(tb_data_check *check, tb_data_node *object, const tb_data_type *type);

/** @brief The registry of a check. @param check Required.
 * @return The registry of the document checked, borrowed: its owner's, valid while the check runs.
 * Never NULL. */
TB_API const tb_data_registry *tb_data_check_registry(const tb_data_check *check);

/** @brief The stage a check is for. @param check Required.
 * @return The stage. */
TB_API tb_data_stage tb_data_check_stage(const tb_data_check *check);

/* -------------------------------------------------------------------------
 * C structures: one table of members for the data model, files and the
 * inspector.
 * ------------------------------------------------------------------------- */

/**
 * @brief A member of a C structure, as a table's row: what it is called,
 * what it holds, where it is, what it takes, and what a person is told of
 * it. A table of members is written once, beside the structure, and read
 * by everything that needs the structure's shape:
 *
 * - **files**: tb_data_struct_save_file() and tb_data_struct_load_file()
 *   write and read the structure as JSON, and tb_data_struct_defaults(),
 *   tb_data_struct_equal() and tb_data_struct_check() set, compare and
 *   check it;
 * - **the data model**: tb_data_add_members() registers the table as a
 *   type's fields, so that a document of a versioned format is filled from
 *   the structure and read back into it (tb_data_struct_to_node(),
 *   tb_data_struct_from_node());
 * - **the GUI**: an inspector shows a row for each member
 *   (tb_inspector_struct_source() in badger/gui.h).
 *
 * @code
 * typedef struct player { char name[32]; int32_t level; float health; tb_vec3 at; } player;
 * static const tb_data_member player_members[] = {
 *     {.name = "name", .kind = TB_DATA_KIND_STRING, TB_DATA_MEMBER(player, name)},
 *     {.name = "level", .kind = TB_DATA_KIND_INT, .minimum = 1, .maximum = 99,
 *      .default_json = "1", TB_DATA_MEMBER(player, level)},
 *     {.name = "health", .kind = TB_DATA_KIND_FLOAT, .minimum = 0, .maximum = 1,
 *      .default_json = "1", TB_DATA_MEMBER(player, health)},
 *     {.name = "at", .kind = TB_DATA_KIND_VEC3, TB_DATA_MEMBER(player, at)},
 * };
 * tb_data_struct_save_file(path, player_members, 4, &hero, NULL);
 * tb_data_struct_load_file(path, player_members, 4, &hero, &error);
 * @endcode
 *
 * **What a member is in C**, by its kind and its `size`:
 *
 * | Kind | In the structure | In JSON |
 * | --- | --- | --- |
 * | `BOOL` | `bool` | `true` or `false` |
 * | `INT` | a signed integer of 1, 2, 4 or 8 bytes; 4 when `size` is 0 | a whole number |
 * | `FLOAT` | a `float`, or a `double` when `size` is 8 | a number |
 * | `STRING`, `RESOURCE`, `SCENE`, `ACTOR` | `char[size]`, ended by a NUL | a string |
 * | `ENUM` | an `int32_t` index of `choices` | the choice's name |
 * | `VEC2`, `VEC3`, `VEC4`, `COLOR` | 2, 3, 4 and 4 `float`s | an array of numbers |
 * | `STRUCT` | a structure of `size` bytes, described by `members` | an object |
 *
 * With a `count` above 1 the member is an array of that many, and in JSON
 * an array of at most that many: elements a file leaves out keep their
 * values. Lists, maps and components have no place in a C structure and
 * are refused. Zero-initialize a row, then give a name, a kind and where
 * the member is.
 *
 * This is the primitive layer of structures, with tb_data_member_get() and
 * tb_data_member_set(); the functions named `tb_data_struct_` are its
 * productivity layer.
 */
typedef struct tb_data_member
{
    /** What files and a history call it, and its label when it has none.
     * `a-z 0-9 _`, beginning with a letter, to be registered as a field. Required. */
    const char *name;
    const char *label; /**< What a person reads before its editor; NULL is its name. */
    tb_data_kind kind; /**< What it holds. */
    /** The heading an inspector puts it under: members of one group, one
     * after another, share an expander. NULL for none. */
    const char *group;
    /** The least a number is, and each number of a vector; with `maximum`
     * both 0, any. One bound alone is written with `HUGE_VAL` for the other. */
    double minimum;
    double maximum;             /**< The most a number is. */
    double step;                /**< What an editor's arrow steps by; 0 is 1, or 0.1 of a float. */
    const char *const *choices; /**< An enumeration's names; required for one. */
    size_t choice_count;        /**< How many. */
    bool read_only;             /**< Shown by an inspector, and not edited. Files still read it. */
    const char *doc; /**< A sentence for people: an inspector's tooltip. NULL for none. */
    /** Its default, as JSON text, as #tb_data_field_info's is: `"0.5"`,
     * `"[0, 1, 0]"`, `"\"Player\""`, an enumeration's as its choice's name.
     * NULL for the kind's own: false, 0, "", the first choice, zeros, opaque
     * white, and for a structure its members' defaults. */
    const char *default_json;
    size_t offset; /**< Where it is in the structure: `offsetof`. */
    /** The bytes of one element: `sizeof`. 0 for the kind's usual: a
     * `bool`, an `int32_t`, a `float`, the vector's floats. Required for
     * text, which it bounds, and for a structure. */
    size_t size;
    size_t count; /**< Elements, for an array; 0 and 1 are one. */
    /** For #TB_DATA_KIND_STRUCT: the table of the structure it holds. */
    const struct tb_data_member *members;
    size_t member_count; /**< Rows of `members`. */
    /** For #TB_DATA_KIND_STRUCT registered by tb_data_add_members(): the
     * name of the registered type of the structure it holds. */
    const char *type;
    void *user; /**< The caller's own; an inspector's source reads it. */
} tb_data_member;

/** @brief Where a member is and how large, in a row of a table:
 * `{.name = "level", .kind = TB_DATA_KIND_INT, TB_DATA_MEMBER(player, level)}`. */
#define TB_DATA_MEMBER(type, member)                                                               \
    .offset = offsetof(type, member), .size = sizeof(((type *)0)->member)

/** @brief As #TB_DATA_MEMBER, for a member that is an array: the size is an
 * element's and the count is the array's. */
#define TB_DATA_MEMBER_ARRAY(type, member)                                                         \
    .offset = offsetof(type, member), .size = sizeof(((type *)0)->member[0]),                      \
    .count = sizeof(((type *)0)->member) / sizeof(((type *)0)->member[0])

/** @brief The bytes of text a #tb_data_value holds, its NUL included. */
#define TB_DATA_VALUE_TEXT_SIZE 256

/** @brief One element of a member, out of its structure: plain data, copied
 * freely. Which field holds it is its kind's. */
typedef struct tb_data_value
{
    tb_data_kind kind; /**< The member's. */
    bool boolean;      /**< #TB_DATA_KIND_BOOL. */
    int64_t integer;   /**< #TB_DATA_KIND_INT. */
    double number;     /**< #TB_DATA_KIND_FLOAT. */
    int32_t choice;    /**< #TB_DATA_KIND_ENUM: an index of the member's choices. */
    float vector[4];   /**< The vectors' numbers, and a color's red, green, blue and alpha. */
    /** #TB_DATA_KIND_STRING and the references; NUL-terminated. */
    char text[TB_DATA_VALUE_TEXT_SIZE];
} tb_data_value;

/** @brief Bytes of the member's name in a #tb_data_struct_error. */
#define TB_DATA_STRUCT_MEMBER_CAPACITY 128

/** @brief Bytes of the message in a #tb_data_struct_error. */
#define TB_DATA_STRUCT_MESSAGE_CAPACITY 256

/** @brief Which member of a structure was at fault, and why. */
typedef struct tb_data_struct_error
{
    tb_data_result result; /**< As the function returned. */
    /** The member at fault, as a path from the structure: `"level"`,
     * `"items[3].count"`; "" when the fault is in none, as for a file that
     * is not JSON. */
    char member[TB_DATA_STRUCT_MEMBER_CAPACITY];
    const char *reason; /**< A short phrase: "above its maximum"; static; "" for none. */
    size_t line;        /**< In the text read, from 1; 0 when there is none. */
    size_t column;      /**< Byte in the line, from 1; 0 with `line`. */
    /** All of it, for a log or a person: `"prefs.json:4:23: level: above its maximum"`. */
    char message[TB_DATA_STRUCT_MESSAGE_CAPACITY];
} tb_data_struct_error;

/**
 * @brief Read one element of a member out of a structure.
 * @param member Required. @param object The structure; required.
 * @param index The element, below the member's count; 0 for a member that
 * is not an array.
 * @param[out] value Required; its kind is the member's. Text longer than a
 * value holds is cut at #TB_DATA_VALUE_TEXT_SIZE - 1 bytes.
 * @return false, with the value zero, for an index past the count, a
 * structure, a kind a C structure cannot hold, or a size the kind has not.
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API bool tb_data_member_get(const tb_data_member *member, const void *object, size_t index,
                               tb_data_value *value);

/**
 * @brief Write one element of a member into a structure, as it is given:
 * its range is not looked at; see tb_data_member_check() and
 * tb_data_member_keep().
 * @param member Required. @param object The structure; required.
 * @param index As tb_data_member_get(). @param value Required; of the
 * member's kind.
 * @return false, with the structure untouched, for what
 * tb_data_member_get() refuses, a value of another kind, text that does
 * not fit the member's `size`, a choice the member has not, or a number
 * its bytes cannot hold.
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API bool tb_data_member_set(const tb_data_member *member, void *object, size_t index,
                               const tb_data_value *value);

/**
 * @brief Whether a member takes a value: its numbers within its range, its
 * choice one it has, its text short enough.
 * @param member Required. @param value Required.
 * @return NULL when it does; otherwise why not, as a short phrase with
 * static storage duration: "below its minimum".
 * @par Threading Thread-safe.
 */
TB_API const char *tb_data_member_check(const tb_data_member *member, const tb_data_value *value);

/**
 * @brief Bring a value's numbers within a member's range, as an editor
 * keeps what a person types: the nearest bound for one outside.
 * @param member Required. @param[in,out] value Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_data_member_keep(const tb_data_member *member, tb_data_value *value);

/**
 * @brief Set every member of a structure to its default.
 * @param members The table; required. @param count Its rows.
 * @param[out] object The structure; required.
 * @param[out] error Optional; which member's default was wrong.
 * @return OK; INVALID for a default that is not JSON of its member's kind,
 * or a row that describes no member, with the structure partly set.
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API tb_data_result tb_data_struct_defaults(const tb_data_member *members, size_t count,
                                              void *object, tb_data_struct_error *error);

/**
 * @brief Whether two structures hold the same in every member of the
 * table: text up to its NUL, numbers by value. What the table does not
 * name, padding included, is not compared.
 * @param members The table; required. @param count Its rows.
 * @param left A structure; required. @param right Another; required.
 * @return true when every member the table names is equal in both, as it is for a table of no
 * rows.
 * @par Threading Thread-safe.
 */
TB_API bool tb_data_struct_equal(const tb_data_member *members, size_t count, const void *left,
                                 const void *right);

/**
 * @brief Check a structure against its table: every number within its
 * member's range, every choice one its member has, every text ended.
 * @param members The table; required. @param count Its rows.
 * @param object The structure; required.
 * @param[out] error Optional; the first member at fault, and why.
 * @return OK, or INVALID.
 * @par Threading Thread-safe.
 */
TB_API tb_data_result tb_data_struct_check(const tb_data_member *members, size_t count,
                                           const void *object, tb_data_struct_error *error);

struct tb_json_writer;
struct tb_json_value;

/**
 * @brief Write a structure as one JSON object, a key for each member in
 * the table's order, into a document being written: the structure's part
 * of a larger file.
 * @param members The table; required. @param count Its rows.
 * @param object The structure; required.
 * @param writer A writer of badger/json.h, where a value is due; required.
 * @param[out] error Optional; the member that cannot be written.
 * @return OK; INVALID for a number that is not finite, a choice its member
 * has not, or text that is not UTF-8 or not ended, with nothing written.
 * @par Threading Thread-safe; the writer is externally synchronized.
 */
TB_API tb_data_result tb_data_struct_write_json(const tb_data_member *members, size_t count,
                                                const void *object, struct tb_json_writer *writer,
                                                tb_data_struct_error *error);

/**
 * @brief Read a structure from a JSON object of a parsed document: each
 * member from the key of its name, checked against its kind and its range.
 * A member the object does not name keeps what the structure holds. The
 * structure is changed only when the whole object is accepted.
 * @param members The table; required. @param count Its rows.
 * @param[in,out] object The structure; required.
 * @param value A value of badger/json.h; required.
 * @param[out] error Optional; the member at fault, and why. Its line and
 * column are 0: the value does not say where it was.
 * @return OK; INVALID for a value that is not an object, a key no member
 * has, a value that is not of its member's kind, or one out of its range.
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API tb_data_result tb_data_struct_read_json(const tb_data_member *members, size_t count,
                                               void *object, const struct tb_json_value *value,
                                               tb_data_struct_error *error);

/**
 * @brief Write a structure as a JSON file's text, indented, to a stream.
 * @param members The table; required. @param count Its rows.
 * @param object The structure; required. @param sink An open stream that
 * can write; required. @param[out] error Optional.
 * @return OK; INVALID as tb_data_struct_write_json(); OUTPUT_FAILED when
 * the sink refused.
 * @par Threading Thread-safe; the stream is externally synchronized.
 */
TB_API tb_data_result tb_data_struct_save(const tb_data_member *members, size_t count,
                                          const void *object, tb_stream *sink,
                                          tb_data_struct_error *error);

/**
 * @brief Read a structure from a JSON file's text, as
 * tb_data_struct_read_json() reads it. The text may hold comments and
 * trailing commas, as files people edit do.
 * @param members The table; required. @param count Its rows.
 * @param[in,out] object The structure; required; unchanged on failure.
 * @param text The text; NULL only at length zero. @param length Its bytes.
 * @param name The text's name in the error's message; NULL for none.
 * @param[out] error Optional; the member at fault, why, and its line and column.
 * @return OK; MALFORMED for text that is not JSON; TOO_LARGE; INVALID as
 * tb_data_struct_read_json().
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API tb_data_result tb_data_struct_load(const tb_data_member *members, size_t count, void *object,
                                          const char *text, size_t length, const char *name,
                                          tb_data_struct_error *error);

/**
 * @brief Save a structure to a file in one call: its JSON text, put in
 * place of the file in one step (tb_fs_replace_file()), so that a reader
 * finds the old file or the new one, whole. Its primitives are
 * tb_data_member_get(), the JSON writer and the file system.
 * @param path The file, as a native UTF-8 path; its directory must exist.
 * @param members The table; required. @param count Its rows.
 * @param object The structure; required. @param[out] error Optional.
 * @return OK; INVALID as tb_data_struct_write_json(), with no file
 * written; OUTPUT_FAILED when the file could not be written, with the old
 * file intact.
 * @par Threading Thread-safe; two saves of one path each land whole, in an
 * order the file system chooses.
 */
TB_API tb_data_result tb_data_struct_save_file(const char *path, const tb_data_member *members,
                                               size_t count, const void *object,
                                               tb_data_struct_error *error);

/**
 * @brief Load a structure from a file in one call, as
 * tb_data_struct_load() reads its text. A program sets its defaults first
 * (tb_data_struct_defaults()), so that a file that is not there, or that
 * leaves a member out, leaves the default.
 * @param path The file, as a native UTF-8 path.
 * @param members The table; required. @param count Its rows.
 * @param[in,out] object The structure; required; unchanged on failure.
 * @param[out] error Optional; the member at fault, why and where.
 * @return OK; NOT_FOUND when there is no such file; INPUT_FAILED when it
 * cannot be read; TOO_LARGE past 64 MiB; MALFORMED or INVALID as
 * tb_data_struct_load().
 * @par Threading Thread-safe; the structure is the caller's to synchronize.
 */
TB_API tb_data_result tb_data_struct_load_file(const char *path, const tb_data_member *members,
                                               size_t count, void *object,
                                               tb_data_struct_error *error);

/**
 * @brief Register a table's members as the fields of a type, after the
 * fields it has: the same names, kinds, ranges, choices, defaults and
 * documentation, an array as a list, and a structure as a field of its
 * member's `type`. A format whose root is that type is then a versioned
 * file of the structure, with migrations.
 * @param type A type of tb_data_define_type(); required.
 * @param members The table; required. @param count Its rows.
 * @return OK; INVALID or DUPLICATE as tb_data_add_field() returns them,
 * with the fields before the one refused added; INVALID also for a
 * structure member without a `type`.
 * @par Threading As tb_data_add_field().
 */
TB_API tb_data_result tb_data_add_members(tb_data_type *type, const tb_data_member *members,
                                          size_t count);

/**
 * @brief Fill an object of a document from a structure: a member of the
 * object for each member of the table, as tb_data_struct_write_json()
 * writes them. The node becomes an object if it is not one; members it has
 * that the table does not name are kept.
 * @param members The table; required. @param count Its rows.
 * @param object The structure; required. @param node A node; required.
 * @param[out] error Optional.
 * @return OK; INVALID as tb_data_struct_write_json(), with the node untouched.
 * @par Threading The document is externally synchronized.
 */
TB_API tb_data_result tb_data_struct_to_node(const tb_data_member *members, size_t count,
                                             const void *object, tb_data_node *node,
                                             tb_data_struct_error *error);

/**
 * @brief Read a structure from an object of a document, as
 * tb_data_struct_read_json() reads one of JSON: once a file was loaded,
 * migrated and checked, its values become the structure's.
 * @param members The table; required. @param count Its rows.
 * @param[in,out] object The structure; required; unchanged on failure.
 * @param node A node; required. @param[out] error Optional.
 * @return OK, or INVALID.
 * @par Threading The document is externally synchronized.
 */
TB_API tb_data_result tb_data_struct_from_node(const tb_data_member *members, size_t count,
                                               void *object, const tb_data_node *node,
                                               tb_data_struct_error *error);

/* -------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

/** @brief Bytes of an ID that tb_data_make_id() makes, without its NUL. */
#define TB_DATA_ID_LENGTH 8

/**
 * @brief Make a new random ID for an actor or a scene: eight lower-case
 * letters and digits, as an editor gives a new actor.
 * @param buffer Room for #TB_DATA_ID_LENGTH bytes and a NUL.
 * @return false when the system's generator failed.
 * @par Threading Thread-safe.
 */
TB_API bool tb_data_make_id(char buffer[TB_DATA_ID_LENGTH + 1]);

/**
 * @brief Whether a text is an ID: 1 to 64 of `A-Z a-z 0-9 _ -`.
 * @param text Required.
 * @return false for an empty text, one of more than 64 bytes, or one with any other character.
 * @par Threading Thread-safe.
 */
TB_API bool tb_data_is_id(const char *text);

/**
 * @brief The name of a kind, as files and schemas write it: `"vec3"`.
 * @param kind Any value.
 * @return A string with static storage duration; "unknown" for no kind. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_data_kind_name(tb_data_kind kind);

/**
 * @brief Name a result: "ok", "invalid argument".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_data_result_name(tb_data_result result);

#endif
