/* Workspaces: a dock's arrangement written as JSON and read back
 * (tb_dock_save(), tb_dock_load()), the arrangement a dock goes back to
 * (tb_dock_reset()), and a workspace kept in a file between runs
 * (tb_dock_keep()). A workspace holds no widget: it names the panels a
 * program made, by their ids, and says where each goes.
 *
 * A file is checked whole before anything is changed, so one that is
 * refused leaves the arrangement as it was. */
#include "gui_dock.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* Arrays and objects a workspace nests at most: a split in a split, deeper
 * than any window is split by hand. */
#define TB_DOCK_FILE_DEPTH ((size_t)64)
/* Panels a workspace names at most, and the units a rectangle reaches. */
#define TB_DOCK_FILE_PANELS ((size_t)4096)
#define TB_DOCK_FILE_UNITS 1.0e6
/* Bytes of a workspace's file read at most. */
#define TB_DOCK_FILE_BYTES ((size_t)4 << 20)
/* The directory workspaces are kept in, under a program's own. */
#define TB_DOCK_WORKSPACES "workspaces"
#define TB_DOCK_EXTENSION ".json"

static bool tb_dock_text_is(const char *text, size_t length, const char *literal)
{
    return tb_text_equal(tb_text_make(text, length), tb_text_from_cstr(literal));
}

/* ---------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

static tb_json_result tb_dock_write_key(tb_json_writer *writer, const char *key)
{
    return tb_json_write_key(writer, key, tb_str_length(key));
}

static tb_json_result tb_dock_write_text(tb_json_writer *writer, const char *text)
{
    return tb_json_write_string(writer, text, tb_str_length(text));
}

/* A number in the fewest digits that read back as it. */
static tb_json_result tb_dock_write_number(tb_json_writer *writer, float value)
{
    char text[TB_GUI_FLOAT_TEXT] = {0};
    const size_t length = tb_gui_float_text(value, text, sizeof(text));

    return tb_json_write_number_text(writer, text, length);
}

/* A group's tabs and the one chosen, as members of the object being
 * written. */
static bool tb_dock_write_tabs(tb_json_writer *writer, const tb_gui_dock *dock,
                               const tb_dock_group *group)
{
    bool written = tb_dock_write_key(writer, "tabs") == TB_JSON_OK &&
                   tb_json_write_begin_array(writer) == TB_JSON_OK;

    for (size_t tab = 0; tab < group->count && written; tab++)
    {
        written = tb_dock_write_text(writer, dock->panels[group->tabs[tab]].id) == TB_JSON_OK;
    }
    written = written && tb_json_write_end_array(writer) == TB_JSON_OK;
    if (group->count > 0)
    {
        written =
            written && tb_dock_write_key(writer, "selected") == TB_JSON_OK &&
            tb_dock_write_text(writer, dock->panels[group->tabs[group->selected]].id) == TB_JSON_OK;
    }
    return written;
}

static bool tb_dock_write_node(tb_json_writer *writer, const tb_gui_dock *dock, uint32_t index)
{
    const tb_dock_node *const node = &dock->nodes[index];
    bool written = tb_json_write_begin_object(writer) == TB_JSON_OK;

    if (node->leaf)
    {
        written = written && tb_dock_write_tabs(writer, dock, &dock->groups[node->group]);
    }
    else
    {
        written = written && tb_dock_write_key(writer, "split") == TB_JSON_OK &&
                  tb_dock_write_text(writer, node->down ? "down" : "across") == TB_JSON_OK &&
                  tb_dock_write_key(writer, "ratio") == TB_JSON_OK &&
                  tb_dock_write_number(writer, node->ratio) == TB_JSON_OK &&
                  tb_dock_write_key(writer, "first") == TB_JSON_OK &&
                  tb_dock_write_node(writer, dock, node->first) &&
                  tb_dock_write_key(writer, "second") == TB_JSON_OK &&
                  tb_dock_write_node(writer, dock, node->second);
    }
    return written && tb_json_write_end_object(writer) == TB_JSON_OK;
}

