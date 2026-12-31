/* The documentation index (badger/doc.h): what a project declares, read from
 * its files, merged across the files that open one module, and looked up by
 * name in go doc's forms. */
#include "badger/doc.h"

#include "doc_internal.h"

#include "badger/arena.h"
#include "badger/array.h"
#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/path.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The largest file the index reads: far past any source a person writes. */
#define TB_DOC_MAX_FILE_BYTES ((size_t)16 * 1024 * 1024)
/* The largest project.json the index reads. */
#define TB_DOC_MAX_MANIFEST_BYTES ((size_t)4 * 1024 * 1024)
/* How deep the index goes into a project's directories, so that a loop of
 * links cannot keep it going. */
#define TB_DOC_MAX_DEPTH 32

/* A source the index read, normalized, in its arena. */
typedef struct tb_doc_source
{
    const char *file;
    const char *text;
    size_t length;
} tb_doc_source;

struct tb_doc_index
{
    tb_arena *arena;    /* the entries, the problems and every string of them */
    tb_array *entries;  /* tb_doc_entry *, in the order declared */
    tb_array *problems; /* tb_doc_problem */
    tb_array *sources;  /* tb_doc_source: what each file read held */
    tb_doc_project project;
};

/* ---------------------------------------------------------------------------
 * Strings in the index's arena.
 * ------------------------------------------------------------------------- */

static const char *tb_doc_keep_bytes(tb_doc_index *index, const char *text, size_t length)
{
    if (length == 0)
    {
        return "";
    }
    char *kept = (char *)tb_arena_alloc(index->arena, length + 1, 1);
    memcpy(kept, text, length);
    kept[length] = '\0';
    return kept;
}

static const char *tb_doc_keep(tb_doc_index *index, const char *text)
{
    if (text == NULL)
    {
        return "";
    }
    return tb_doc_keep_bytes(index, text, tb_str_length(text));
}

/* ---------------------------------------------------------------------------
 * The index.
 * ------------------------------------------------------------------------- */

tb_doc_index *tb_doc_index_create(void)
{
    tb_doc_index *index = TB_NEW(tb_doc_index);
    index->arena = tb_arena_create(0);
    index->entries = TB_ARRAY_CREATE(NULL, tb_doc_entry *);
    index->problems = TB_ARRAY_CREATE(NULL, tb_doc_problem);
    index->sources = TB_ARRAY_CREATE(NULL, tb_doc_source);
    index->project.name = "";
    index->project.namespace_name = "";
    index->project.module = "";
    index->project.description = "";
    index->project.version = "";
    return index;
}

void tb_doc_index_destroy(tb_doc_index *index)
{
    if (index == NULL)
    {
        return;
    }
    tb_array_destroy(index->entries);
    tb_array_destroy(index->problems);
    tb_array_destroy(index->sources);
    tb_arena_destroy(index->arena);
    tb_free(index);
}

void tb_doc_index_set_project(tb_doc_index *index, const tb_doc_project *project)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(project != NULL);
    index->project.name = tb_doc_keep(index, project->name);
    index->project.namespace_name = tb_doc_keep(index, project->namespace_name);
    index->project.module = tb_doc_keep(index, project->module);
    index->project.description = tb_doc_keep(index, project->description);
    index->project.version = tb_doc_keep(index, project->version);
}

const tb_doc_project *tb_doc_index_project(const tb_doc_index *index)
{
    TB_ASSERT(index != NULL);
    return &index->project;
}

size_t tb_doc_index_count(const tb_doc_index *index)
{
    TB_ASSERT(index != NULL);
    return tb_array_length(index->entries);
}

const tb_doc_entry *tb_doc_index_at(const tb_doc_index *index, size_t position)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(position < tb_array_length(index->entries));
    return *TB_ARRAY_AT(index->entries, tb_doc_entry *, position);
}

size_t tb_doc_index_problem_count(const tb_doc_index *index)
{
    TB_ASSERT(index != NULL);
    return tb_array_length(index->problems);
}

const tb_doc_problem *tb_doc_index_problem_at(const tb_doc_index *index, size_t position)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(position < tb_array_length(index->problems));
    return TB_ARRAY_AT(index->problems, tb_doc_problem, position);
}

void tb_doc_index_add_problem(tb_doc_index *index, const char *file, uint32_t line,
                              const char *message)
{
    tb_doc_problem problem = {0};
    problem.file = tb_doc_keep(index, file);
    problem.line = line;
    problem.message = tb_doc_keep(index, message);
    tb_array_push(index->problems, &problem);
}

