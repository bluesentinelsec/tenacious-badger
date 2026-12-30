/* The documentation renderers (badger/doc.h): an index shown as go doc shows
 * Go, as text for a terminal wrapped to a width, and as JSON for a program.
 * They read the index and nothing else, so a GUI can show the same. */
#include "badger/doc.h"

#include "doc_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The width a rendering wraps at unless told otherwise, as go doc's. */
#define TB_DOC_DEFAULT_WIDTH 80
/* How far doc text is indented under its declaration, as go doc's. */
#define TB_DOC_INDENT 4
/* The narrowest a wrapped line is made, however narrow the width. */
#define TB_DOC_MIN_TEXT_WIDTH 20

typedef struct tb_doc_renderer
{
    const tb_doc_index *index;
    tb_array *out; /* char */
    size_t width;
    bool include_unexported;
    bool all;
} tb_doc_renderer;

static void tb_doc_write(tb_doc_renderer *renderer, const char *text, size_t length)
{
    tb_array_append(renderer->out, text, length);
}

static void tb_doc_write_text(tb_doc_renderer *renderer, const char *text)
{
    tb_doc_write(renderer, text, tb_str_length(text));
}

static void tb_doc_write_spaces(tb_doc_renderer *renderer, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        char space = ' ';
        tb_array_push(renderer->out, &space);
    }
}

static void tb_doc_newline(tb_doc_renderer *renderer)
{
    char newline = '\n';
    tb_array_push(renderer->out, &newline);
}

/* Ends what was written with one blank line, unless nothing was written. */
static void tb_doc_blank_line(tb_doc_renderer *renderer)
{
    size_t length = tb_array_length(renderer->out);
    if (length == 0)
    {
        return;
    }
    const char *text = TB_ARRAY_DATA(renderer->out, char);
    if (text[length - 1] != '\n')
    {
        tb_doc_newline(renderer);
        length++;
    }
    bool blank_already = length >= 2 && text[length - 2] == '\n';
    if (!blank_already)
    {
        tb_doc_newline(renderer);
    }
}

static char *tb_doc_take_text(tb_doc_renderer *renderer, size_t *length)
{
    size_t written = tb_array_length(renderer->out);
    const char *text = TB_ARRAY_DATA(renderer->out, char);
    /* One line break at the end, and no blank line. */
    while (written > 0 && text[written - 1] == '\n')
    {
        written--;
    }
    char *result = (char *)tb_malloc(written + 2);
    if (written > 0)
    {
        memcpy(result, text, written);
    }
    result[written] = '\n';
    result[written + 1] = '\0';
    *length = written + 1;
    tb_array_destroy(renderer->out);
    renderer->out = NULL;
    return result;
}

static void tb_doc_renderer_init(tb_doc_renderer *renderer, const tb_doc_index *index,
                                 const tb_doc_render_options *options)
{
    renderer->index = index;
    renderer->out = TB_ARRAY_CREATE(NULL, char);
    renderer->width = TB_DOC_DEFAULT_WIDTH;
    if (options != NULL)
    {
        if (options->width > 0)
        {
            renderer->width = options->width;
        }
        renderer->include_unexported = options->include_unexported;
        renderer->all = options->all;
    }
}

/* ---------------------------------------------------------------------------
 * Wrapping doc text.
 * ------------------------------------------------------------------------- */

static bool tb_doc_is_blank_char(char character)
{
    return character == ' ' || character == '\t';
}

/* Writes words, wrapped to the width, each line after the first indented
 * by `indent`; the first starts where the caller left it, at `column`. */
static void tb_doc_wrap(tb_doc_renderer *renderer, const char *text, size_t length, size_t indent,
                        size_t column)
{
    size_t limit = renderer->width;
    if (limit < indent + TB_DOC_MIN_TEXT_WIDTH)
    {
        limit = indent + TB_DOC_MIN_TEXT_WIDTH;
    }
    bool line_empty = true;
    size_t offset = 0;
    while (offset < length)
    {
        while (offset < length && tb_doc_is_blank_char(text[offset]))
        {
            offset++;
        }
        size_t end = offset;
        while (end < length && !tb_doc_is_blank_char(text[end]))
        {
            end++;
        }
        if (end == offset)
        {
            break;
        }
        size_t cells = tb_cells_of_text(text + offset, end - offset);
        if (!line_empty && column + 1 + cells > limit)
        {
            tb_doc_newline(renderer);
            tb_doc_write_spaces(renderer, indent);
            column = indent;
            line_empty = true;
        }
        if (!line_empty)
        {
            tb_doc_write(renderer, " ", 1);
            column++;
        }
        tb_doc_write(renderer, text + offset, end - offset);
        column += cells;
        line_empty = false;
        offset = end;
    }
    tb_doc_newline(renderer);
}