static bool tb_dock_write_floating(tb_json_writer *writer, const tb_gui_dock *dock)
{
    bool written = tb_dock_write_key(writer, "floating") == TB_JSON_OK &&
                   tb_json_write_begin_array(writer) == TB_JSON_OK;

    for (size_t index = 0; index < dock->float_count && written; index++)
    {
        const tb_dock_group *const group = &dock->groups[dock->floats[index]];
        const float rect[] = {group->float_rect.x, group->float_rect.y, group->float_rect.width,
                              group->float_rect.height};
        written = tb_json_write_begin_object(writer) == TB_JSON_OK &&
                  tb_dock_write_key(writer, "rect") == TB_JSON_OK &&
                  tb_json_write_begin_array(writer) == TB_JSON_OK;
        for (size_t side = 0; side < 4 && written; side++)
        {
            written = tb_dock_write_number(writer, rect[side]) == TB_JSON_OK;
        }
        written = written && tb_json_write_end_array(writer) == TB_JSON_OK &&
                  tb_dock_write_tabs(writer, dock, group) &&
                  tb_json_write_end_object(writer) == TB_JSON_OK;
    }
    return written && tb_json_write_end_array(writer) == TB_JSON_OK;
}

static bool tb_dock_write_closed(tb_json_writer *writer, const tb_gui_dock *dock)
{
    bool written = tb_dock_write_key(writer, "closed") == TB_JSON_OK &&
                   tb_json_write_begin_array(writer) == TB_JSON_OK;

    for (size_t index = 0; index < dock->panel_count && written; index++)
    {
        const tb_dock_panel *const panel = &dock->panels[index];
        if (panel->used && panel->group == TB_DOCK_NONE)
        {
            written = tb_dock_write_text(writer, panel->id) == TB_JSON_OK;
        }
    }
    return written && tb_json_write_end_array(writer) == TB_JSON_OK;
}

/* Write a dock's arrangement, from its data alone: a dock being destroyed
 * writes its workspace a last time. */
static bool tb_dock_write(const tb_gui_dock *dock, tb_stream *sink)
{
    tb_json_writer *const writer =
        tb_json_writer_create(sink, TB_JSON_INDENTED, &dock->blocks->allocator);
    bool written = tb_json_write_begin_object(writer) == TB_JSON_OK &&
                   tb_dock_write_key(writer, "format") == TB_JSON_OK &&
                   tb_dock_write_text(writer, TB_DOCK_FILE_FORMAT) == TB_JSON_OK &&
                   tb_dock_write_key(writer, "version") == TB_JSON_OK &&
                   tb_json_write_int64(writer, TB_DOCK_FILE_VERSION) == TB_JSON_OK &&
                   tb_dock_write_key(writer, "root") == TB_JSON_OK;

    if (written && dock->root != TB_DOCK_NONE)
    {
        written = tb_dock_write_node(writer, dock, dock->root);
    }
    else if (written)
    {
        written = tb_json_write_null(writer) == TB_JSON_OK;
    }
    written = written && tb_dock_write_floating(writer, dock) &&
              tb_dock_write_closed(writer, dock) &&
              tb_json_write_end_object(writer) == TB_JSON_OK &&
              tb_json_writer_finish(writer) == TB_JSON_OK;
    tb_json_writer_destroy(writer);
    return written;
}

tb_gui_file_result tb_dock_save(tb_widget dock, tb_stream *sink, tb_gui_file_error *error)
{
    tb_gui_file_error ignored = TB_ZERO;
    tb_gui_file_error *const found = error != NULL ? error : &ignored;
    tb_gui_dock *data = tb_gui_dock_of(dock);

    TB_ASSERT(sink != NULL);
    *found = TB_LITERAL(tb_gui_file_error){.reason = ""};
    if (data == NULL)
    {
        *found =
            TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_INVALID, .reason = "not a dock"};
        tb_gui_error_message(found, NULL, NULL);
        return TB_GUI_FILE_INVALID;
    }
    tb_gui_dock_prune(dock, data);
    data = tb_gui_dock_of(dock);
    if (!tb_dock_write(data, sink))
    {
        *found = TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_OUTPUT_FAILED,
                                               .reason = "the stream refused the workspace"};
        tb_gui_error_message(found, NULL, NULL);
        return TB_GUI_FILE_OUTPUT_FAILED;
    }
    return TB_GUI_FILE_OK;
}

/* ---------------------------------------------------------------------------
 * Reading: the file checked.
 * ------------------------------------------------------------------------- */

typedef struct tb_dock_reader
{
    const char *text;
    size_t length;
    const char *file_name;
    tb_gui_file_error *error;
    char path[TB_GUI_FILE_ERROR_CAPACITY]; /* of the value being read */
    size_t path_length;
    const tb_blocks *blocks; /* the dock's GUI's: where `ids` come from */
    tb_text *ids;            /* every panel named so far: each may be named once */
    size_t id_count;
    size_t id_capacity;
} tb_dock_reader;