const char *tb_doc_separator_of(tb_doc_kind kind)
{
    switch (kind)
    {
    case TB_DOC_CLASS_METHOD:
        return ".";
    case TB_DOC_INSTANCE_METHOD:
    case TB_DOC_ATTRIBUTE:
    case TB_DOC_PROPERTY:
    case TB_DOC_SIGNAL:
        return "#";
    case TB_DOC_MODULE:
    case TB_DOC_CLASS:
    case TB_DOC_CONSTANT:
    default:
        return "::";
    }
}

static bool tb_doc_is_namespace(tb_doc_kind kind)
{
    return kind == TB_DOC_MODULE || kind == TB_DOC_CLASS;
}

static tb_doc_entry *tb_doc_find(const tb_doc_index *index, tb_doc_kind kind, const char *path)
{
    size_t count = tb_array_length(index->entries);
    for (size_t position = 0; position < count; position++)
    {
        tb_doc_entry *entry = *TB_ARRAY_AT(index->entries, tb_doc_entry *, position);
        bool same_kind =
            entry->kind == kind || (tb_doc_is_namespace(entry->kind) && tb_doc_is_namespace(kind));
        if (same_kind && tb_str_equal(entry->path, path))
        {
            return entry;
        }
    }
    return NULL;
}

static char *tb_doc_path_of(const tb_doc_entry *parent, tb_doc_kind kind, const char *name)
{
    if (parent == NULL)
    {
        return tb_str_dup(NULL, name);
    }
    return tb_fmt_string(NULL, "%s%s%s", parent->path, tb_doc_separator_of(kind), name);
}

tb_doc_entry *tb_doc_index_declare(tb_doc_index *index, const tb_doc_declaration *declaration)
{
    TB_ASSERT(declaration->name != NULL);
    char *path = tb_doc_path_of(declaration->parent, declaration->kind, declaration->name);
    const char *doc = declaration->doc == NULL ? "" : declaration->doc;
    tb_doc_entry *entry = tb_doc_find(index, declaration->kind, path);
    if (entry != NULL)
    {
        entry->internal = entry->internal && declaration->internal;
        if (entry->superclass[0] == '\0')
        {
            entry->superclass = tb_doc_keep(index, declaration->superclass);
        }
        bool takes_place = entry->doc[0] == '\0' && doc[0] != '\0';
        tb_str_free(NULL, path);
        if (!takes_place)
        {
            return entry;
        }
    }
    else
    {
        entry = TB_ARENA_NEW(index->arena, tb_doc_entry);
        entry->kind = declaration->kind;
        entry->name = tb_doc_keep(index, declaration->name);
        entry->path = tb_doc_keep(index, path);
        entry->parent = declaration->parent;
        entry->internal = declaration->internal;
        entry->superclass = tb_doc_keep(index, declaration->superclass);
        tb_array_push(index->entries, &entry);
        tb_str_free(NULL, path);
    }
    entry->declaration = tb_doc_keep(index, declaration->declaration);
    entry->parameters = tb_doc_keep(index, declaration->parameters);
    entry->type = tb_doc_keep(index, declaration->type);
    entry->doc = tb_doc_keep(index, doc);
    char *summary = tb_doc_summary_of(doc);
    entry->summary = tb_doc_keep(index, summary);
    tb_str_free(NULL, summary);
    entry->file = tb_doc_keep(index, declaration->file);
    entry->line = declaration->line;
    entry->end_line =
        declaration->end_line > declaration->line ? declaration->end_line : declaration->line;
    entry->access = declaration->access;
    return entry;
}