/* The marker that starts an item of a list, "- ", "* " or "1. ", and its
 * width; 0 when the line starts none. */
static size_t tb_doc_list_marker(const char *line, size_t length)
{
    if (length >= 2 && (line[0] == '-' || line[0] == '*') && line[1] == ' ')
    {
        return 2;
    }
    size_t digits = 0;
    while (digits < length && line[digits] >= '0' && line[digits] <= '9')
    {
        digits++;
    }
    if (digits > 0 && digits + 1 < length && line[digits] == '.' && line[digits + 1] == ' ')
    {
        return digits + 2;
    }
    return 0;
}

/* One line of a doc. */
typedef struct tb_doc_line
{
    const char *text;
    size_t length;
} tb_doc_line;

static bool tb_doc_line_is_blank(tb_doc_line line)
{
    return line.length == 0;
}

static bool tb_doc_line_is_code(tb_doc_line line)
{
    return line.length > 0 && tb_doc_is_blank_char(line.text[0]);
}

/* Writes a doc, indented: its paragraphs and list items wrapped to the
 * width, its code lines, which begin with a space, as they are. */
static void tb_doc_write_doc(tb_doc_renderer *renderer, const char *doc, size_t indent)
{
    tb_array *lines = TB_ARRAY_CREATE(NULL, tb_doc_line);
    size_t length = tb_str_length(doc);
    size_t offset = 0;
    while (offset <= length && length > 0)
    {
        size_t end = tb_str_find_char(doc, offset, length, '\n');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        tb_doc_line line = {doc + offset, end - offset};
        tb_array_push(lines, &line);
        offset = end + 1;
    }
    size_t count = tb_array_length(lines);
    const tb_doc_line *list = TB_ARRAY_DATA(lines, tb_doc_line);
    tb_array *paragraph = TB_ARRAY_CREATE(NULL, char);
    size_t at = 0;
    while (at < count)
    {
        tb_doc_line line = list[at];
        if (tb_doc_line_is_blank(line))
        {
            tb_doc_blank_line(renderer);
            at++;
            continue;
        }
        if (tb_doc_line_is_code(line))
        {
            tb_doc_write_spaces(renderer, indent);
            tb_doc_write(renderer, line.text, line.length);
            tb_doc_newline(renderer);
            at++;
            continue;
        }
        /* A paragraph, or a list item: the lines up to a blank line, a code
         * line or the next item. */
        size_t marker = tb_doc_list_marker(line.text, line.length);
        tb_array_clear(paragraph);
        tb_array_append(paragraph, line.text + marker, line.length - marker);
        at++;
        while (at < count && !tb_doc_line_is_blank(list[at]) && !tb_doc_line_is_code(list[at]) &&
               tb_doc_list_marker(list[at].text, list[at].length) == 0)
        {
            tb_array_append(paragraph, " ", 1);
            tb_array_append(paragraph, list[at].text, list[at].length);
            at++;
        }
        tb_doc_write_spaces(renderer, indent);
        tb_doc_write(renderer, line.text, marker);
        tb_doc_wrap(renderer, TB_ARRAY_DATA(paragraph, char), tb_array_length(paragraph),
                    indent + marker, indent + marker);
    }
    tb_array_destroy(paragraph);
    tb_array_destroy(lines);
}

/* ---------------------------------------------------------------------------
 * What is shown.
 * ------------------------------------------------------------------------- */

/* Whether an entry is shown: when it is exported, or when everything is; a
 * public member of what is not exported is shown with it, when that is
 * what is rendered. */
static bool tb_doc_shown(const tb_doc_renderer *renderer, const tb_doc_entry *entry,
                         bool with_parent)
{
    if (renderer->include_unexported || entry->exported)
    {
        return true;
    }
    if (!with_parent)
    {
        return false;
    }
    bool parent_hidden = entry->parent != NULL && !entry->parent->exported;
    return parent_hidden && entry->access == TB_DOC_PUBLIC &&
           (!entry->internal || entry->parent->internal);
}

static bool tb_doc_is_type(tb_doc_kind kind)
{
    return kind == TB_DOC_MODULE || kind == TB_DOC_CLASS;
}

/* Writes a declaration and, under it, its summary, or its whole doc when
 * everything is shown. */