/* Refuse the file at a value: where, and why. */
static bool tb_dock_refuse(tb_dock_reader *reader, const tb_json_value *value, const char *reason,
                           const char *detail)
{
    tb_gui_file_error *const error = reader->error;

    *error = TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_INVALID, .reason = reason};
    memcpy(error->path, reader->path, sizeof(error->path));
    tb_gui_locate(reader->text, reader->length, tb_json_offset_of(value), &error->line,
                  &error->column);
    tb_gui_error_message(error, reader->file_name, detail);
    return false;
}

/* Name a member, or an element, in the path while it is read. */
static size_t tb_dock_enter(tb_dock_reader *reader, const char *key)
{
    const size_t before = reader->path_length;

    tb_gui_append(reader->path, sizeof(reader->path), &reader->path_length, ".");
    tb_gui_append(reader->path, sizeof(reader->path), &reader->path_length, key);
    return before;
}

static size_t tb_dock_enter_at(tb_dock_reader *reader, size_t index)
{
    const size_t before = reader->path_length;
    char place[32] = {0};

    (void)tb_fmt_buffer(place, sizeof(place), "[%zu]", index);
    tb_gui_append(reader->path, sizeof(reader->path), &reader->path_length, place);
    return before;
}

static void tb_dock_leave(tb_dock_reader *reader, size_t before)
{
    reader->path_length = before;
    reader->path[before] = '\0';
}

/* Every key of an object is one of those it may have. */
static bool tb_dock_check_keys(tb_dock_reader *reader, const tb_json_value *object,
                               const char *const *keys, size_t key_count)
{
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        bool known = false;
        const tb_json_value *const member = tb_json_member_at(object, index, &key, &length);

        for (size_t at = 0; at < key_count && !known; at++)
        {
            known = tb_dock_text_is(key, length, keys[at]);
        }
        if (!known)
        {
            return tb_dock_refuse(reader, member, "unknown key", key);
        }
    }
    return true;
}

static const tb_json_value *tb_dock_member(const tb_json_value *object, const char *key)
{
    return tb_json_find(object, key, tb_str_length(key));
}

/* A panel's id: text of one line, not empty, named once in the file. */
static bool tb_dock_check_id(tb_dock_reader *reader, const tb_json_value *value, bool once)
{
    size_t length = 0;
    const char *const text =
        tb_json_type_of(value) == TB_JSON_STRING ? tb_json_as_text(value, &length) : NULL;

    if (text == NULL || length == 0 || tb_str_length(text) != length)
    {
        return tb_dock_refuse(reader, value, "a panel's id is text that is not empty", NULL);
    }
    if (!once)
    {
        return true;
    }
    for (size_t index = 0; index < reader->id_count; index++)
    {
        if (tb_text_equal(reader->ids[index], tb_text_make(text, length)))
        {
            return tb_dock_refuse(reader, value, "a panel is named twice", text);
        }
    }
    if (reader->id_count == TB_DOCK_FILE_PANELS)
    {
        return tb_dock_refuse(reader, value, "more panels than a workspace holds", NULL);
    }
    if (reader->id_count == reader->id_capacity)
    {
        reader->id_capacity = reader->id_capacity == 0 ? 16u : reader->id_capacity * 2;
        reader->ids = (tb_text *)tb_blocks_realloc_array(reader->blocks, reader->ids,
                                                         reader->id_capacity, sizeof(*reader->ids));
    }
    reader->ids[reader->id_count] = tb_text_make(text, length);
    reader->id_count++;
    return true;
}

/* A list of ids. */
static bool tb_dock_check_ids(tb_dock_reader *reader, const tb_json_value *value)
{
    bool fine = true;

    if (tb_json_type_of(value) != TB_JSON_ARRAY)
    {
        return tb_dock_refuse(reader, value, "a list of panels' ids", NULL);
    }
    for (size_t index = 0; index < tb_json_count(value) && fine; index++)
    {
        const size_t before = tb_dock_enter_at(reader, index);
        fine = tb_dock_check_id(reader, tb_json_at(value, index), true);
        tb_dock_leave(reader, before);
    }
    return fine;
}