tb_doc_entry *tb_doc_index_namespace(tb_doc_index *index, const char *path, const char *file,
                                     uint32_t line, bool internal)
{
    if (path == NULL || path[0] == '\0')
    {
        return NULL;
    }
    tb_doc_entry *found = tb_doc_find(index, TB_DOC_MODULE, path);
    if (found != NULL)
    {
        return found;
    }
    /* Its parent first, then itself: A::B::C makes A, then A::B. */
    size_t length = tb_str_length(path);
    size_t split = tb_str_rfind(path, 0, length, "::");
    tb_doc_entry *parent = NULL;
    const char *name = path;
    char *parent_path = NULL;
    if (split != TB_STR_NOT_FOUND)
    {
        parent_path = tb_str_sub(NULL, path, 0, split);
        parent = tb_doc_index_namespace(index, parent_path, file, line, internal);
        name = path + split + 2;
    }
    tb_doc_declaration declaration = TB_ZERO;
    declaration.kind = TB_DOC_MODULE;
    declaration.name = name;
    declaration.parent = parent;
    declaration.file = file;
    declaration.line = line;
    declaration.internal = internal;
    char *text = tb_fmt_string(NULL, "module %s", path);
    declaration.declaration = text;
    tb_doc_entry *made = tb_doc_index_declare(index, &declaration);
    tb_str_free(NULL, text);
    tb_str_free(NULL, parent_path);
    return made;
}

void tb_doc_index_close(tb_doc_entry *entry, const char *file, uint32_t line, uint32_t end_line)
{
    if (entry->line == line && end_line >= line && tb_str_equal(entry->file, file))
    {
        entry->end_line = end_line;
    }
}

void tb_doc_index_keep_source(tb_doc_index *index, const char *file, const char *text,
                              size_t length)
{
    tb_doc_source source = {0};
    source.file = tb_doc_keep(index, file);
    source.text = tb_doc_keep_bytes(index, text, length);
    source.length = length;
    tb_array_push(index->sources, &source);
}

const char *tb_doc_index_source(const tb_doc_index *index, const char *file, size_t *length)
{
    size_t count = tb_array_length(index->sources);
    for (size_t position = 0; position < count; position++)
    {
        const tb_doc_source *source = TB_ARRAY_AT(index->sources, tb_doc_source, position);
        if (tb_str_equal(source->file, file))
        {
            *length = source->length;
            return source->text;
        }
    }
    *length = 0;
    return NULL;
}

void tb_doc_index_set_access(tb_doc_index *index, const tb_doc_entry *parent, tb_doc_kind kind,
                             const char *name, tb_doc_access access)
{
    size_t count = tb_array_length(index->entries);
    for (size_t position = 0; position < count; position++)
    {
        tb_doc_entry *entry = *TB_ARRAY_AT(index->entries, tb_doc_entry *, position);
        if (entry->parent == parent && entry->kind == kind && tb_str_equal(entry->name, name))
        {
            entry->access = access;
        }
    }
}

void tb_doc_index_refresh(tb_doc_index *index)
{
    /* A parent is always declared before what it holds, so one pass in order
     * sees each parent settled before its children. */
    size_t count = tb_array_length(index->entries);
    for (size_t position = 0; position < count; position++)
    {
        tb_doc_entry *entry = *TB_ARRAY_AT(index->entries, tb_doc_entry *, position);
        bool parent_exported = entry->parent == NULL || entry->parent->exported;
        entry->exported = parent_exported && !entry->internal && entry->access == TB_DOC_PUBLIC;
    }
}

/* ---------------------------------------------------------------------------
 * Summaries: a doc's first sentence.
 * ------------------------------------------------------------------------- */

static bool tb_doc_is_upper(char character)
{
    return character >= 'A' && character <= 'Z';
}

static bool tb_doc_is_space(char character)
{
    return character == ' ' || character == '\t' || character == '\n';
}

/* Where the first sentence of a paragraph ends: after a '.', '!' or '?'
 * followed by a space or the end, outside backticks, and not after a single
 * capital, as an initial is ("J. Smith"); Go's rule. */
static size_t tb_doc_sentence_end(const char *text, size_t length)
{
    bool in_code = false;
    for (size_t offset = 0; offset < length; offset++)
    {
        char character = text[offset];
        if (character == '`')
        {
            in_code = !in_code;
            continue;
        }
        bool ends = character == '.' || character == '!' || character == '?';
        if (in_code || !ends)
        {
            continue;
        }
        bool followed_by_space = offset + 1 == length || tb_doc_is_space(text[offset + 1]);
        bool after_initial = offset >= 1 && tb_doc_is_upper(text[offset - 1]) &&
                             (offset == 1 || tb_doc_is_space(text[offset - 2]));
        if (followed_by_space && !after_initial)
        {
            return offset + 1;
        }
    }
    return length;
}