static void tb_doc_write_item(tb_doc_renderer *renderer, const tb_doc_entry *entry)
{
    tb_doc_write_text(renderer, entry->declaration);
    tb_doc_newline(renderer);
    if (renderer->all)
    {
        tb_doc_write_doc(renderer, entry->doc, TB_DOC_INDENT);
        return;
    }
    if (entry->summary[0] != '\0')
    {
        tb_doc_write_spaces(renderer, TB_DOC_INDENT);
        tb_doc_wrap(renderer, entry->summary, tb_str_length(entry->summary), TB_DOC_INDENT,
                    TB_DOC_INDENT);
    }
}

/* The groups members are shown in, in order. */
typedef enum tb_doc_group
{
    TB_DOC_GROUP_CONSTANTS,
    TB_DOC_GROUP_CLASS_METHODS,
    TB_DOC_GROUP_INSTANCE_METHODS,
    TB_DOC_GROUP_ATTRIBUTES,
    TB_DOC_GROUP_PROPERTIES,
    TB_DOC_GROUP_SIGNALS,
    TB_DOC_GROUP_TYPES,
    TB_DOC_GROUP_COUNT,
} tb_doc_group;

static tb_doc_group tb_doc_group_of(tb_doc_kind kind)
{
    switch (kind)
    {
    case TB_DOC_CONSTANT:
        return TB_DOC_GROUP_CONSTANTS;
    case TB_DOC_CLASS_METHOD:
        return TB_DOC_GROUP_CLASS_METHODS;
    case TB_DOC_INSTANCE_METHOD:
        return TB_DOC_GROUP_INSTANCE_METHODS;
    case TB_DOC_ATTRIBUTE:
        return TB_DOC_GROUP_ATTRIBUTES;
    case TB_DOC_PROPERTY:
        return TB_DOC_GROUP_PROPERTIES;
    case TB_DOC_SIGNAL:
        return TB_DOC_GROUP_SIGNALS;
    case TB_DOC_MODULE:
    case TB_DOC_CLASS:
        return TB_DOC_GROUP_TYPES;
    }
    return TB_DOC_GROUP_TYPES;
}

static int tb_doc_compare_entry_paths(const void *left, const void *right, void *context)
{
    (void)context;
    const tb_doc_entry *const *first = (const tb_doc_entry *const *)left;
    const tb_doc_entry *const *second = (const tb_doc_entry *const *)right;
    return tb_str_compare((*first)->path, (*second)->path);
}

/* Writes the members of a group, of parent or, for the project, of the top
 * level and the namespace; returns how many were hidden. */
static size_t tb_doc_write_group(tb_doc_renderer *renderer, const tb_doc_entry *parent,
                                 const tb_doc_entry *namespace_entry, bool project,
                                 tb_doc_group group)
{
    size_t count = tb_doc_index_count(renderer->index);
    size_t hidden = 0;
    tb_array *members = TB_ARRAY_CREATE(NULL, const tb_doc_entry *);
    for (size_t position = 0; position < count; position++)
    {
        const tb_doc_entry *entry = tb_doc_index_at(renderer->index, position);
        if (tb_doc_group_of(entry->kind) != group)
        {
            continue;
        }
        bool belongs = false;
        if (project && group == TB_DOC_GROUP_TYPES)
        {
            /* The project shows every module and class, at every depth. */
            belongs = entry != namespace_entry;
        }
        else if (project)
        {
            belongs = entry->parent == NULL ||
                      (namespace_entry != NULL && entry->parent == namespace_entry);
        }
        else
        {
            belongs = entry->parent == parent;
        }
        if (!belongs)
        {
            continue;
        }
        if (!tb_doc_shown(renderer, entry, !project))
        {
            hidden++;
            continue;
        }
        tb_array_push(members, &entry);
    }
    size_t shown = tb_array_length(members);
    const tb_doc_entry **list = TB_ARRAY_DATA(members, const tb_doc_entry *);
    if (group == TB_DOC_GROUP_TYPES && shown > 1)
    {
        tb_sort(list, shown, sizeof(list[0]), tb_doc_compare_entry_paths, NULL);
    }
    if (shown > 0)
    {
        tb_doc_blank_line(renderer);
    }
    for (size_t index = 0; index < shown; index++)
    {
        tb_doc_write_item(renderer, list[index]);
    }
    tb_array_destroy(members);
    return hidden;
}