/* A group's members: its tabs, and optionally the one chosen. */
static bool tb_dock_check_tabs(tb_dock_reader *reader, const tb_json_value *object)
{
    const tb_json_value *const tabs = tb_dock_member(object, "tabs");
    const tb_json_value *const selected = tb_dock_member(object, "selected");
    bool fine = true;

    if (tabs == NULL)
    {
        return tb_dock_refuse(reader, object, "a group has no tabs", NULL);
    }
    size_t before = tb_dock_enter(reader, "tabs");
    fine = tb_dock_check_ids(reader, tabs);
    tb_dock_leave(reader, before);
    if (fine && selected != NULL)
    {
        before = tb_dock_enter(reader, "selected");
        fine = tb_dock_check_id(reader, selected, false);
        tb_dock_leave(reader, before);
    }
    return fine;
}

static bool tb_dock_read_number(const tb_json_value *value, double *number)
{
    return tb_json_type_of(value) == TB_JSON_NUMBER && tb_json_as_double(value, number) &&
           isfinite(*number) && fabs(*number) <= TB_DOCK_FILE_UNITS;
}

static bool tb_dock_check_node(tb_dock_reader *reader, const tb_json_value *value)
{
    static const char *const split_keys[] = {"split", "ratio", "first", "second"};
    static const char *const group_keys[] = {"tabs", "selected"};
    static const char *const children[] = {"first", "second"};
    bool fine = true;

    if (tb_json_type_of(value) != TB_JSON_OBJECT)
    {
        return tb_dock_refuse(reader, value, "a split or a group", NULL);
    }
    const tb_json_value *const split = tb_dock_member(value, "split");
    if (split == NULL)
    {
        return tb_dock_check_keys(reader, value, group_keys, 2) &&
               tb_dock_check_tabs(reader, value);
    }
    if (!tb_dock_check_keys(reader, value, split_keys, 4))
    {
        return false;
    }
    size_t length = 0;
    const char *const way =
        tb_json_type_of(split) == TB_JSON_STRING ? tb_json_as_text(split, &length) : NULL;
    const tb_json_value *const ratio = tb_dock_member(value, "ratio");
    double share = 0.0;
    if (way == NULL ||
        (!tb_dock_text_is(way, length, "across") && !tb_dock_text_is(way, length, "down")))
    {
        const size_t before = tb_dock_enter(reader, "split");
        fine = tb_dock_refuse(reader, split, "a split is \"across\" or \"down\"", NULL);
        tb_dock_leave(reader, before);
        return fine;
    }
    if (ratio == NULL || !tb_dock_read_number(ratio, &share) || !(share > 0.0) || !(share < 1.0))
    {
        const size_t before = tb_dock_enter(reader, "ratio");
        fine = tb_dock_refuse(reader, ratio != NULL ? ratio : value,
                              "a split's ratio is a number between 0 and 1", NULL);
        tb_dock_leave(reader, before);
        return fine;
    }
    for (size_t index = 0; index < 2 && fine; index++)
    {
        const tb_json_value *const child = tb_dock_member(value, children[index]);
        const size_t before = tb_dock_enter(reader, children[index]);
        fine = child != NULL ? tb_dock_check_node(reader, child)
                             : tb_dock_refuse(reader, value, "a split has two nodes", NULL);
        tb_dock_leave(reader, before);
    }
    return fine;
}

/* A floating group's rectangle: four numbers, its size more than nothing. */
static bool tb_dock_read_rect(const tb_json_value *value, tb_canvas_rect *rect)
{
    double numbers[4] = {0};

    if (value == NULL || tb_json_type_of(value) != TB_JSON_ARRAY || tb_json_count(value) != 4)
    {
        return false;
    }
    for (size_t index = 0; index < 4; index++)
    {
        if (!tb_dock_read_number(tb_json_at(value, index), &numbers[index]))
        {
            return false;
        }
    }
    *rect = TB_LITERAL(tb_canvas_rect){(float)numbers[0], (float)numbers[1], (float)numbers[2],
                                       (float)numbers[3]};
    return numbers[2] > 0.0 && numbers[3] > 0.0;
}

static bool tb_dock_check_floating(tb_dock_reader *reader, const tb_json_value *value)
{
    static const char *const keys[] = {"rect", "tabs", "selected"};
    bool fine = true;

    if (tb_json_type_of(value) != TB_JSON_ARRAY)
    {
        return tb_dock_refuse(reader, value, "a list of floating groups", NULL);
    }
    for (size_t index = 0; index < tb_json_count(value) && fine; index++)
    {
        const tb_json_value *const group = tb_json_at(value, index);
        const size_t before = tb_dock_enter_at(reader, index);
        tb_canvas_rect rect = {0};

        if (tb_json_type_of(group) != TB_JSON_OBJECT)
        {
            fine = tb_dock_refuse(reader, group, "a floating group", NULL);
        }
        else if (!tb_dock_read_rect(tb_dock_member(group, "rect"), &rect))
        {
            fine = tb_dock_refuse(reader, group,
                                  "a floating group's rect is four numbers, its size more than 0",
                                  NULL);
        }
        else
        {
            fine = tb_dock_check_keys(reader, group, keys, 3) && tb_dock_check_tabs(reader, group);
        }
        tb_dock_leave(reader, before);
    }
    return fine;
}