char *tb_doc_summary_of(const char *doc)
{
    tb_array *paragraph = TB_ARRAY_CREATE(NULL, char);
    size_t length = tb_str_length(doc);
    size_t offset = 0;
    while (offset < length)
    {
        size_t end = tb_str_find_char(doc, offset, length, '\n');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        bool blank = offset == end;
        /* A line that begins with a space is code, and ends the paragraph. */
        bool code = !blank && tb_doc_is_space(doc[offset]);
        if (blank || code)
        {
            break;
        }
        if (tb_array_length(paragraph) > 0)
        {
            char space = ' ';
            tb_array_push(paragraph, &space);
        }
        tb_array_append(paragraph, doc + offset, end - offset);
        offset = end + 1;
    }
    size_t paragraph_length = tb_array_length(paragraph);
    char terminator = '\0';
    tb_array_push(paragraph, &terminator);
    const char *joined = TB_ARRAY_DATA(paragraph, char);
    size_t sentence = tb_doc_sentence_end(joined, paragraph_length);
    char *summary = tb_str_sub(NULL, joined, 0, sentence);
    tb_array_destroy(paragraph);
    return summary;
}

/* ---------------------------------------------------------------------------
 * Reading sources and projects.
 * ------------------------------------------------------------------------- */

/* The source with its lines ending in "\n" alone, as the parser's offsets
 * require. */
static tb_array *tb_doc_normalize_newlines(const char *source, size_t length)
{
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    tb_array_reserve(text, length + 1);
    for (size_t offset = 0; offset < length; offset++)
    {
        bool carriage_return_of_newline =
            source[offset] == '\r' && offset + 1 < length && source[offset + 1] == '\n';
        if (!carriage_return_of_newline)
        {
            tb_array_push(text, &source[offset]);
        }
    }
    return text;
}

tb_doc_result tb_doc_index_add_source(tb_doc_index *index, const char *file, const char *source,
                                      size_t length)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(file != NULL);
    TB_ASSERT(source != NULL || length == 0);
    size_t error = 0;
    if (length > 0 && !tb_utf8_validate(source, length, &error))
    {
        tb_doc_index_add_problem(index, file, 0, "the file is not UTF-8");
        return TB_DOC_INVALID;
    }
    tb_array *text = tb_doc_normalize_newlines(source, length);
    char terminator = '\0';
    size_t text_length = tb_array_length(text);
    tb_array_push(text, &terminator);
    tb_doc_result result = tb_doc_extract(index, file, TB_ARRAY_DATA(text, char), text_length);
    if (result == TB_DOC_OK)
    {
        tb_doc_index_keep_source(index, file, TB_ARRAY_DATA(text, char), text_length);
    }
    tb_array_destroy(text);
    tb_doc_index_refresh(index);
    return result;
}

static bool tb_doc_is_test_file(const char *name)
{
    return tb_str_ends_with(name, "_test.rb");
}

/* A directory or file the walk passes over: hidden ones, such as .badger and
 * .git, and the project's builds. */
static bool tb_doc_skips(const char *name, const char *relative)
{
    if (name[0] == '.')
    {
        return true;
    }
    return relative[0] == '\0' && tb_str_equal(name, "out");
}

/* Collects the relative paths ("lib/cli/app.rb") of the sources under a
 * directory into files (char *, on the heap). */
static tb_doc_result tb_doc_walk(const char *directory, const char *relative, size_t depth,
                                 tb_array *files)
{
    tb_doc_result result = TB_DOC_OK;
    tb_directory iterator = {0};
    char name[4096] = {0};
    size_t required = 0;
    if (depth > TB_DOC_MAX_DEPTH)
    {
        return TB_DOC_OK;
    }
    if (tb_directory_open(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                          &iterator) != TB_FS_OK)
    {
        return TB_DOC_OS_ERROR;
    }
    for (;;)
    {
        tb_fs_result next = tb_directory_next(&iterator, name, sizeof(name), &required);
        if (next == TB_FS_END)
        {
            break;
        }
        if (next == TB_FS_INVALID)
        {
            /* A name that is not Unicode names no source the index could keep. */
            continue;
        }
        if (next != TB_FS_OK)
        {
            result = TB_DOC_OS_ERROR;
            break;
        }
        if (tb_doc_skips(name, relative))
        {
            continue;
        }
        tb_path_result joined = TB_PATH_OK;
        char *child =
            tb_path_join_new(NULL, tb_fs_native_style(),
                             TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                             TB_LITERAL(tb_path_view){name, tb_str_length(name)}, &joined);
        if (child == NULL)
        {
            continue;
        }
        char *child_relative = relative[0] == '\0' ? tb_str_dup(NULL, name)
                                                   : tb_fmt_string(NULL, "%s/%s", relative, name);
        tb_fs_info info = TB_ZERO;
        if (tb_fs_query(TB_LITERAL(tb_path_view){child, tb_str_length(child)}, &info) == TB_FS_OK)
        {
            if (info.kind == TB_FS_DIRECTORY)
            {
                tb_doc_result inner = tb_doc_walk(child, child_relative, depth + 1, files);
                if (inner != TB_DOC_OK)
                {
                    result = inner;
                }
            }
            else if (info.kind == TB_FS_REGULAR && tb_str_ends_with(name, ".rb") &&
                     !tb_doc_is_test_file(name))
            {
                char *kept = child_relative;
                tb_array_push(files, &kept);
                child_relative = NULL;
            }
        }
        tb_str_free(NULL, child_relative);
        tb_str_free(NULL, child);
        if (result != TB_DOC_OK)
        {
            break;
        }
    }
    (void)tb_directory_close(&iterator);
    return result;
}