static void tb_doc_write_hidden(tb_doc_renderer *renderer, size_t hidden)
{
    if (hidden == 0)
    {
        return;
    }
    tb_doc_blank_line(renderer);
    char *line = NULL;
    if (hidden == 1)
    {
        line = tb_str_dup(NULL, "# 1 private or internal member is not shown.");
    }
    else
    {
        line = tb_fmt_string(NULL, "# %zu private or internal members are not shown.", hidden);
    }
    tb_doc_write_text(renderer, line);
    tb_str_free(NULL, line);
    tb_doc_newline(renderer);
}

static void tb_doc_write_members(tb_doc_renderer *renderer, const tb_doc_entry *parent,
                                 const tb_doc_entry *namespace_entry, bool project)
{
    size_t hidden = 0;
    for (int group = 0; group < (int)TB_DOC_GROUP_COUNT; group++)
    {
        hidden +=
            tb_doc_write_group(renderer, parent, namespace_entry, project, (tb_doc_group)group);
    }
    tb_doc_write_hidden(renderer, hidden);
}

/* ---------------------------------------------------------------------------
 * The renderings.
 * ------------------------------------------------------------------------- */

static const tb_doc_entry *tb_doc_namespace_entry(const tb_doc_index *index)
{
    const tb_doc_project *project = tb_doc_index_project(index);
    if (project->namespace_name[0] == '\0')
    {
        return NULL;
    }
    size_t count = tb_doc_index_count(index);
    for (size_t position = 0; position < count; position++)
    {
        const tb_doc_entry *entry = tb_doc_index_at(index, position);
        if (tb_doc_is_type(entry->kind) && entry->parent == NULL &&
            tb_str_equal(entry->name, project->namespace_name))
        {
            return entry;
        }
    }
    return NULL;
}

char *tb_doc_render_project(const tb_doc_index *index, const tb_doc_render_options *options,
                            size_t *length)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(length != NULL);
    tb_doc_renderer renderer = {0};
    tb_doc_renderer_init(&renderer, index, options);
    const tb_doc_project *project = tb_doc_index_project(index);
    const tb_doc_entry *namespace_entry = tb_doc_namespace_entry(index);
    if (project->namespace_name[0] != '\0')
    {
        tb_doc_write_text(&renderer, "module ");
        tb_doc_write_text(&renderer, project->namespace_name);
        if (project->module[0] != '\0')
        {
            tb_doc_write_text(&renderer, " # ");
            tb_doc_write_text(&renderer, project->module);
        }
        tb_doc_newline(&renderer);
    }
    else if (project->name[0] != '\0')
    {
        tb_doc_write_text(&renderer, "# ");
        tb_doc_write_text(&renderer, project->name);
        tb_doc_newline(&renderer);
    }
    if (project->description[0] != '\0')
    {
        tb_doc_blank_line(&renderer);
        tb_doc_wrap(&renderer, project->description, tb_str_length(project->description), 0, 0);
    }
    if (namespace_entry != NULL && namespace_entry->doc[0] != '\0')
    {
        tb_doc_blank_line(&renderer);
        tb_doc_write_doc(&renderer, namespace_entry->doc, 0);
    }
    tb_doc_write_members(&renderer, NULL, namespace_entry, true);
    return tb_doc_take_text(&renderer, length);
}

char *tb_doc_render_entry(const tb_doc_index *index, const tb_doc_entry *entry,
                          const tb_doc_render_options *options, size_t *length)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(entry != NULL);
    TB_ASSERT(length != NULL);
    tb_doc_renderer renderer = {0};
    tb_doc_renderer_init(&renderer, index, options);
    if (!tb_doc_is_type(entry->kind) && entry->parent != NULL)
    {
        tb_doc_write_text(&renderer, entry->parent->declaration);
        tb_doc_newline(&renderer);
        tb_doc_blank_line(&renderer);
    }
    tb_doc_write_text(&renderer, entry->declaration);
    tb_doc_newline(&renderer);
    tb_doc_write_doc(&renderer, entry->doc, TB_DOC_INDENT);
    if (tb_doc_is_type(entry->kind))
    {
        tb_doc_write_members(&renderer, entry, NULL, false);
    }
    return tb_doc_take_text(&renderer, length);
}

/* ---------------------------------------------------------------------------
 * Source.
 * ------------------------------------------------------------------------- */