static bool tb_dock_check_document(tb_dock_reader *reader, const tb_json_value *root)
{
    static const char *const keys[] = {"format", "version", "root", "floating", "closed"};
    size_t length = 0;
    int64_t version = 0;
    bool fine = true;

    if (tb_json_type_of(root) != TB_JSON_OBJECT)
    {
        return tb_dock_refuse(reader, root, "not a workspace file", NULL);
    }
    const tb_json_value *const format = tb_dock_member(root, "format");
    const tb_json_value *const versioned = tb_dock_member(root, "version");
    const tb_json_value *const tree = tb_dock_member(root, "root");
    const tb_json_value *const floating = tb_dock_member(root, "floating");
    const tb_json_value *const closed = tb_dock_member(root, "closed");
    const char *const named = format != NULL && tb_json_type_of(format) == TB_JSON_STRING
                                  ? tb_json_as_text(format, &length)
                                  : NULL;
    if (named == NULL || !tb_dock_text_is(named, length, TB_DOCK_FILE_FORMAT))
    {
        return tb_dock_refuse(reader, format != NULL ? format : root, "not a workspace file", NULL);
    }
    if (versioned == NULL || !tb_json_as_int64(versioned, &version) || version < 1)
    {
        return tb_dock_refuse(reader, versioned != NULL ? versioned : root,
                              "a workspace's version is a whole number from 1", NULL);
    }
    if (version > TB_DOCK_FILE_VERSION)
    {
        return tb_dock_refuse(reader, versioned, "a newer version than this engine reads", NULL);
    }
    if (!tb_dock_check_keys(reader, root, keys, 5))
    {
        return false;
    }
    if (tree != NULL && tb_json_type_of(tree) != TB_JSON_NULL)
    {
        const size_t before = tb_dock_enter(reader, "root");
        fine = tb_dock_check_node(reader, tree);
        tb_dock_leave(reader, before);
    }
    if (fine && floating != NULL)
    {
        const size_t before = tb_dock_enter(reader, "floating");
        fine = tb_dock_check_floating(reader, floating);
        tb_dock_leave(reader, before);
    }
    if (fine && closed != NULL)
    {
        const size_t before = tb_dock_enter(reader, "closed");
        fine = tb_dock_check_ids(reader, closed);
        tb_dock_leave(reader, before);
    }
    return fine;
}

/* ---------------------------------------------------------------------------
 * Reading: the dock arranged by a file that was checked.
 * ------------------------------------------------------------------------- */

static uint32_t tb_dock_panel_named(const tb_gui_dock *dock, const tb_json_value *id)
{
    size_t length = 0;
    const char *const text = tb_json_as_text(id, &length);

    return tb_gui_dock_find(dock, tb_text_make(text, length));
}

/* A group of the panels a file's group names that the dock has; none of
 * them, and there is no group. */
static uint32_t tb_dock_build_group(tb_widget widget, const tb_json_value *object)
{
    tb_gui_dock *const dock = tb_gui_dock_of(widget);
    const tb_json_value *const tabs = tb_dock_member(object, "tabs");
    const tb_json_value *const selected = tb_dock_member(object, "selected");
    const uint32_t chosen = selected != NULL ? tb_dock_panel_named(dock, selected) : TB_DOCK_NONE;
    uint32_t group = TB_DOCK_NONE;

    for (size_t index = 0; index < tb_json_count(tabs); index++)
    {
        const uint32_t panel = tb_dock_panel_named(dock, tb_json_at(tabs, index));
        if (panel == TB_DOCK_NONE)
        {
            continue;
        }
        if (group == TB_DOCK_NONE)
        {
            group = tb_gui_dock_group_new(widget, dock);
        }
        tb_gui_dock_group_add(dock, group, panel, SIZE_MAX);
        if (panel == chosen)
        {
            dock->groups[group].selected = dock->groups[group].count - 1;
        }
    }
    return group;
}