static int tb_doc_compare_paths(const void *left, const void *right, void *context)
{
    (void)context;
    const char *const *first = (const char *const *)left;
    const char *const *second = (const char *const *)right;
    return tb_str_compare(*first, *second);
}

static const char *tb_doc_manifest_text(const tb_json_value *root, const char *key)
{
    const tb_json_value *value = tb_json_find(root, key, tb_str_length(key));
    size_t length = 0;
    if (value == NULL || tb_json_type_of(value) != TB_JSON_STRING)
    {
        return "";
    }
    return tb_json_as_text(value, &length);
}

/* Reads project.json, when there is one, into the index's project. */
static tb_doc_result tb_doc_read_manifest(tb_doc_index *index, const char *directory)
{
    const char *binary = NULL;
    tb_doc_project project = TB_ZERO;
    tb_doc_result result = TB_DOC_OK;
    tb_fs_buffer buffer = {0};
    tb_arena *arena = NULL;
    const tb_json_value *root = NULL;
    char namespace_name[TB_NAME_CAPACITY] = {0};
    tb_path_result joined = TB_PATH_OK;
    char *path = tb_path_join_new(NULL, tb_fs_native_style(),
                                  TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                  TB_LITERAL(tb_path_view){"project.json", 12}, &joined);
    if (path == NULL)
    {
        return TB_DOC_OS_ERROR;
    }
    tb_fs_result read = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                                        TB_DOC_MAX_MANIFEST_BYTES, &buffer);
    if (read == TB_FS_NOT_FOUND)
    {
        goto cleanup;
    }
    if (read != TB_FS_OK)
    {
        result = read == TB_FS_TOO_LARGE ? TB_DOC_TOO_LARGE : TB_DOC_OS_ERROR;
        goto cleanup;
    }
    arena = tb_arena_create(0);
    if (tb_json_parse((const char *)buffer.data, buffer.length, NULL, arena, &root, NULL) !=
            TB_JSON_OK ||
        tb_json_type_of(root) != TB_JSON_OBJECT)
    {
        result = TB_DOC_BAD_MANIFEST;
        goto cleanup;
    }
    binary = tb_doc_manifest_text(root, "binary");
    if (binary[0] != '\0' &&
        tb_name_namespace(binary, namespace_name, sizeof(namespace_name)) != TB_NAME_OK)
    {
        namespace_name[0] = '\0';
    }
    project = TB_LITERAL(tb_doc_project){0};
    project.name = tb_doc_manifest_text(root, "name");
    project.namespace_name = namespace_name;
    project.module = tb_doc_manifest_text(root, "module");
    project.description = tb_doc_manifest_text(root, "description");
    project.version = tb_doc_manifest_text(root, "project_version");
    tb_doc_index_set_project(index, &project);

cleanup:
    if (arena != NULL)
    {
        tb_arena_destroy(arena);
    }
    tb_fs_buffer_free(&buffer);
    tb_str_free(NULL, path);
    return result;
}

/* Reads one source of a project into the index, keeping a problem when it
 * cannot. */