/* Where each line of a text begins, then where its last line ends. */
static tb_array *tb_doc_lines_of(const char *text, size_t length)
{
    tb_array *starts = TB_ARRAY_CREATE(NULL, size_t);
    size_t first = 0;
    tb_array_push(starts, &first);
    for (size_t offset = 0; offset < length; offset++)
    {
        if (text[offset] == '\n')
        {
            size_t next = offset + 1;
            tb_array_push(starts, &next);
        }
    }
    /* A last line without a line break ends at the end of the text. */
    if (length > 0 && text[length - 1] != '\n')
    {
        tb_array_push(starts, &length);
    }
    return starts;
}

/* Whether a line, from 1, holds only a comment. */
static bool tb_doc_is_comment_line(const char *text, const size_t *starts, size_t line)
{
    size_t offset = starts[line - 1];
    while (tb_doc_is_blank_char(text[offset]))
    {
        offset++;
    }
    return text[offset] == '#';
}

char *tb_doc_render_source(const tb_doc_index *index, const tb_doc_entry *entry, size_t *length)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(entry != NULL);
    TB_ASSERT(length != NULL);
    tb_doc_renderer renderer = {0};
    tb_doc_renderer_init(&renderer, index, NULL);
    size_t source_length = 0;
    const char *source = tb_doc_index_source(index, entry->file, &source_length);
    if (source == NULL)
    {
        tb_doc_write_text(&renderer, entry->declaration);
        return tb_doc_take_text(&renderer, length);
    }
    tb_array *lines = tb_doc_lines_of(source, source_length);
    const size_t *starts = TB_ARRAY_DATA(lines, size_t);
    size_t line_count = tb_array_length(lines) - 1;
    size_t first = entry->line;
    size_t last = entry->end_line < line_count ? entry->end_line : line_count;
    while (first > 1 && tb_doc_is_comment_line(source, starts, first - 1))
    {
        first--;
    }
    if (first <= last)
    {
        tb_doc_write(&renderer, source + starts[first - 1], starts[last] - starts[first - 1]);
    }
    tb_array_destroy(lines);
    return tb_doc_take_text(&renderer, length);
}

/* ---------------------------------------------------------------------------
 * JSON.
 * ------------------------------------------------------------------------- */

typedef struct tb_doc_json
{
    tb_json_writer *writer;
    tb_json_result result;
} tb_doc_json;

static void tb_doc_json_take(tb_doc_json *json, tb_json_result result)
{
    if (json->result == TB_JSON_OK)
    {
        json->result = result;
    }
}

/* Text that is not UTF-8, as a source file may hold, is written with U+FFFD
 * in place of each byte that begins no character, so that the JSON is
 * always whole: JSON holds only UTF-8. */
static void tb_doc_json_string(tb_doc_json *json, const char *key, const char *value)
{
    static const char replacement[] = "\xef\xbf\xbd";
    const size_t length = tb_str_length(value);
    size_t offset = 0;

    tb_doc_json_take(json, tb_json_write_key(json->writer, key, tb_str_length(key)));
    if (tb_utf8_validate(value, length, &offset))
    {
        tb_doc_json_take(json, tb_json_write_string(json->writer, value, length));
        return;
    }
    tb_array *const repaired = tb_array_create(NULL, 1, 1);
    tb_array_reserve(repaired, length * (sizeof(replacement) - 1));
    offset = 0;
    while (offset < length)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        if (tb_utf8_decode(value, length, offset, &scalar, &next))
        {
            tb_array_append(repaired, value + offset, next - offset);
            offset = next;
        }
        else
        {
            tb_array_append(repaired, replacement, sizeof(replacement) - 1);
            offset++;
        }
    }
    tb_doc_json_take(json, tb_json_write_string(json->writer, (const char *)tb_array_data(repaired),
                                                tb_array_length(repaired)));
    tb_array_destroy(repaired);
}

static const char *tb_doc_access_name(tb_doc_access access)
{
    switch (access)
    {
    case TB_DOC_PUBLIC:
        return "public";
    case TB_DOC_PROTECTED:
        return "protected";
    case TB_DOC_PRIVATE:
        return "private";
    }
    return "public";
}