/* A node of the tree from a file's: a split with one node left is that
 * node, and with none is nothing. */
static uint32_t tb_dock_build_node(tb_widget widget, const tb_json_value *value)
{
    tb_gui_dock *const dock = tb_gui_dock_of(widget);
    const tb_json_value *const split = tb_dock_member(value, "split");
    size_t length = 0;
    double ratio = 0.0;

    if (split == NULL)
    {
        const uint32_t group = tb_dock_build_group(widget, value);
        return group != TB_DOCK_NONE ? tb_gui_dock_leaf_new(dock, group) : TB_DOCK_NONE;
    }
    const uint32_t first = tb_dock_build_node(widget, tb_dock_member(value, "first"));
    const uint32_t second = tb_dock_build_node(widget, tb_dock_member(value, "second"));
    if (first == TB_DOCK_NONE || second == TB_DOCK_NONE)
    {
        return first != TB_DOCK_NONE ? first : second;
    }
    const char *const way = tb_json_as_text(split, &length);
    (void)tb_json_as_double(tb_dock_member(value, "ratio"), &ratio);
    return tb_gui_dock_split_new(dock, tb_dock_text_is(way, length, "down"), (float)ratio, first,
                                 second);
}

static void tb_dock_build(tb_widget widget, const tb_json_value *root)
{
    tb_gui_dock *const dock = tb_gui_dock_of(widget);
    const tb_json_value *const tree = tb_dock_member(root, "root");
    const tb_json_value *const floating = tb_dock_member(root, "floating");
    const tb_json_value *const closed = tb_dock_member(root, "closed");
    bool *const stays_closed =
        (bool *)tb_blocks_calloc(dock->blocks, dock->panel_count + 1, sizeof(*stays_closed));

    tb_gui_dock_clear(widget, dock);
    if (tree != NULL && tb_json_type_of(tree) != TB_JSON_NULL)
    {
        dock->root = tb_dock_build_node(widget, tree);
    }
    for (size_t index = 0; floating != NULL && index < tb_json_count(floating); index++)
    {
        const tb_json_value *const object = tb_json_at(floating, index);
        const uint32_t group = tb_dock_build_group(widget, object);
        tb_canvas_rect rect = {0};
        if (group != TB_DOCK_NONE)
        {
            (void)tb_dock_read_rect(tb_dock_member(object, "rect"), &rect);
            tb_gui_dock_group_float(dock, group, rect);
        }
    }
    for (size_t index = 0; closed != NULL && index < tb_json_count(closed); index++)
    {
        const uint32_t panel = tb_dock_panel_named(dock, tb_json_at(closed, index));
        if (panel != TB_DOCK_NONE)
        {
            stays_closed[panel] = true;
        }
    }
    /* A panel the file does not name is a panel the program has gained
     * since: shown, among the tabs of the group with the most room. */
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        const tb_dock_panel *const panel = &dock->panels[index];
        if (panel->used && panel->group == TB_DOCK_NONE && !stays_closed[index])
        {
            tb_gui_dock_tab_anywhere(widget, dock, (uint32_t)index);
        }
    }
    tb_blocks_free(dock->blocks, stays_closed);
    tb_gui_dock_changed(widget, dock);
}

tb_gui_file_result tb_dock_load(tb_widget dock, const char *text, size_t length, const char *name,
                                tb_gui_file_error *error)
{
    tb_gui_file_error ignored = TB_ZERO;
    tb_dock_reader reader = {.text = text,
                             .length = length,
                             .file_name = name,
                             .error = error != NULL ? error : &ignored};
    const tb_json_options options = {.max_depth = TB_DOCK_FILE_DEPTH};
    tb_json_error json_error = TB_ZERO;
    const tb_json_value *root = NULL;
    tb_gui_file_result result = TB_GUI_FILE_OK;
    tb_gui_dock *data = tb_gui_dock_of(dock);

    TB_ASSERT(text != NULL || length == 0);
    *reader.error = TB_LITERAL(tb_gui_file_error){.reason = ""};
    if (data == NULL)
    {
        *reader.error =
            TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_INVALID, .reason = "not a dock"};
        tb_gui_error_message(reader.error, name, NULL);
        return TB_GUI_FILE_INVALID;
    }
    reader.blocks = data->blocks;
    tb_arena *const arena = tb_arena_create(0);
    tb_gui_append(reader.path, sizeof(reader.path), &reader.path_length, "$");
    if (tb_json_parse(text, length, &options, arena, &root, &json_error) != TB_JSON_OK)
    {
        *reader.error = TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_MALFORMED,
                                                      .line = json_error.line,
                                                      .column = json_error.column,
                                                      .reason = json_error.reason};
        tb_gui_error_message(reader.error, name, NULL);
        result = TB_GUI_FILE_MALFORMED;
        goto cleanup;
    }
    if (!tb_dock_check_document(&reader, root))
    {
        result = TB_GUI_FILE_INVALID;
        goto cleanup;
    }
    tb_gui_dock_prune(dock, data);
    tb_dock_build(dock, root);