static void tb_doc_read_source(tb_doc_index *index, const char *directory, const char *relative)
{
    tb_fs_buffer buffer = {0};
    tb_path_result joined = TB_PATH_OK;
    char *path = tb_path_join_new(
        NULL, tb_fs_native_style(), TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
        TB_LITERAL(tb_path_view){relative, tb_str_length(relative)}, &joined);
    if (path == NULL)
    {
        tb_doc_index_add_problem(index, relative, 0, "the path is too long");
        return;
    }
    tb_fs_result read = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                                        TB_DOC_MAX_FILE_BYTES, &buffer);
    if (read == TB_FS_OK)
    {
        (void)tb_doc_index_add_source(index, relative, (const char *)buffer.data, buffer.length);
    }
    else
    {
        char *message = tb_fmt_string(NULL, "the file cannot be read: %s", tb_fs_result_name(read));
        tb_doc_index_add_problem(index, relative, 0, message);
        tb_str_free(NULL, message);
    }
    tb_fs_buffer_free(&buffer);
    tb_str_free(NULL, path);
}

tb_doc_result tb_doc_index_load_project(tb_doc_index *index, const char *directory)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(directory != NULL);
    tb_fs_info info = TB_ZERO;
    tb_fs_result queried =
        tb_fs_query(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}, &info);
    if (queried == TB_FS_NOT_FOUND || (queried == TB_FS_OK && info.kind != TB_FS_DIRECTORY))
    {
        return TB_DOC_NOT_FOUND;
    }
    if (queried != TB_FS_OK)
    {
        return TB_DOC_OS_ERROR;
    }
    tb_doc_result result = tb_doc_read_manifest(index, directory);
    if (result != TB_DOC_OK)
    {
        return result;
    }
    tb_array *files = TB_ARRAY_CREATE(NULL, char *);
    result = tb_doc_walk(directory, "", 0, files);
    size_t count = tb_array_length(files);
    char **paths = TB_ARRAY_DATA(files, char *);
    if (result == TB_DOC_OK)
    {
        tb_sort(paths, count, sizeof(paths[0]), tb_doc_compare_paths, NULL);
        for (size_t position = 0; position < count; position++)
        {
            tb_doc_read_source(index, directory, paths[position]);
        }
    }
    for (size_t position = 0; position < count; position++)
    {
        tb_str_free(NULL, paths[position]);
    }
    tb_array_destroy(files);
    return result;
}

/* ---------------------------------------------------------------------------
 * Lookup.
 * ------------------------------------------------------------------------- */

static char tb_doc_lower(char character)
{
    if (tb_doc_is_upper(character))
    {
        return (char)(character - 'A' + 'a');
    }
    return character;
}

static bool tb_doc_same_name(const char *left, const char *right, size_t length,
                             bool case_sensitive)
{
    for (size_t offset = 0; offset < length; offset++)
    {
        char first = left[offset];
        char second = right[offset];
        if (!case_sensitive)
        {
            first = tb_doc_lower(first);
            second = tb_doc_lower(second);
        }
        if (first != second)
        {
            return false;
        }
    }
    return true;
}

/* Whether text, all of it, is the query. */
static bool tb_doc_equal(const char *text, const char *query, size_t query_length,
                         bool case_sensitive)
{
    return tb_str_length(text) == query_length &&
           tb_doc_same_name(text, query, query_length, case_sensitive);
}

/* Whether a path ends with "::" and the query. */
static bool tb_doc_path_ends_with(const char *path, const char *query, size_t query_length,
                                  bool case_sensitive)
{
    size_t length = tb_str_length(path);
    if (length < query_length + 2)
    {
        return false;
    }
    size_t start = length - query_length;
    return path[start - 1] == ':' && path[start - 2] == ':' &&
           tb_doc_same_name(path + start, query, query_length, case_sensitive);
}

static bool tb_doc_is_type_or_constant(tb_doc_kind kind)
{
    return tb_doc_is_namespace(kind) || kind == TB_DOC_CONSTANT;
}

static bool tb_doc_is_instance_level(tb_doc_kind kind)
{
    return kind == TB_DOC_INSTANCE_METHOD || kind == TB_DOC_ATTRIBUTE || kind == TB_DOC_PROPERTY ||
           kind == TB_DOC_SIGNAL;
}

/* A query taken apart: a name or path, or an owner and a member of it. */
typedef struct tb_doc_query
{
    const char *owner;
    size_t owner_length;
    const char *member;
    size_t member_length;
    char separator; /* '.', '#', or 0 for a plain name or path */
} tb_doc_query;