static void tb_doc_json_entry(tb_doc_json *json, const tb_doc_entry *entry)
{
    tb_json_writer *writer = json->writer;
    tb_doc_json_take(json, tb_json_write_begin_object(writer));
    tb_doc_json_string(json, "kind", tb_doc_kind_name(entry->kind));
    tb_doc_json_string(json, "name", entry->name);
    tb_doc_json_string(json, "path", entry->path);
    tb_doc_json_string(json, "parent", entry->parent == NULL ? "" : entry->parent->path);
    tb_doc_json_string(json, "declaration", entry->declaration);
    tb_doc_json_string(json, "parameters", entry->parameters);
    tb_doc_json_string(json, "superclass", entry->superclass);
    tb_doc_json_string(json, "type", entry->type);
    tb_doc_json_string(json, "doc", entry->doc);
    tb_doc_json_string(json, "summary", entry->summary);
    tb_doc_json_string(json, "file", entry->file);
    tb_doc_json_take(json, tb_json_write_key(writer, "line", 4));
    tb_doc_json_take(json, tb_json_write_uint64(writer, entry->line));
    tb_doc_json_take(json, tb_json_write_key(writer, "end_line", 8));
    tb_doc_json_take(json, tb_json_write_uint64(writer, entry->end_line));
    tb_doc_json_string(json, "access", tb_doc_access_name(entry->access));
    tb_doc_json_take(json, tb_json_write_key(writer, "internal", 8));
    tb_doc_json_take(json, tb_json_write_bool(writer, entry->internal));
    tb_doc_json_take(json, tb_json_write_key(writer, "exported", 8));
    tb_doc_json_take(json, tb_json_write_bool(writer, entry->exported));
    tb_doc_json_take(json, tb_json_write_end_object(writer));
}

char *tb_doc_render_json(const tb_doc_index *index, bool include_unexported, size_t *length)
{
    TB_ASSERT(index != NULL);
    TB_ASSERT(length != NULL);
    tb_stream stream = {0};
    tb_stream_open_buffer(NULL, &stream);
    tb_doc_json json = {0};
    json.writer = tb_json_writer_create(&stream, TB_JSON_INDENTED, NULL);
    tb_json_writer *writer = json.writer;
    const tb_doc_project *project = tb_doc_index_project(index);

    tb_doc_json_take(&json, tb_json_write_begin_object(writer));
    tb_doc_json_take(&json, tb_json_write_key(writer, "project", 7));
    tb_doc_json_take(&json, tb_json_write_begin_object(writer));
    tb_doc_json_string(&json, "name", project->name);
    tb_doc_json_string(&json, "namespace", project->namespace_name);
    tb_doc_json_string(&json, "module", project->module);
    tb_doc_json_string(&json, "description", project->description);
    tb_doc_json_string(&json, "version", project->version);
    tb_doc_json_take(&json, tb_json_write_end_object(writer));

    tb_doc_json_take(&json, tb_json_write_key(writer, "entries", 7));
    tb_doc_json_take(&json, tb_json_write_begin_array(writer));
    size_t count = tb_doc_index_count(index);
    for (size_t position = 0; position < count; position++)
    {
        const tb_doc_entry *entry = tb_doc_index_at(index, position);
        if (include_unexported || entry->exported)
        {
            tb_doc_json_entry(&json, entry);
        }
    }
    tb_doc_json_take(&json, tb_json_write_end_array(writer));

    tb_doc_json_take(&json, tb_json_write_key(writer, "problems", 8));
    tb_doc_json_take(&json, tb_json_write_begin_array(writer));
    size_t problems = tb_doc_index_problem_count(index);
    for (size_t position = 0; position < problems; position++)
    {
        const tb_doc_problem *problem = tb_doc_index_problem_at(index, position);
        tb_doc_json_take(&json, tb_json_write_begin_object(writer));
        tb_doc_json_string(&json, "file", problem->file);
        tb_doc_json_take(&json, tb_json_write_key(writer, "line", 4));
        tb_doc_json_take(&json, tb_json_write_uint64(writer, problem->line));
        tb_doc_json_string(&json, "message", problem->message);
        tb_doc_json_take(&json, tb_json_write_end_object(writer));
    }
    tb_doc_json_take(&json, tb_json_write_end_array(writer));
    tb_doc_json_take(&json, tb_json_write_end_object(writer));
    tb_doc_json_take(&json, tb_json_writer_finish(writer));
    tb_json_writer_destroy(writer);

    /* Every string is UTF-8 by now, and memory running out ends the
     * process: the writer has nothing left to refuse. */
    if (json.result != TB_JSON_OK)
    {
        tb_fatal("doc: the index could not be written as JSON: %s",
                 tb_json_result_name(json.result));
    }
    size_t written = 0;
    const unsigned char *bytes = tb_stream_buffer_bytes(&stream, &written);
    char *const text = (char *)tb_malloc(written + 1);
    if (written > 0)
    {
        memcpy(text, bytes, written);
    }
    text[written] = '\0';
    *length = written;
    (void)tb_stream_close(&stream);
    return text;
}