cleanup:
    tb_blocks_free(reader.blocks, reader.ids);
    tb_arena_destroy(arena);
    return result;
}

tb_gui_file_result tb_dock_load_file(tb_widget dock, struct tb_vfs *vfs, const char *path,
                                     tb_gui_file_error *error)
{
    tb_gui_file_error ignored = TB_ZERO;
    tb_gui_file_error *const found = error != NULL ? error : &ignored;
    char *bytes = NULL;
    size_t length = 0;

    TB_ASSERT(vfs != NULL);
    TB_ASSERT(path != NULL);
    const tb_blocks blocks = tb_gui_blocks_of(dock);
    const tb_gui_file_result read = tb_gui_read_file(&blocks, vfs, path, &bytes, &length, found);
    if (read != TB_GUI_FILE_OK)
    {
        return read;
    }
    const tb_gui_file_result result = tb_dock_load(dock, bytes, length, path, found);
    tb_blocks_free(&blocks, bytes);
    return result;
}

/* ---------------------------------------------------------------------------
 * The arrangement a dock goes back to.
 * ------------------------------------------------------------------------- */

bool tb_dock_set_default(tb_widget dock)
{
    tb_gui_dock *data = tb_gui_dock_of(dock);
    tb_stream sink = {0};
    size_t length = 0;

    if (data == NULL)
    {
        return false;
    }
    tb_gui_dock_prune(dock, data);
    data = tb_gui_dock_of(dock);
    tb_stream_open_buffer(&data->blocks->allocator, &sink);
    const bool written = tb_dock_write(data, &sink);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
    if (written && bytes != NULL)
    {
        tb_blocks_free(data->blocks, data->default_text);
        data->default_text = (char *)tb_blocks_alloc(data->blocks, length);
        memcpy(data->default_text, bytes, length);
        data->default_length = length;
    }
    (void)tb_stream_close(&sink);
    return written;
}

bool tb_dock_reset(tb_widget dock)
{
    const tb_gui_dock *const data = tb_gui_dock_of(dock);

    if (data == NULL || data->default_text == NULL)
    {
        return false;
    }
    /* A copy: loading may remember another default while it reads this one. */
    const size_t length = data->default_length;
    char *const text = (char *)tb_blocks_alloc(data->blocks, length);
    memcpy(text, data->default_text, length);
    const tb_gui_file_result result = tb_dock_load(dock, text, length, NULL, NULL);
    tb_blocks_free(data->blocks, text);
    return result == TB_GUI_FILE_OK;
}

/* ---------------------------------------------------------------------------
 * A workspace kept in a file.
 * ------------------------------------------------------------------------- */

/* A name that is one component of a path, and so stays in its directory. */
static bool tb_dock_one_component(const char *name)
{
    if (name[0] == '\0' || tb_str_equal(name, ".") || tb_str_equal(name, ".."))
    {
        return false;
    }
    for (size_t index = 0; name[index] != '\0'; index++)
    {
        const unsigned char character = (unsigned char)name[index];
        if (character < 0x20 || character == '/' || character == '\\' || character == ':')
        {
            return false;
        }
    }
    return true;
}

static tb_path_view tb_dock_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