static bool tb_doc_parse_query(const char *text, tb_doc_query *query)
{
    size_t length = tb_str_length(text);
    for (size_t offset = 0; offset < length; offset++)
    {
        if (tb_doc_is_space(text[offset]))
        {
            return false;
        }
    }
    size_t split = tb_str_rfind_char(text, 0, length, '#');
    if (split == TB_STR_NOT_FOUND)
    {
        split = tb_str_rfind_char(text, 0, length, '.');
    }
    if (split == TB_STR_NOT_FOUND)
    {
        query->owner = text;
        query->owner_length = length;
        query->separator = 0;
        bool ends_badly = length >= 1 && text[length - 1] == ':';
        return !ends_badly;
    }
    query->owner = text;
    query->owner_length = split;
    query->member = text + split + 1;
    query->member_length = length - split - 1;
    query->separator = text[split];
    return query->owner_length > 0 && query->member_length > 0 && text[split - 1] != ':';
}

/* What one tier of a lookup asks of an entry. */
typedef enum tb_doc_tier_kind
{
    TB_DOC_TIER_PATH,         /* a module, class or constant: its whole path */
    TB_DOC_TIER_PATH_END,     /* a module, class or constant: the end of its path */
    TB_DOC_TIER_MEMBER_NAME,  /* a member, by its name alone */
    TB_DOC_TIER_CLASS_METHOD, /* Owner.name: a class method */
    TB_DOC_TIER_MEMBER,       /* Owner.name: any other member */
    TB_DOC_TIER_INSTANCE,     /* Owner#name: an instance-level member */
} tb_doc_tier_kind;

typedef struct tb_doc_tier
{
    tb_doc_tier_kind kind;
    bool case_sensitive;
} tb_doc_tier;

static bool tb_doc_owner_matches(const tb_doc_entry *owner, const tb_doc_query *query,
                                 bool case_sensitive)
{
    if (owner == NULL || !tb_doc_is_namespace(owner->kind))
    {
        return false;
    }
    return tb_doc_equal(owner->path, query->owner, query->owner_length, case_sensitive) ||
           tb_doc_path_ends_with(owner->path, query->owner, query->owner_length, case_sensitive);
}

static bool tb_doc_tier_matches(const tb_doc_entry *entry, const tb_doc_query *query,
                                tb_doc_tier tier)
{
    bool sensitive = tier.case_sensitive;
    switch (tier.kind)
    {
    case TB_DOC_TIER_PATH:
        return tb_doc_is_type_or_constant(entry->kind) &&
               tb_doc_equal(entry->path, query->owner, query->owner_length, sensitive);
    case TB_DOC_TIER_PATH_END:
        return tb_doc_is_type_or_constant(entry->kind) &&
               tb_doc_path_ends_with(entry->path, query->owner, query->owner_length, sensitive);
    case TB_DOC_TIER_MEMBER_NAME:
        return !tb_doc_is_type_or_constant(entry->kind) &&
               tb_doc_equal(entry->name, query->owner, query->owner_length, sensitive);
    case TB_DOC_TIER_CLASS_METHOD:
        return entry->kind == TB_DOC_CLASS_METHOD &&
               tb_doc_equal(entry->name, query->member, query->member_length, sensitive) &&
               tb_doc_owner_matches(entry->parent, query, sensitive);
    case TB_DOC_TIER_MEMBER:
        return !tb_doc_is_namespace(entry->kind) && entry->kind != TB_DOC_CLASS_METHOD &&
               tb_doc_equal(entry->name, query->member, query->member_length, sensitive) &&
               tb_doc_owner_matches(entry->parent, query, sensitive);
    case TB_DOC_TIER_INSTANCE:
        return tb_doc_is_instance_level(entry->kind) &&
               tb_doc_equal(entry->name, query->member, query->member_length, sensitive) &&
               tb_doc_owner_matches(entry->parent, query, sensitive);
    default:
        return false;
    }
}

static const tb_doc_tier tb_doc_name_tiers[] = {
    {TB_DOC_TIER_PATH, true},  {TB_DOC_TIER_PATH_END, true},  {TB_DOC_TIER_MEMBER_NAME, true},
    {TB_DOC_TIER_PATH, false}, {TB_DOC_TIER_PATH_END, false}, {TB_DOC_TIER_MEMBER_NAME, false},
};
static const tb_doc_tier tb_doc_dot_tiers[] = {
    {TB_DOC_TIER_CLASS_METHOD, true},
    {TB_DOC_TIER_MEMBER, true},
    {TB_DOC_TIER_CLASS_METHOD, false},
    {TB_DOC_TIER_MEMBER, false},
};
static const tb_doc_tier tb_doc_hash_tiers[] = {
    {TB_DOC_TIER_INSTANCE, true},
    {TB_DOC_TIER_INSTANCE, false},
};