tb_fs_result tb_dock_workspace_path(const char *application, const char *name,
                                    const tb_allocator *allocator, char **path)
{
    size_t name_length = 0;
    const tb_path_style style = tb_fs_native_style();
    size_t required = 0;
    char *base = NULL;
    char *program = NULL;
    char *directory = NULL;
    char *file = NULL;
    tb_path_result joined = TB_PATH_OK;
    tb_fs_result result = TB_FS_OK;

    TB_ASSERT(application != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(path != NULL);
    *path = NULL;
    if (!tb_dock_one_component(application) || !tb_dock_one_component(name))
    {
        return TB_FS_INVALID;
    }
    result = tb_fs_get_location(TB_FS_USER_CONFIG, NULL, 0, &required);
    if (result != TB_FS_OK && result != TB_FS_BUFFER_TOO_SMALL)
    {
        return result;
    }
    base = (char *)tb_malloc(required);
    result = tb_fs_get_location(TB_FS_USER_CONFIG, base, required, &required);
    if (result != TB_FS_OK)
    {
        goto cleanup;
    }
    name_length = tb_str_length(name);
    file = (char *)tb_malloc(name_length + sizeof(TB_DOCK_EXTENSION));
    memcpy(file, name, name_length);
    memcpy(file + name_length, TB_DOCK_EXTENSION, sizeof(TB_DOCK_EXTENSION));
    program = tb_path_join_new(NULL, style, tb_dock_view(base), tb_dock_view(application), &joined);
    if (program != NULL)
    {
        directory = tb_path_join_new(NULL, style, tb_dock_view(program),
                                     tb_dock_view(TB_DOCK_WORKSPACES), &joined);
    }
    if (directory != NULL)
    {
        *path = tb_path_join_new(allocator, style, tb_dock_view(directory), tb_dock_view(file),
                                 &joined);
    }
    result = *path != NULL ? TB_FS_OK : TB_FS_INVALID;

cleanup:
    tb_str_free(NULL, directory);
    tb_str_free(NULL, program);
    tb_free(file);
    tb_free(base);
    return result;
}

void tb_gui_dock_keep_write(tb_widget widget, tb_gui_dock *dock)
{
    const tb_path_style style = tb_fs_native_style();
    tb_path_result parented = TB_PATH_OK;
    tb_stream sink = {0};
    size_t length = 0;

    (void)widget;
    if (dock->keep_path == NULL)
    {
        return;
    }
    char *const directory = tb_path_parent_new(&dock->blocks->allocator, style,
                                               tb_dock_view(dock->keep_path), &parented);
    if (directory != NULL && directory[0] != '\0')
    {
        (void)tb_fs_make_directories(tb_dock_view(directory));
    }
    tb_str_free(&dock->blocks->allocator, directory);
    tb_stream_open_buffer(&dock->blocks->allocator, &sink);
    const bool written = tb_dock_write(dock, &sink);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
    /* The file is replaced whole, so that one cut short is never read. What
     * cannot be written is tried again at the next change. */
    if (written && tb_fs_replace_file(tb_dock_view(dock->keep_path), bytes, length) == TB_FS_OK)
    {
        dock->kept_revision = dock->revision;
    }
    (void)tb_stream_close(&sink);
}

void tb_gui_dock_keep_free(tb_widget widget, tb_gui_dock *dock)
{
    if (dock->keep_path != NULL && dock->kept_revision != dock->revision)
    {
        tb_gui_dock_keep_write(widget, dock);
    }
    tb_blocks_free(dock->blocks, dock->keep_path);
    dock->keep_path = NULL;
}

bool tb_dock_keep(tb_widget dock, const char *path, tb_gui_file_error *error)
{
    tb_gui_file_error ignored = TB_ZERO;
    tb_gui_file_error *const found = error != NULL ? error : &ignored;
    tb_gui_dock *data = tb_gui_dock_of(dock);
    tb_fs_buffer buffer = {0};

    *found = TB_LITERAL(tb_gui_file_error){.reason = ""};
    if (data == NULL)
    {
        return false;
    }
    tb_gui_dock_keep_free(dock, data);
    if (path == NULL)
    {
        return true;
    }
    if (data->default_text == NULL)
    {
        (void)tb_dock_set_default(dock);
        data = tb_gui_dock_of(dock);
    }
    const size_t path_length = tb_str_length(path);
    data->keep_path = tb_blocks_copy_text(data->blocks, path, path_length);
    const tb_fs_result read =
        tb_fs_read_file(tb_dock_view(path), &data->blocks->allocator, TB_DOCK_FILE_BYTES, &buffer);
    if (read == TB_FS_OK)
    {
        (void)tb_dock_load(dock, (const char *)buffer.data, buffer.length, path, found);
        tb_fs_buffer_free(&buffer);
    }
    else if (read != TB_FS_NOT_FOUND)
    {
        *found = TB_LITERAL(tb_gui_file_error){.result = TB_GUI_FILE_INPUT_FAILED,
                                               .reason = "the workspace could not be read"};
        tb_gui_error_message(found, path, NULL);
    }
    data = tb_gui_dock_of(dock);
    /* What was read is what is kept: nothing is written until it changes. */
    data->kept_revision = data->revision;
    return true;
}