/* Counts the entries of the first tier that has any, writing up to capacity
 * of them. */
static size_t tb_doc_collect(const tb_doc_index *index, const tb_doc_query *query,
                             bool include_unexported, const tb_doc_entry **candidates,
                             size_t capacity)
{
    const tb_doc_tier *tiers = tb_doc_name_tiers;
    size_t tier_count = sizeof(tb_doc_name_tiers) / sizeof(tb_doc_name_tiers[0]);
    if (query->separator == '.')
    {
        tiers = tb_doc_dot_tiers;
        tier_count = sizeof(tb_doc_dot_tiers) / sizeof(tb_doc_dot_tiers[0]);
    }
    else if (query->separator == '#')
    {
        tiers = tb_doc_hash_tiers;
        tier_count = sizeof(tb_doc_hash_tiers) / sizeof(tb_doc_hash_tiers[0]);
    }
    size_t entries = tb_array_length(index->entries);
    for (size_t tier = 0; tier < tier_count; tier++)
    {
        size_t found = 0;
        for (size_t position = 0; position < entries; position++)
        {
            const tb_doc_entry *entry = *TB_ARRAY_AT(index->entries, tb_doc_entry *, position);
            if (!include_unexported && !entry->exported)
            {
                continue;
            }
            if (!tb_doc_tier_matches(entry, query, tiers[tier]))
            {
                continue;
            }
            if (found < capacity)
            {
                candidates[found] = entry;
            }
            found++;
        }
        if (found > 0)
        {
            return found;
        }
    }
    return 0;
}

tb_doc_lookup_result tb_doc_lookup(const tb_doc_index *index, const char *query,
                                   bool include_unexported, const tb_doc_entry **candidates,
                                   size_t capacity, size_t *count)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(query != NULL);
    TB_ASSERT(candidates != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    *count = 0;
    if (query[0] == '\0')
    {
        return TB_DOC_LOOKUP_PROJECT;
    }
    tb_doc_query parsed = {0};
    if (!tb_doc_parse_query(query, &parsed))
    {
        return TB_DOC_LOOKUP_INVALID;
    }
    size_t found = tb_doc_collect(index, &parsed, include_unexported, candidates, capacity);
    if (found == 1)
    {
        *count = 1;
        return TB_DOC_LOOKUP_FOUND;
    }
    if (found > 1)
    {
        *count = found;
        return TB_DOC_LOOKUP_AMBIGUOUS;
    }
    if (include_unexported)
    {
        return TB_DOC_LOOKUP_NOT_FOUND;
    }
    found = tb_doc_collect(index, &parsed, true, candidates, capacity);
    if (found == 0)
    {
        return TB_DOC_LOOKUP_NOT_FOUND;
    }
    *count = found;
    return TB_DOC_LOOKUP_UNEXPORTED;
}

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

const char *tb_doc_kind_name(tb_doc_kind kind)
{
    switch (kind)
    {
    case TB_DOC_MODULE:
        return "module";
    case TB_DOC_CLASS:
        return "class";
    case TB_DOC_INSTANCE_METHOD:
        return "instance method";
    case TB_DOC_CLASS_METHOD:
        return "class method";
    case TB_DOC_CONSTANT:
        return "constant";
    case TB_DOC_ATTRIBUTE:
        return "attribute";
    case TB_DOC_PROPERTY:
        return "property";
    case TB_DOC_SIGNAL:
        return "signal";
    default:
        return "unknown kind";
    }
}

const char *tb_doc_result_name(tb_doc_result result)
{
    switch (result)
    {
    case TB_DOC_OK:
        return "ok";
    case TB_DOC_INVALID:
        return "invalid argument";
    case TB_DOC_SYNTAX_ERROR:
        return "syntax error";
    case TB_DOC_NO_MEMORY:
        return "out of memory";
    case TB_DOC_TOO_LARGE:
        return "too large";
    case TB_DOC_NOT_FOUND:
        return "not found";
    case TB_DOC_OS_ERROR:
        return "operating system error";
    case TB_DOC_BAD_MANIFEST:
        return "bad manifest";
    default:
        return "unknown result";
    }
}
