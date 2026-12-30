/* Text being edited in a widget: an entry's line, a text box's lines, a
 * spin box's number. The edits are those every field shares (ui_editor.h);
 * here they are given keys, typed text, and the mouse, validated, set in a
 * variable, and drawn with their selection and caret. */
#include "gui_values.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/font.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

/* Seconds the caret shows, then hides, once it has stopped moving. */
#define TB_GUI_CARET_BLINK 0.53
/* Bytes a field first holds, its terminator's included. */
#define TB_GUI_FIRST_FIELD 32u
/* Lines a notch of the wheel scrolls. */
#define TB_GUI_WHEEL_LINES 3.0f
/* Units of room kept after the caret, so it is seen at the right edge. */
#define TB_GUI_CARET_ROOM 1.0f
/* Rows a field of several lines first has room for. */
#define TB_GUI_FIRST_ROWS ((size_t)64)
/* Colored ranges a highlighter is asked for at most, for the lines in view. */
#define TB_GUI_FIELD_SPANS ((size_t)2048)

/* A row of a field's text as it is drawn: a line, or the part of a wrapped
 * line that fits across. A field keeps its rows and not its glyphs: a row
 * is laid out when it is drawn or asked about, so a text of thousands of
 * lines costs what its window shows, and an edit the lines it changed. */
typedef struct tb_gui_field_row
{
    size_t begin; /* the byte of the shown text it begins at */
    size_t end;   /* the byte after its last */
    float width;  /* in pixels */
} tb_gui_field_row;

/* The rows of a text of several lines, kept from one update to the next,
 * and what they were made for. */
struct tb_gui_field_cache
{
    const tb_blocks *blocks; /* the field's: where `rows` come from */
    tb_gui_field_row *rows;  /* owned */
    size_t count;
    size_t capacity;
    bool filled;
    uint64_t edits;    /* the field's count when they were made */
    uint64_t font;     /* the font's serial number */
    float pixels;      /* pixels to the em */
    float wrap;        /* the width lines wrap at, in pixels; 0 for none */
    float line_height; /* a row's height, in pixels */
    float width;       /* the widest row's, in pixels */
    /* An edit since they were made, to mend them by: what it changed. */
    bool pending;
    uint64_t pending_edits; /* the field's count after it */
    size_t offset;
    size_t removed;
    size_t inserted;
    /* The line a byte is of, kept so that asking again counts from there. */
    bool counted;
    uint64_t counted_edits;
    size_t counted_offset;
    size_t counted_line;
};

void tb_gui_field_init(tb_gui_field *field, const tb_blocks *blocks, bool multiline)
{
    field->blocks = blocks;
    field->editor.buffer = (char *)tb_blocks_alloc(blocks, TB_GUI_FIRST_FIELD);
    field->editor.buffer[0] = '\0';
    field->editor.capacity = TB_GUI_FIRST_FIELD;
    field->editor.multiline = multiline;
    field->wraps = multiline;
    if (multiline)
    {
        field->cache =
            (struct tb_gui_field_cache *)tb_blocks_calloc(blocks, 1, sizeof(*field->cache));
        field->cache->blocks = blocks;
    }
}

static void tb_gui_field_forget_edits(tb_gui_field *field);

void tb_gui_field_free(tb_gui_field *field)
{
    tb_gui_field_forget_edits(field);
    if (field->cache != NULL)
    {
        tb_blocks_free(field->blocks, field->cache->rows);
        tb_blocks_free(field->blocks, field->cache);
        field->cache = NULL;
    }
    tb_blocks_free(field->blocks, field->editor.buffer);
    field->editor = TB_LITERAL(tb_ui_editor){0};
}

/* Room for `extra` bytes more, and the terminator. */
static void tb_gui_field_reserve(tb_gui_field *field, size_t extra)
{
    tb_ui_editor *const editor = &field->editor;
    size_t capacity = editor->capacity;

    TB_ASSERT_MSG(extra < SIZE_MAX - editor->length - 1, "a text too large to edit");
    while (capacity < editor->length + extra + 1)
    {
        TB_ASSERT_MSG(capacity < SIZE_MAX / 2, "a text too large to edit");
        capacity *= 2;
    }
    if (capacity != editor->capacity)
    {
        editor->buffer = (char *)tb_blocks_realloc(field->blocks, editor->buffer, capacity);
        editor->capacity = capacity;
    }
}

/* Put text in the buffer, keeping the caret and the selection within it. */
static void tb_gui_field_replace(tb_gui_field *field, tb_text text)
{
    tb_ui_editor *const editor = &field->editor;

    /* Text the program sets, or the variable brings, is no edit of the
     * user's: what they could take back was of the text before. */
    tb_gui_field_forget_edits(field);
    tb_gui_field_reserve(field, text.length > editor->length ? text.length - editor->length : 0);
    if (text.length > 0)
    {
        memmove(editor->buffer, text.bytes, text.length);
    }
    editor->buffer[text.length] = '\0';
    editor->length = text.length;
    field->edits++;
    tb_ui_editor_refresh(editor);
}

tb_text tb_gui_field_text(const tb_gui_field *field)
{
    return tb_text_make(field->editor.buffer, field->editor.length);
}

void tb_gui_field_sync(tb_gui_field *field)
{
    const uint64_t version = tb_var_version(field->variable);

    if (version == 0 || version == field->synced)
    {
        return;
    }
    tb_gui_field_replace(field, tb_var_get_text(field->variable));
    field->synced = version;
}

void tb_gui_field_set_text(tb_gui_field *field, tb_text text)
{
    tb_gui_field_replace(field, text);
    field->dirty = false;
    if (tb_var_alive(field->variable))
    {
        (void)tb_gui_var_set_span(field->variable, tb_gui_field_text(field));
        field->synced = tb_var_version(field->variable);
    }
}

bool tb_gui_field_bind(tb_widget widget, tb_gui_field *field, tb_var var)
{
    if (var.gui != NULL &&
        (!tb_gui_var_of_widget(widget, var) || tb_var_type(var) != TB_GUI_TYPE_TEXT))
    {
        return false;
    }
    field->variable = var;
    field->synced = 0;
    tb_gui_field_sync(field);
    return true;
}

/* ---------------------------------------------------------------------------
 * The text laid out.
 * ------------------------------------------------------------------------- */

/* A field's text as it is drawn and where, in units of the GUI: its rows,
 * and what one of them is laid out with. */
typedef struct tb_gui_field_view
{
    const tb_gui_field_row *rows; /* one at least */
    size_t row_count;
    float line_height; /* a row's height, in pixels */
    float width;       /* the widest row's, in pixels */
    tb_text text;      /* the field's */
    tb_text shown;     /* what is drawn: the text, or `show` for each character */
    tb_text show;      /* the field's `show`; empty for none */
    float scale;       /* pixels a unit */
    tb_vec2 origin;    /* where the first row's top left is */
    /* What a row is laid out with, and the row that was laid out last. */
    const tb_font *font;
    float pixels;
    tb_arena *arena; /* the frame's */
    bool laid;
    size_t laid_row;
    tb_font_layout laid_layout;
} tb_gui_field_view;

/* Where a caret is: its left, and its row's top and bottom, in units. */
typedef struct tb_gui_field_caret
{
    float x;
    float top;
    float bottom;
    size_t row;
} tb_gui_field_caret;

/* The characters of a text before an offset. */
static size_t tb_gui_characters_before(tb_text text, size_t offset)
{
    const tb_ui_editor reader = {.buffer = (char *)(uintptr_t)text.bytes, .length = text.length};
    size_t count = 0;

    for (size_t at = 0; at < offset && at < text.length; at = tb_ui_editor_after(&reader, at))
    {
        count++;
    }
    return count;
}

/* The offset of a text's character at an index. */
static size_t tb_gui_character_offset(tb_text text, size_t index)
{
    const tb_ui_editor reader = {.buffer = (char *)(uintptr_t)text.bytes, .length = text.length};
    size_t offset = 0;

    for (size_t count = 0; count < index && offset < text.length; count++)
    {
        offset = tb_ui_editor_after(&reader, offset);
    }
    return offset;
}

static size_t tb_gui_to_shown(const tb_gui_field_view *view, size_t offset)
{
    if (view->show.length == 0)
    {
        return offset;
    }
    return tb_gui_characters_before(view->text, offset) * view->show.length;
}

static size_t tb_gui_from_shown(const tb_gui_field_view *view, size_t offset)
{
    if (view->show.length == 0)
    {
        return offset;
    }
    return tb_gui_character_offset(view->text, offset / view->show.length);
}

/* The text as it is shown: `show` for each character, from the arena. */
static tb_text tb_gui_masked(tb_gui *gui, tb_text text, tb_text show)
{
    char *bytes = NULL;

    if (show.length == 0)
    {
        return text;
    }
    const size_t characters = tb_gui_characters_before(text, text.length);
    if (characters == 0)
    {
        return tb_text_make("", 0);
    }
    TB_ASSERT_MSG(characters < SIZE_MAX / show.length, "a text too large to show");
    bytes = (char *)tb_arena_alloc(gui->arena, characters * show.length, 1);
    for (size_t index = 0; index < characters; index++)
    {
        memcpy(bytes + index * show.length, show.bytes, show.length);
    }
    return tb_text_make(bytes, characters * show.length);
}

/* ---------------------------------------------------------------------------
 * The rows a field of several lines keeps.
 * ------------------------------------------------------------------------- */

static void tb_gui_cache_reserve(struct tb_gui_field_cache *cache, size_t extra)
{
    size_t capacity = cache->capacity > 0 ? cache->capacity : TB_GUI_FIRST_ROWS;

    TB_ASSERT_MSG(extra < SIZE_MAX / sizeof(*cache->rows) - cache->count,
                  "a text of too many rows");
    while (capacity < cache->count + extra)
    {
        TB_ASSERT_MSG(capacity < SIZE_MAX / (2 * sizeof(*cache->rows)), "a text of too many rows");
        capacity *= 2;
    }
    if (capacity != cache->capacity)
    {
        cache->rows = (tb_gui_field_row *)tb_blocks_realloc(cache->blocks, cache->rows,
                                                            capacity * sizeof(*cache->rows));
        cache->capacity = capacity;
    }
}

/* Add, after a cache's rows, those of the lines of text[from, to): `from`
 * begins a line and `to` ends one. Each line is laid out by itself, in
 * memory of the arena given back as soon as its rows are noted. */
static void tb_gui_cache_add_rows(struct tb_gui_field_cache *cache, tb_arena *arena,
                                  const tb_font *font, const tb_font_layout_options *options,
                                  tb_text text, size_t from, size_t to)
{
    size_t begin = from;

    for (;;)
    {
        const tb_arena_mark mark = tb_arena_get_mark(arena);
        tb_font_layout layout = {0};
        size_t end = begin;

        while (end < to && text.bytes[end] != '\n')
        {
            end++;
        }
        tb_font_layout_text(font, tb_text_make(text.bytes + begin, end - begin), cache->pixels,
                            options, arena, &layout);
        tb_gui_cache_reserve(cache, layout.line_count);
        for (size_t index = 0; index < layout.line_count; index++)
        {
            const tb_font_layout_line *const line = &layout.lines[index];
            cache->rows[cache->count] = TB_LITERAL(tb_gui_field_row){
                .begin = begin + line->begin, .end = begin + line->end, .width = line->width};
            cache->count++;
        }
        cache->line_height = layout.line_height;
        tb_arena_rewind(arena, mark);
        if (end >= to)
        {
            return;
        }
        begin = end + 1;
    }
}

/* Mend a cache's rows after the one edit made since they were laid out:
 * the lines the edit touched are laid out again, and the rows after them
 * moved to where their bytes now are. False when the rows are not those of
 * the text before the edit, and must be made anew. */
static bool tb_gui_cache_mend(struct tb_gui_field_cache *cache, tb_arena *arena,
                              const tb_font *font, const tb_font_layout_options *options,
                              tb_text text)
{
    const size_t offset = cache->offset;
    const size_t removed = cache->removed;
    const size_t inserted = cache->inserted;
    size_t from = offset;
    size_t to = offset + inserted;
    size_t first = 0;
    size_t count = cache->count;

    if (to > text.length)
    {
        return false;
    }
    /* From the start of the line the edit began in to the end of the line
     * it ended in, in the text as it is now. */
    while (from > 0 && text.bytes[from - 1] != '\n')
    {
        from--;
    }
    while (to < text.length && text.bytes[to] != '\n')
    {
        to++;
    }
    /* Where those lines ended in the text as it was. */
    const size_t old_to = to - inserted + removed;
    /* The first row that begins at or after `from`: rows begin in order. */
    while (count > 0)
    {
        const size_t half = count / 2;
        if (cache->rows[first + half].begin < from)
        {
            first += half + 1;
            count -= half + 1;
        }
        else
        {
            count = half;
        }
    }
    if (first >= cache->count || cache->rows[first].begin != from)
    {
        return false;
    }
    size_t after = first;
    while (after < cache->count && cache->rows[after].begin <= old_to)
    {
        after++;
    }
    /* The lines' new rows are made after the others, then put in place. */
    const size_t kept = cache->count;
    tb_gui_cache_add_rows(cache, arena, font, options, text, from, to);
    const size_t made = cache->count - kept;
    const tb_arena_mark mark = tb_arena_get_mark(arena);
    tb_gui_field_row *const fresh = (tb_gui_field_row *)tb_arena_alloc(
        arena, made * sizeof(*fresh), TB_ALIGN_OF(tb_gui_field_row));
    memcpy(fresh, cache->rows + kept, made * sizeof(*fresh));
    memmove(cache->rows + first + made, cache->rows + after, (kept - after) * sizeof(*cache->rows));
    memcpy(cache->rows + first, fresh, made * sizeof(*fresh));
    tb_arena_rewind(arena, mark);
    cache->count = kept - (after - first) + made;
    for (size_t index = first + made; index < cache->count; index++)
    {
        cache->rows[index].begin = cache->rows[index].begin + inserted - removed;
        cache->rows[index].end = cache->rows[index].end + inserted - removed;
    }
    return true;
}

/* A cache's rows for a field's own text: kept when nothing changed, mended
 * after one edit, and otherwise made anew. */
static void tb_gui_cache_fill(struct tb_gui_field_cache *cache, const tb_gui_field *field,
                              tb_arena *arena, const tb_font *font, float pixels,
                              const tb_font_layout_options *options, tb_text text)
{
    const uint64_t serial = tb_font_serial(font);
    const bool same = cache->filled && cache->font == serial && cache->pixels == pixels &&
                      cache->wrap == options->wrap_width;
    bool mended = false;

    if (same && cache->edits == field->edits)
    {
        return;
    }
    if (same && cache->pending && cache->pending_edits == field->edits)
    {
        mended = tb_gui_cache_mend(cache, arena, font, options, text);
    }
    if (!mended)
    {
        cache->count = 0;
        cache->font = serial;
        cache->pixels = pixels;
        cache->wrap = options->wrap_width;
        tb_gui_cache_add_rows(cache, arena, font, options, text, 0, text.length);
    }
    cache->filled = true;
    cache->pending = false;
    cache->edits = field->edits;
    cache->width = 0.0f;
    for (size_t index = 0; index < cache->count; index++)
    {
        cache->width = fmaxf(cache->width, cache->rows[index].width);
    }
}

/* Whether a text is the field's own, as it is edited: not its variable's,
 * set since and not yet taken. */
static bool tb_gui_field_own(const tb_gui_field *field, tb_text text)
{
    return text.bytes == field->editor.buffer && text.length == field->editor.length;
}

/* An edit of a field's own text was taken: what it changed is kept, for
 * the rows to be mended by when they are next asked for. */
static void tb_gui_field_edited(tb_gui_field *field, uint64_t edits_before, size_t offset,
                                size_t removed, size_t inserted)
{
    struct tb_gui_field_cache *const cache = field->cache;

    if (cache == NULL)
    {
        return;
    }
    if (cache->filled && cache->pending && cache->pending_edits == edits_before)
    {
        /* Another edit before the rows were mended by the last: the two are
         * one edit of the text the rows are of, from where the first of
         * them begins to where the last of them ends. Where this edit ends
         * is found in that text: before the other's, after it, or within
         * what the other put in. */
        const size_t first = cache->offset;
        const size_t first_removed = cache->removed;
        const size_t first_inserted = cache->inserted;
        const size_t end = offset + removed;
        size_t end_was = first + first_removed;

        if (end >= first + first_inserted)
        {
            end_was = end - first_inserted + first_removed;
        }
        const size_t start = offset < first ? offset : first;
        const size_t merged = end_was - start;
        cache->offset = start;
        cache->removed = merged;
        cache->inserted = merged + first_inserted + inserted - first_removed - removed;
        cache->pending_edits = field->edits;
    }
    else
    {
        /* Rows of the text before this edit, with no other edit owed. */
        cache->pending = cache->filled && cache->edits == edits_before;
        cache->pending_edits = field->edits;
        cache->offset = offset;
        cache->removed = removed;
        cache->inserted = inserted;
    }
    /* A line counted before the edit is the same line after it. */
    if (cache->counted && cache->counted_edits == edits_before && cache->counted_offset <= offset)
    {
        cache->counted_edits = field->edits;
    }
}

/* The number of the line a byte of a text is of, from 1. For a field's
 * own text it is counted from the byte asked about last, so a gutter that
 * asks each frame counts what was scrolled, not the text. */
static size_t tb_gui_field_line_of(const tb_gui_field *field, tb_text text, size_t offset)
{
    struct tb_gui_field_cache *const cache = tb_gui_field_own(field, text) ? field->cache : NULL;
    size_t at = 0;
    size_t line = 1;

    if (cache != NULL && cache->counted && cache->counted_edits == field->edits &&
        cache->counted_offset <= text.length)
    {
        at = cache->counted_offset;
        line = cache->counted_line;
    }
    while (at < offset && at < text.length)
    {
        line += text.bytes[at] == '\n' ? 1u : 0u;
        at++;
    }
    while (at > offset)
    {
        at--;
        line -= text.bytes[at] == '\n' ? 1u : 0u;
    }
    if (cache != NULL)
    {
        cache->counted = true;
        cache->counted_edits = field->edits;
        cache->counted_offset = at;
        cache->counted_line = line;
    }
    return line;
}

/* ---------------------------------------------------------------------------
 * A field's text, seen.
 * ------------------------------------------------------------------------- */

/* A field's text in a rectangle, as rows: false when there is no font. */
static bool tb_gui_field_view_of(tb_widget widget, const tb_gui_field *field, tb_text text,
                                 tb_canvas_rect rect, tb_gui_field_view *view)
{
    tb_gui *const gui = widget.gui;
    const tb_gui_resolved_font resolved =
        tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO);
    const float scale = gui->view.scale;
    tb_font_layout_options options = {0};

    if (resolved.font == NULL)
    {
        return false;
    }
    view->text = text;
    view->show = tb_gui_string_text(&field->show);
    view->shown = tb_gui_masked(gui, text, view->show);
    view->scale = scale;
    view->font = resolved.font;
    view->pixels = resolved.size * scale;
    view->arena = gui->arena;
    if (field->wraps && field->editor.multiline)
    {
        options.wrap_width = rect.width * scale;
    }
    struct tb_gui_field_cache *const cache = field->cache;
    if (cache != NULL && view->show.length == 0 && tb_gui_field_own(field, text))
    {
        /* A field of several lines keeps its rows while its own text, its
         * font and its width stay as they are. */
        tb_gui_cache_fill(cache, field, gui->arena, resolved.font, view->pixels, &options, text);
        view->rows = cache->rows;
        view->row_count = cache->count;
        view->line_height = cache->line_height;
        view->width = cache->width;
    }
    else
    {
        /* A line, or a text that is not the field's own yet: laid out for
         * the frame, whole. */
        tb_gui_field_row *rows = NULL;
        tb_font_layout_text(resolved.font, view->shown, view->pixels, &options, gui->arena,
                            &view->laid_layout);
        view->line_height = view->laid_layout.line_height;
        view->width = view->laid_layout.width;
        if (!field->editor.multiline || view->laid_layout.line_count == 1)
        {
            rows = (tb_gui_field_row *)tb_arena_alloc(gui->arena, sizeof(*rows),
                                                      TB_ALIGN_OF(tb_gui_field_row));
            rows[0] = TB_LITERAL(tb_gui_field_row){
                .begin = 0, .end = view->shown.length, .width = view->laid_layout.width};
            view->row_count = 1;
            view->laid = true;
            view->laid_row = 0;
        }
        else
        {
            const size_t count = view->laid_layout.line_count;
            rows = (tb_gui_field_row *)tb_arena_alloc(gui->arena, count * sizeof(*rows),
                                                      TB_ALIGN_OF(tb_gui_field_row));
            for (size_t index = 0; index < count; index++)
            {
                const tb_font_layout_line *const line = &view->laid_layout.lines[index];
                rows[index] = TB_LITERAL(tb_gui_field_row){
                    .begin = line->begin, .end = line->end, .width = line->width};
            }
            view->row_count = count;
        }
        view->rows = rows;
    }
    view->origin.x = rect.x - field->scroll.x;
    view->origin.y =
        field->editor.multiline ? rect.y - field->scroll.y : tb_gui_values_line_top(widget, rect);
    return true;
}

/* The row a byte of the shown text is on: the last that begins at or
 * before it. Rows begin in order, so it is found by halves. */
static size_t tb_gui_row_of(const tb_gui_field_view *view, size_t offset)
{
    size_t row = 0;
    size_t after = view->row_count;

    TB_ASSERT(view->rows != NULL && view->row_count > 0);
    while (row + 1 < after)
    {
        const size_t middle = row + (after - row) / 2;
        if (view->rows[middle].begin <= offset)
        {
            row = middle;
        }
        else
        {
            after = middle;
        }
    }
    return row;
}

/* A row laid out, in the frame's arena: the last one asked for is kept,
 * since what asks about a row asks about it again. */
static const tb_font_layout *tb_gui_row_layout(tb_gui_field_view *view, size_t row)
{
    TB_ASSERT(view->rows != NULL && row < view->row_count);
    if (!view->laid || view->laid_row != row)
    {
        const tb_gui_field_row *const bytes = &view->rows[row];
        tb_font_layout_text(
            view->font, tb_text_make(view->shown.bytes + bytes->begin, bytes->end - bytes->begin),
            view->pixels, NULL, view->arena, &view->laid_layout);
        view->laid = true;
        view->laid_row = row;
    }
    return &view->laid_layout;
}

/* Where a byte of the shown text is along a row, in units of the GUI. */
static float tb_gui_row_x(tb_gui_field_view *view, size_t row, size_t offset)
{
    const tb_font_layout *const layout = tb_gui_row_layout(view, row);
    TB_ASSERT(view->rows != NULL);
    const size_t begin = view->rows[row].begin;
    tb_font_caret caret = {0};

    tb_font_layout_caret(layout, offset > begin ? offset - begin : 0, &caret);
    return caret.x / view->scale + view->origin.x;
}

/* Where the caret at an offset of the text is. */
static tb_gui_field_caret tb_gui_caret_at(tb_gui_field_view *view, size_t offset)
{
    const size_t shown = tb_gui_to_shown(view, offset);
    const size_t row = tb_gui_row_of(view, shown);
    const float height = view->line_height / view->scale;
    const float top = (float)row * height + view->origin.y;

    return TB_LITERAL(tb_gui_field_caret){
        .x = tb_gui_row_x(view, row, shown), .top = top, .bottom = top + height, .row = row};
}

/* The offset of the text nearest a point. */
static size_t tb_gui_hit_at(tb_gui_field_view *view, tb_vec2 point)
{
    const float down = (point.y - view->origin.y) * view->scale;
    tb_font_caret caret = {0};
    size_t row = 0;

    TB_ASSERT(view->rows != NULL && view->row_count > 0);
    if (view->line_height > 0.0f && down > 0.0f)
    {
        const float nth = floorf(down / view->line_height);
        row = nth < (float)(view->row_count - 1) ? (size_t)nth : view->row_count - 1;
    }
    tb_font_layout_hit(tb_gui_row_layout(view, row), (point.x - view->origin.x) * view->scale, 0.0f,
                       &caret);
    return tb_gui_from_shown(view, view->rows[row].begin + caret.offset);
}

/* The rows that are seen through a clip, the first and the last: false
 * when none is. */
static bool tb_gui_rows_seen(const tb_gui_field_view *view, tb_canvas_rect clip, size_t *first,
                             size_t *last)
{
    const float row = view->line_height / view->scale;
    const size_t count = view->row_count;
    size_t from = 0;

    if (!(row > 0.0f) || !(clip.height > 0.0f) || clip.y + clip.height <= view->origin.y)
    {
        return false;
    }
    if (clip.y > view->origin.y)
    {
        const float above = floorf((clip.y - view->origin.y) / row);
        if (above >= (float)count)
        {
            return false;
        }
        from = (size_t)above;
    }
    /* The last row that begins above the clip's bottom. */
    const float through = ceilf((clip.y + clip.height - view->origin.y) / row) - 1.0f;
    size_t to = through >= (float)count ? count - 1 : (through > 0.0f ? (size_t)through : 0);
    to = to < from ? from : to;
    *first = from;
    *last = to;
    return true;
}

size_t tb_gui_field_lines(tb_widget widget, const tb_gui_field *field, tb_canvas_rect rect,
                          tb_text_box_line *lines, size_t capacity)
{
    const tb_text text = tb_gui_field_text(field);
    tb_gui_field_view view = {0};
    size_t first = 0;
    size_t last = 0;
    size_t written = 0;

    if (!tb_gui_field_view_of(widget, field, text, rect, &view) ||
        !tb_gui_rows_seen(&view, rect, &first, &last))
    {
        return 0;
    }
    /* A view has a row at least, and the rows seen are among them. */
    TB_ASSERT(view.rows != NULL && last < view.row_count);
    size_t number =
        tb_gui_field_line_of(field, text, tb_gui_from_shown(&view, view.rows[first].begin));
    for (size_t row = first; row <= last && written < capacity; row++)
    {
        const tb_gui_field_row *const bytes = &view.rows[row];
        const size_t begin = tb_gui_from_shown(&view, bytes->begin);
        /* A row begins a line when it is the first, or follows a break. */
        const bool begins = begin == 0 || text.bytes[begin - 1] == '\n';
        if (row > first && begins)
        {
            number++;
        }
        lines[written] = TB_LITERAL(tb_text_box_line){
            .number = number,
            .begins = begins,
            .begin = begin,
            .end = tb_gui_from_shown(&view, bytes->end),
            .top = (float)row * view.line_height / view.scale + view.origin.y,
            .height = view.line_height / view.scale};
        written++;
    }
    return written;
}

void tb_gui_field_scrolled(tb_widget widget, const tb_gui_field *field, tb_canvas_rect rect,
                           tb_vec2 *offset, tb_vec2 *content)
{
    tb_gui_field_view view = {0};

    *offset = field->scroll;
    *content = TB_LITERAL(tb_vec2){0};
    if (tb_gui_field_view_of(widget, field, tb_gui_field_text(field), rect, &view))
    {
        *content = TB_LITERAL(tb_vec2){view.width / view.scale,
                                       (float)view.row_count * view.line_height / view.scale};
    }
}

void tb_gui_field_scroll_to(tb_widget widget, tb_gui_field *field, tb_canvas_rect rect,
                            tb_vec2 offset)
{
    tb_vec2 now = {0};
    tb_vec2 content = {0};

    tb_gui_field_scrolled(widget, field, rect, &now, &content);
    field->scroll.x = fmaxf(fminf(offset.x, content.x - rect.width + TB_GUI_CARET_ROOM), 0.0f);
    field->scroll.y =
        field->editor.multiline ? fmaxf(fminf(offset.y, content.y - rect.height), 0.0f) : 0.0f;
}

bool tb_gui_field_takes_tab(tb_widget widget)
{
    const tb_gui_field *const field = tb_gui_field_of(widget);

    return field != NULL && field->tab_spaces > 0 && !field->read_only;
}

void tb_gui_field_follow(tb_widget widget, tb_gui_field *field, tb_canvas_rect rect)
{
    tb_gui_field_view view = {0};

    if (!tb_gui_field_view_of(widget, field, tb_gui_field_text(field), rect, &view))
    {
        return;
    }
    const tb_gui_field_caret caret = tb_gui_caret_at(&view, field->editor.caret);
    const float left = caret.x - view.origin.x;
    const float top = caret.top - view.origin.y;
    const float bottom = caret.bottom - view.origin.y;
    const float text_width = view.width / view.scale;
    const float text_height = (float)view.row_count * view.line_height / view.scale;

    if (left - field->scroll.x > rect.width - TB_GUI_CARET_ROOM)
    {
        field->scroll.x = left - rect.width + TB_GUI_CARET_ROOM;
    }
    if (left < field->scroll.x)
    {
        field->scroll.x = left;
    }
    field->scroll.x =
        fmaxf(fminf(field->scroll.x, text_width - rect.width + TB_GUI_CARET_ROOM), 0.0f);
    if (!field->editor.multiline)
    {
        field->scroll.y = 0.0f;
        return;
    }
    if (bottom - field->scroll.y > rect.height)
    {
        field->scroll.y = bottom - rect.height;
    }
    if (top < field->scroll.y)
    {
        field->scroll.y = top;
    }
    field->scroll.y = fmaxf(fminf(field->scroll.y, text_height - rect.height), 0.0f);
}

/* ---------------------------------------------------------------------------
 * Edits, validated.
 * ------------------------------------------------------------------------- */

/* The text before an edit, to put back when it is refused. */
typedef struct tb_gui_field_before
{
    char *bytes;
    size_t length;
    size_t caret;
    size_t anchor;
} tb_gui_field_before;

static tb_gui_field_before tb_gui_field_keep(const tb_gui_field *field)
{
    const tb_ui_editor *const editor = &field->editor;
    tb_gui_field_before before = {.bytes =
                                      (char *)tb_blocks_alloc(field->blocks, editor->length + 1),
                                  .length = editor->length,
                                  .caret = editor->caret,
                                  .anchor = editor->anchor};

    memcpy(before.bytes, editor->buffer, editor->length + 1);
    return before;
}

/* ---------------------------------------------------------------------------
 * Edits taken back and made again.
 * ------------------------------------------------------------------------- */

/* Steps a field keeps at most, and the bytes of text they hold. */
#define TB_GUI_UNDO_STEPS ((size_t)128)
#define TB_GUI_UNDO_BYTES ((size_t)1 << 20)

/* What an edit was, for typing to be taken back a run at a time. */
typedef enum tb_gui_edit_kind
{
    TB_GUI_EDIT_OTHER, /* a paste, a cut, a word erased: a step alone */
    TB_GUI_EDIT_TYPE,  /* a character typed */
    TB_GUI_EDIT_ERASE  /* a character erased */
} tb_gui_edit_kind;

/* Whether an edit is the user's, or one of theirs taken back or made
 * again. */
typedef enum tb_gui_edit_from
{
    TB_GUI_EDIT_NEW,
    TB_GUI_EDIT_UNDO,
    TB_GUI_EDIT_REDO
} tb_gui_edit_from;

/* An edit as it is kept: where the text differed, the bytes that were
 * there before and those there after, and the caret on each side. A step
 * holds what changed and not the whole text, so that a file of thousands
 * of lines keeps as many steps as a line does. */
typedef struct tb_gui_field_step
{
    size_t offset;
    char *removed; /* owned; the bytes the edit took out */
    size_t removed_length;
    char *inserted; /* owned; the bytes it put in */
    size_t inserted_length;
    size_t caret_before;
    size_t anchor_before;
    size_t caret_after;
    size_t anchor_after;
} tb_gui_field_step;

struct tb_gui_field_history
{
    const tb_blocks *blocks;                    /* the field's: where the steps' bytes come from */
    tb_gui_field_step steps[TB_GUI_UNDO_STEPS]; /* the oldest first */
    size_t count;                               /* steps, done and taken back */
    size_t done;                                /* those before it are taken back first */
    size_t bytes;                               /* the steps' bytes, removed and inserted */
    tb_gui_edit_kind last_kind;
    size_t last_caret; /* where the last edit left the caret */
};

static void tb_gui_step_free(struct tb_gui_field_history *history, tb_gui_field_step *step)
{
    history->bytes -= step->removed_length + step->inserted_length;
    tb_blocks_free(history->blocks, step->removed);
    tb_blocks_free(history->blocks, step->inserted);
    *step = TB_LITERAL(tb_gui_field_step){0};
}

/* Release the steps that were taken back: a new edit ends what could be
 * made again. */
static void tb_gui_steps_forget_redo(struct tb_gui_field_history *history)
{
    for (size_t index = history->done; index < history->count; index++)
    {
        tb_gui_step_free(history, &history->steps[index]);
    }
    history->count = history->done;
}

static void tb_gui_steps_drop_oldest(struct tb_gui_field_history *history)
{
    tb_gui_step_free(history, &history->steps[0]);
    memmove(&history->steps[0], &history->steps[1],
            (history->count - 1) * sizeof(history->steps[0]));
    history->count--;
    history->done--;
    history->steps[history->count] = TB_LITERAL(tb_gui_field_step){0};
}

static void tb_gui_field_forget_edits(tb_gui_field *field)
{
    if (field->history == NULL)
    {
        return;
    }
    field->history->done = 0;
    tb_gui_steps_forget_redo(field->history);
    tb_blocks_free(field->blocks, field->history);
    field->history = NULL;
}

static char *tb_gui_bytes_copy(const tb_blocks *blocks, const char *bytes, size_t length)
{
    char *const copy = (char *)tb_blocks_alloc(blocks, length > 0 ? length : 1);

    if (length > 0)
    {
        memcpy(copy, bytes, length);
    }
    return copy;
}

/* What an edit changed: where, and how many bytes went and came. */
typedef struct tb_gui_delta
{
    size_t offset;
    size_t removed;
    size_t inserted;
} tb_gui_delta;

/* What lies between the bytes two texts begin with alike and the bytes
 * they end with alike. Compared a word at a time where there is one, since
 * a long text is compared at every key. */
static tb_gui_delta tb_gui_delta_between(tb_text before, tb_text after)
{
    const size_t shorter = before.length < after.length ? before.length : after.length;
    size_t head = 0;
    size_t tail = 0;

    while (head + sizeof(uint64_t) <= shorter &&
           memcmp(before.bytes + head, after.bytes + head, sizeof(uint64_t)) == 0)
    {
        head += sizeof(uint64_t);
    }
    while (head < shorter && before.bytes[head] == after.bytes[head])
    {
        head++;
    }
    const size_t most = shorter - head;
    while (tail + sizeof(uint64_t) <= most &&
           memcmp(before.bytes + before.length - tail - sizeof(uint64_t),
                  after.bytes + after.length - tail - sizeof(uint64_t), sizeof(uint64_t)) == 0)
    {
        tail += sizeof(uint64_t);
    }
    while (tail < most &&
           before.bytes[before.length - 1 - tail] == after.bytes[after.length - 1 - tail])
    {
        tail++;
    }
    return TB_LITERAL(tb_gui_delta){.offset = head,
                                    .removed = before.length - head - tail,
                                    .inserted = after.length - head - tail};
}

/* The step from one text to another. */
static tb_gui_field_step tb_gui_step_between(const tb_blocks *blocks, tb_text before, tb_text after)
{
    const tb_gui_delta delta = tb_gui_delta_between(before, after);

    return TB_LITERAL(tb_gui_field_step){
        .offset = delta.offset,
        .removed = tb_gui_bytes_copy(blocks, before.bytes + delta.offset, delta.removed),
        .removed_length = delta.removed,
        .inserted = tb_gui_bytes_copy(blocks, after.bytes + delta.offset, delta.inserted),
        .inserted_length = delta.inserted};
}

/* Whether typing or erasing goes on from the last edit: the same kind, from
 * where that left the caret, with nothing selected. A run of typing is one
 * step, begun anew at each word. */
static bool tb_gui_edit_goes_on(const tb_gui_field *field, const tb_gui_field_before *before,
                                tb_gui_edit_kind kind)
{
    const struct tb_gui_field_history *const history = field->history;
    const tb_ui_editor *const editor = &field->editor;

    if (kind == TB_GUI_EDIT_OTHER || history->done == 0 || kind != history->last_kind ||
        before->caret != history->last_caret || before->anchor != before->caret)
    {
        return false;
    }
    /* The step before it must be of the text this edit began with. */
    const tb_gui_field_step *const run = &history->steps[history->done - 1];
    if (run->offset > before->length || run->inserted_length > before->length - run->offset)
    {
        return false;
    }
    if (kind == TB_GUI_EDIT_TYPE && editor->caret > 0)
    {
        const char typed = editor->buffer[editor->caret - 1];
        const char earlier = before->caret > 0 ? before->bytes[before->caret - 1] : ' ';
        const bool begins_word = (typed == ' ' || typed == '\n' || typed == '\t') !=
                                 (earlier == ' ' || earlier == '\n' || earlier == '\t');
        return !begins_word;
    }
    return true;
}

/* The text a step was made from, given the text it left: the step undone
 * on a copy. The caller frees it. */
static char *tb_gui_step_undone(const tb_blocks *blocks, const tb_gui_field_step *step,
                                tb_text after, size_t *length)
{
    const size_t tail = after.length - step->offset - step->inserted_length;
    char *const text =
        (char *)tb_blocks_alloc(blocks, step->offset + step->removed_length + tail + 1);

    memcpy(text, after.bytes, step->offset);
    memcpy(text + step->offset, step->removed, step->removed_length);
    memcpy(text + step->offset + step->removed_length,
           after.bytes + step->offset + step->inserted_length, tail);
    *length = step->offset + step->removed_length + tail;
    text[*length] = '\0';
    return text;
}

/* An edit was taken: keep it as a step, or as part of the step before it
 * when it goes on from that; or move among the steps, when it was one of
 * them taken back or made again. */
static void tb_gui_field_remember(tb_gui_field *field, const tb_gui_field_before *before,
                                  tb_gui_edit_kind kind, tb_gui_edit_from from)
{
    const tb_ui_editor *const editor = &field->editor;
    const tb_text now = tb_text_make(editor->buffer, editor->length);

    if (field->history == NULL)
    {
        field->history = (struct tb_gui_field_history *)tb_blocks_calloc(field->blocks, 1,
                                                                         sizeof(*field->history));
        field->history->blocks = field->blocks;
    }
    struct tb_gui_field_history *const history = field->history;
    if (from == TB_GUI_EDIT_UNDO)
    {
        history->done--;
        history->last_kind = TB_GUI_EDIT_OTHER;
        return;
    }
    if (from == TB_GUI_EDIT_REDO)
    {
        history->done++;
        history->last_kind = TB_GUI_EDIT_OTHER;
        return;
    }
    /* A new edit: what was taken back can no longer be made again. */
    tb_gui_steps_forget_redo(history);
    const bool goes_on = tb_gui_edit_goes_on(field, before, kind);
    history->last_kind = kind;
    if (goes_on)
    {
        /* One step from where the run began to where it is now. */
        tb_gui_field_step *const run = &history->steps[history->done - 1];
        size_t began_length = 0;
        char *const began = tb_gui_step_undone(
            field->blocks, run, tb_text_make(before->bytes, before->length), &began_length);
        tb_gui_field_step whole =
            tb_gui_step_between(field->blocks, tb_text_make(began, began_length), now);

        whole.caret_before = run->caret_before;
        whole.anchor_before = run->anchor_before;
        whole.caret_after = editor->caret;
        whole.anchor_after = editor->anchor;
        tb_blocks_free(field->blocks, began);
        tb_gui_step_free(history, run);
        *run = whole;
        history->bytes += whole.removed_length + whole.inserted_length;
    }
    else
    {
        tb_gui_field_step step =
            tb_gui_step_between(field->blocks, tb_text_make(before->bytes, before->length), now);

        step.caret_before = before->caret;
        step.anchor_before = before->anchor;
        step.caret_after = editor->caret;
        step.anchor_after = editor->anchor;
        while (history->count == TB_GUI_UNDO_STEPS)
        {
            tb_gui_steps_drop_oldest(history);
        }
        TB_ASSERT(history->count < TB_GUI_UNDO_STEPS);
        history->steps[history->count] = step;
        history->count++;
        history->done = history->count;
        history->bytes += step.removed_length + step.inserted_length;
    }
    /* The newest step is kept whatever its size; older ones make room. */
    while (history->count > 1 && history->bytes > TB_GUI_UNDO_BYTES)
    {
        tb_gui_steps_drop_oldest(history);
    }
    history->last_caret = editor->caret;
}

size_t tb_gui_field_undo_count(const tb_gui_field *field)
{
    return field->history != NULL ? field->history->done : 0;
}

size_t tb_gui_field_redo_count(const tb_gui_field *field)
{
    return field->history != NULL ? field->history->count - field->history->done : 0;
}

/* After an edit: validate it, then set it in the variable and say it
 * changed; or put the text back when it is refused. An edit taken is kept
 * as a step to take back. */
static void tb_gui_field_commit_as(tb_widget widget, tb_gui_field *field,
                                   tb_gui_field_before *before, tb_gui_edit_kind kind,
                                   tb_gui_edit_from from)
{
    uint64_t edits_before = 0;
    tb_gui_delta delta = TB_ZERO;
    tb_ui_editor *const editor = &field->editor;
    tb_gui_event validate = TB_ZERO;

    if (!editor->changed)
    {
        goto done;
    }
    editor->changed = false;
    edits_before = field->edits;
    field->edits++;
    field->refused = false;
    validate = tb_gui_event_for(widget, TB_GUI_EVENT_VALIDATE);
    validate.text = editor->buffer;
    (void)tb_gui_send(widget, &validate);
    if (!tb_widget_alive(widget))
    {
        goto done;
    }
    if (field->refused)
    {
        field->refused = false;
        tb_gui_field_reserve(field,
                             before->length > editor->length ? before->length - editor->length : 0);
        memcpy(editor->buffer, before->bytes, before->length + 1);
        editor->length = before->length;
        editor->caret = before->caret;
        editor->anchor = before->anchor;
        field->edits++;
        goto done;
    }
    delta = tb_gui_delta_between(tb_text_make(before->bytes, before->length),
                                 tb_text_make(editor->buffer, editor->length));
    tb_gui_field_edited(field, edits_before, delta.offset, delta.removed, delta.inserted);
    tb_gui_field_remember(field, before, kind, from);
    if (field->deferred)
    {
        field->dirty = true;
        goto done;
    }
    if (tb_var_alive(field->variable))
    {
        (void)tb_gui_var_set_span(field->variable, tb_gui_field_text(field));
        field->synced = tb_var_version(field->variable);
    }
    tb_gui_values_changed(widget, TB_LITERAL(tb_gui_command){0});
done:
    tb_blocks_free(field->blocks, before->bytes);
    *before = TB_LITERAL(tb_gui_field_before){0};
}

static void tb_gui_field_commit(tb_widget widget, tb_gui_field *field, tb_gui_field_before *before,
                                tb_gui_edit_kind kind)
{
    tb_gui_field_commit_as(widget, field, before, kind, TB_GUI_EDIT_NEW);
}

/* Put bytes in place of a range of the text; the caller places the caret. */
static void tb_gui_field_splice(tb_gui_field *field, size_t offset, size_t remove,
                                const char *bytes, size_t length)
{
    tb_ui_editor *const editor = &field->editor;

    TB_ASSERT(offset <= editor->length && remove <= editor->length - offset);
    tb_gui_field_reserve(field, length > remove ? length - remove : 0);
    memmove(editor->buffer + offset + length, editor->buffer + offset + remove,
            editor->length - offset - remove + 1);
    if (length > 0)
    {
        memcpy(editor->buffer + offset, bytes, length);
    }
    editor->length = editor->length - remove + length;
    editor->changed = true;
}

/* Take a step back, or make it again, as an edit: validated, set in the
 * variable, and sent as a change. A step whose text is refused stays where
 * it is among the steps. */
static bool tb_gui_field_step_by(tb_widget widget, tb_gui_field *field, tb_gui_edit_from from)
{
    const struct tb_gui_field_history *const history = field->history;
    const bool back = from == TB_GUI_EDIT_UNDO;

    if (field->read_only || history == NULL || (back && history->done == 0) ||
        (!back && history->done == history->count))
    {
        return false;
    }
    const tb_gui_field_step *const step = &history->steps[back ? history->done - 1 : history->done];
    tb_gui_field_before now = tb_gui_field_keep(field);
    tb_ui_editor *const editor = &field->editor;
    if (step->offset > editor->length ||
        (back ? step->inserted_length : step->removed_length) > editor->length - step->offset)
    {
        /* The text is not the one the step was made of: it is left alone. */
        tb_blocks_free(field->blocks, now.bytes);
        return false;
    }
    if (back)
    {
        tb_gui_field_splice(field, step->offset, step->inserted_length, step->removed,
                            step->removed_length);
        editor->caret = step->caret_before;
        editor->anchor = step->anchor_before;
    }
    else
    {
        tb_gui_field_splice(field, step->offset, step->removed_length, step->inserted,
                            step->inserted_length);
        editor->caret = step->caret_after;
        editor->anchor = step->anchor_after;
    }
    tb_gui_field_commit_as(widget, field, &now, TB_GUI_EDIT_OTHER, from);
    return true;
}

bool tb_gui_field_undo(tb_widget widget, tb_gui_field *field)
{
    return tb_gui_field_step_by(widget, field, TB_GUI_EDIT_UNDO);
}

bool tb_gui_field_redo(tb_widget widget, tb_gui_field *field)
{
    return tb_gui_field_step_by(widget, field, TB_GUI_EDIT_REDO);
}

bool tb_gui_field_edit(tb_widget widget, tb_gui_field *field, size_t begin, size_t end,
                       tb_text text)
{
    tb_ui_editor *const editor = &field->editor;

    if (field->read_only || begin > end || end > editor->length)
    {
        return false;
    }
    tb_gui_field_before before = tb_gui_field_keep(field);
    const size_t length_before = editor->length;
    tb_gui_field_splice(field, begin, end - begin, text.bytes, text.length);
    editor->caret = begin + text.length;
    editor->anchor = editor->caret;
    /* The same text in the same place is no edit. */
    editor->changed = !(length_before == editor->length &&
                        memcmp(before.bytes, editor->buffer, editor->length) == 0);
    tb_gui_field_commit(widget, field, &before, TB_GUI_EDIT_OTHER);
    return true;
}

/* Move a place in a text for text put in place of [begin, end): one after
 * the range moves with the text after it, one within it to its start. */
static size_t tb_gui_field_moved(size_t place, size_t begin, size_t end, size_t inserted)
{
    if (place >= end)
    {
        return place - (end - begin) + inserted;
    }
    if (place > begin)
    {
        return begin;
    }
    return place;
}

bool tb_gui_field_put(tb_gui_field *field, size_t begin, size_t end, tb_text text)
{
    tb_ui_editor *const editor = &field->editor;

    if (begin > end || end > editor->length)
    {
        return false;
    }
    /* What the user could take back was of the text before, as when a
     * program sets the whole of it. */
    tb_gui_field_forget_edits(field);
    const uint64_t edits_before = field->edits;
    tb_gui_field_splice(field, begin, end - begin, text.bytes, text.length);
    editor->changed = false;
    editor->caret = tb_gui_field_moved(editor->caret, begin, end, text.length);
    editor->anchor = tb_gui_field_moved(editor->anchor, begin, end, text.length);
    field->edits++;
    tb_gui_field_edited(field, edits_before, begin, end - begin, text.length);
    field->dirty = false;
    if (tb_var_alive(field->variable))
    {
        (void)tb_gui_var_set_span(field->variable, tb_gui_field_text(field));
        field->synced = tb_var_version(field->variable);
    }
    return true;
}

/* Insert text at the caret, as typing or pasting does. */
static void tb_gui_field_insert_as(tb_widget widget, tb_gui_field *field, tb_text text,
                                   tb_gui_edit_kind kind)
{
    tb_gui_field_before before = {0};

    if (field->read_only)
    {
        return;
    }
    before = tb_gui_field_keep(field);
    tb_gui_field_reserve(field, text.length);
    (void)tb_ui_editor_insert(&field->editor, text);
    tb_gui_field_commit(widget, field, &before, kind);
}

/* Text pasted, or a line broken: a step of its own. */
static void tb_gui_field_insert(tb_widget widget, tb_gui_field *field, tb_text text)
{
    tb_gui_field_insert_as(widget, field, text, TB_GUI_EDIT_OTHER);
}

static void tb_gui_field_erase(tb_widget widget, tb_gui_field *field, bool forward,
                               uint32_t modifiers)
{
    tb_gui_field_before before = {0};

    if (field->read_only)
    {
        return;
    }
    before = tb_gui_field_keep(field);
    tb_ui_editor_erase(&field->editor, forward, modifiers);
    /* A character at a time is a run; a word, or a selection, a step. */
    tb_gui_field_commit(widget, field, &before,
                        tb_ui_editor_shortcut(modifiers) || before.caret != before.anchor
                            ? TB_GUI_EDIT_OTHER
                            : TB_GUI_EDIT_ERASE);
}

/* Copy the selection; cut it too. Nothing is copied from a field that
 * shows something else in place of its text, a password's. */
static void tb_gui_field_copy(tb_widget widget, tb_gui_field *field, bool cut)
{
    const tb_text selection = tb_ui_editor_selection(&field->editor);
    tb_gui_field_before before = {0};

    if (selection.length == 0 || field->show.length > 0)
    {
        return;
    }
    tb_gui_set_clipboard(widget.gui, selection);
    if (!cut || field->read_only)
    {
        return;
    }
    before = tb_gui_field_keep(field);
    (void)tb_ui_editor_delete_selection(&field->editor);
    tb_gui_field_commit(widget, field, &before, TB_GUI_EDIT_OTHER);
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

/* Home or End: of the caret's line, or with Control of the text. */
static size_t tb_gui_field_line_end(const tb_gui_field *field, const tb_gui_field_view *view,
                                    bool end, uint32_t modifiers)
{
    if (!field->editor.multiline || tb_ui_editor_shortcut(modifiers))
    {
        return end ? field->editor.length : 0;
    }
    TB_ASSERT(view->rows != NULL);
    const tb_gui_field_row *const row =
        &view->rows[tb_gui_row_of(view, tb_gui_to_shown(view, field->editor.caret))];
    return tb_gui_from_shown(view, end ? row->end : row->begin);
}

/* Up or Down by a distance in units: the offset at the caret's left there. */
static size_t tb_gui_field_vertical(const tb_gui_field *field, tb_gui_field_view *view,
                                    float distance)
{
    const tb_gui_field_caret caret = tb_gui_caret_at(view, field->editor.caret);
    const float middle = (caret.top + caret.bottom) * 0.5f;

    return tb_gui_hit_at(view, TB_LITERAL(tb_vec2){caret.x, middle + distance});
}

/* Keys that move the caret: whether the key is one. */
static bool tb_gui_field_move_key(tb_gui_field *field, tb_gui_field_view *view, tb_key key,
                                  uint32_t modifiers, tb_canvas_rect rect)
{
    tb_ui_editor *const editor = &field->editor;
    const float line = view->line_height / view->scale;

    if (key == TB_KEY_LEFT || key == TB_KEY_RIGHT)
    {
        tb_ui_editor_arrow(editor, key == TB_KEY_RIGHT, modifiers);
        return true;
    }
    if (key == TB_KEY_HOME || key == TB_KEY_END)
    {
        tb_ui_editor_move(editor, tb_gui_field_line_end(field, view, key == TB_KEY_END, modifiers),
                          modifiers);
        return true;
    }
    if (!editor->multiline)
    {
        return false;
    }
    if (key == TB_KEY_UP || key == TB_KEY_DOWN)
    {
        tb_ui_editor_move(
            editor, tb_gui_field_vertical(field, view, key == TB_KEY_UP ? -line : line), modifiers);
        return true;
    }
    if (key == TB_KEY_PAGE_UP || key == TB_KEY_PAGE_DOWN)
    {
        const float page = fmaxf(rect.height - line, line);
        tb_ui_editor_move(editor,
                          tb_gui_field_vertical(field, view, key == TB_KEY_PAGE_UP ? -page : page),
                          modifiers);
        return true;
    }
    return false;
}

/* Control or Command with A, C, X, or V; with Z to take an edit back, and
 * with Y, or Shift and Z, to make it again. */
static bool tb_gui_field_shortcut(tb_widget widget, tb_gui_field *field, tb_key key,
                                  uint32_t modifiers)
{
    if (key == TB_KEY_Z || key == TB_KEY_Y)
    {
        const bool again = key == TB_KEY_Y || (modifiers & TB_MODIFIER_SHIFT) != 0;
        /* Used even with nothing to take back, so that it never reaches a
         * menu's Undo while the user is in a field. */
        (void)(again ? tb_gui_field_redo(widget, field) : tb_gui_field_undo(widget, field));
        return true;
    }
    if (key == TB_KEY_A)
    {
        tb_ui_editor_select_all(&field->editor);
        return true;
    }
    if (key == TB_KEY_C || key == TB_KEY_X)
    {
        tb_gui_field_copy(widget, field, key == TB_KEY_X);
        return true;
    }
    if (key == TB_KEY_V)
    {
        tb_gui_field_insert(widget, field, tb_gui_clipboard(widget.gui));
        return true;
    }
    return false;
}

/* The most spaces a Tab types, and the most of a line's indent Enter
 * carries to the next. */
#define TB_GUI_MOST_TAB 16
#define TB_GUI_MOST_INDENT 120

/* Enter in a text of several lines: a break, and with it the spaces and
 * tabs the line began with, where the field keeps a line's indent. */
static void tb_gui_field_break_line(tb_widget widget, tb_gui_field *field)
{
    const tb_ui_editor *const editor = &field->editor;
    const size_t caret = editor->caret < editor->anchor ? editor->caret : editor->anchor;
    char text[1 + TB_GUI_MOST_INDENT] = {'\n'};
    size_t length = 1;
    size_t start = caret;

    if (field->auto_indent)
    {
        while (start > 0 && editor->buffer[start - 1] != '\n')
        {
            start--;
        }
        while (start < caret && length <= TB_GUI_MOST_INDENT &&
               (editor->buffer[start] == ' ' || editor->buffer[start] == '\t'))
        {
            text[length] = editor->buffer[start];
            length++;
            start++;
        }
    }
    tb_gui_field_insert(widget, field, tb_text_make(text, length));
}

static bool tb_gui_field_key(tb_widget widget, tb_gui_field *field, const tb_gui_event *event,
                             tb_canvas_rect rect)
{
    tb_gui_field_view view = {0};
    const tb_key key = event->key;
    const uint32_t modifiers = event->modifiers;

    if (key == TB_KEY_BACKSPACE || key == TB_KEY_DELETE)
    {
        tb_gui_field_erase(widget, field, key == TB_KEY_DELETE, modifiers);
        return true;
    }
    if (key == TB_KEY_SPACE && tb_gui_values_plain(event))
    {
        /* The space bar types a space, which comes as text. The key is used
         * here all the same: one that no kind uses is taken for Accept,
         * which is Enter, and would break the line or press a dialog's
         * button at every space typed. */
        return true;
    }
    if (key == TB_KEY_ENTER)
    {
        if (!field->editor.multiline)
        {
            return false;
        }
        tb_gui_field_break_line(widget, field);
        return true;
    }
    if (key == TB_KEY_TAB && field->tab_spaces > 0 && modifiers == 0)
    {
        /* As many spaces as reach the next stop from the caret's column. */
        char spaces[TB_GUI_MOST_TAB] = {0};
        const size_t stop = (size_t)field->tab_spaces;
        size_t column = 0;
        for (size_t at = field->editor.caret; at > 0 && field->editor.buffer[at - 1] != '\n'; at--)
        {
            column++;
        }
        const size_t count = stop - column % stop;
        memset(spaces, ' ', count);
        tb_gui_field_insert(widget, field, tb_text_make(spaces, count));
        return true;
    }
    if (tb_ui_editor_shortcut(modifiers))
    {
        if (tb_gui_field_shortcut(widget, field, key, modifiers))
        {
            return true;
        }
    }
    if (!tb_gui_field_view_of(widget, field, tb_gui_field_text(field), rect, &view))
    {
        return false;
    }
    return tb_gui_field_move_key(field, &view, key, modifiers, rect);
}

/* ---------------------------------------------------------------------------
 * The mouse, and the rest.
 * ------------------------------------------------------------------------- */

static void tb_gui_field_point(tb_widget widget, tb_gui_field *field, tb_vec2 point,
                               uint32_t modifiers, tb_canvas_rect rect)
{
    tb_gui_field_view view = {0};

    if (tb_gui_field_view_of(widget, field, tb_gui_field_text(field), rect, &view))
    {
        tb_ui_editor_move(&field->editor, tb_gui_hit_at(&view, point), modifiers);
    }
}

static bool tb_gui_field_wheel(tb_widget widget, tb_gui_field *field, const tb_gui_event *event,
                               tb_canvas_rect rect)
{
    tb_gui_field_view view = {0};
    const float before = field->scroll.y;

    if (!field->editor.multiline ||
        !tb_gui_field_view_of(widget, field, tb_gui_field_text(field), rect, &view))
    {
        return false;
    }
    const float line = view.line_height / view.scale;
    const float most = fmaxf((float)view.row_count * line - rect.height, 0.0f);
    field->scroll.y =
        fmaxf(fminf(field->scroll.y - event->wheel.y * line * TB_GUI_WHEEL_LINES, most), 0.0f);
    return field->scroll.y != before;
}

bool tb_gui_field_event(tb_widget widget, tb_gui_field *field, const tb_gui_event *event,
                        tb_canvas_rect rect)
{
    bool used = false;

    if (event->kind == TB_GUI_EVENT_VALIDATE)
    {
        if (field->validate.callback != NULL)
        {
            field->validate.callback(event, field->validate.user);
        }
        return true;
    }
    tb_gui_field_sync(field);
    switch (event->kind)
    {
    case TB_GUI_EVENT_FOCUS_IN:
        /* Tab selects a line's whole text; a click then places the caret. */
        if (!field->editor.multiline)
        {
            tb_ui_editor_select_all(&field->editor);
        }
        used = true;
        break;
    case TB_GUI_EVENT_FOCUS_OUT:
        field->dragging = false;
        used = true;
        break;
    case TB_GUI_EVENT_PRESS:
        if (event->button == TB_MOUSE_BUTTON_LEFT)
        {
            tb_gui_field_point(widget, field, event->position, event->modifiers, rect);
            field->dragging = true;
            used = true;
        }
        break;
    case TB_GUI_EVENT_MOTION:
        if (field->dragging)
        {
            tb_gui_field_point(widget, field, event->position, TB_MODIFIER_SHIFT, rect);
            used = true;
        }
        break;
    case TB_GUI_EVENT_RELEASE:
        field->dragging = false;
        break;
    case TB_GUI_EVENT_DOUBLE_CLICK:
        if (event->button == TB_MOUSE_BUTTON_LEFT)
        {
            tb_gui_field_point(widget, field, event->position, 0, rect);
            tb_ui_editor_select_word(&field->editor, field->editor.caret);
            field->dragging = false;
            used = true;
        }
        break;
    case TB_GUI_EVENT_TEXT:
        tb_gui_field_insert_as(widget, field, tb_text_from_cstr(event->text), TB_GUI_EDIT_TYPE);
        used = true;
        break;
    case TB_GUI_EVENT_KEY:
        used = tb_gui_field_key(widget, field, event, rect);
        break;
    case TB_GUI_EVENT_WHEEL:
        return tb_gui_field_wheel(widget, field, event, rect);
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_ENTER:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_LEAVE:
    case TB_GUI_EVENT_DROP:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    if (used && tb_widget_alive(widget))
    {
        field->blink = widget.gui->time;
        tb_gui_field_follow(widget, field, rect);
    }
    return used;
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* The selection on one row. */
static void tb_gui_field_draw_selection(tb_gui_paint *paint, tb_gui_field_view *view, size_t row,
                                        size_t start, size_t end, tb_canvas_rect clip)
{
    TB_ASSERT(view->rows != NULL && row < view->row_count);
    const tb_gui_field_row *const bytes = &view->rows[row];
    const size_t begin = tb_gui_from_shown(view, bytes->begin);
    const size_t finish = tb_gui_from_shown(view, bytes->end);
    const float height = view->line_height / view->scale;
    const float top = (float)row * height + view->origin.y;
    float left = view->origin.x;
    float right = view->origin.x + bytes->width / view->scale;

    if (end < begin || start > finish || (start == end))
    {
        return;
    }
    if (start >= begin)
    {
        left = tb_gui_row_x(view, row, tb_gui_to_shown(view, start));
    }
    if (end <= finish)
    {
        right = tb_gui_row_x(view, row, tb_gui_to_shown(view, end));
    }
    if (right <= left)
    {
        return;
    }
    tb_gui_paint_fill(
        paint,
        tb_ui_rect_intersect(TB_LITERAL(tb_canvas_rect){left, top, right - left, height}, clip),
        0.0f, tb_style_color(tb_style_of(paint->widget), TB_GUI_FIELD_SELECTION));
}

/* The ranges of the text in view that the field's highlighter colors, in
 * the frame's arena: in order, apart, and within the range asked for. */
static size_t tb_gui_field_spans(tb_widget widget, const tb_gui_field *field, tb_text text,
                                 size_t begin, size_t end, tb_text_box_span **spans)
{
    if (field->highlighter == NULL || end <= begin)
    {
        return 0;
    }
    tb_text_box_span *const asked = (tb_text_box_span *)tb_arena_alloc(
        widget.gui->arena, TB_GUI_FIELD_SPANS * sizeof(*asked), TB_ALIGN_OF(tb_text_box_span));
    size_t count = field->highlighter(widget, text, begin, end, asked, TB_GUI_FIELD_SPANS,
                                      field->highlighter_user);
    size_t kept = 0;
    size_t reached = begin;

    count = count < TB_GUI_FIELD_SPANS ? count : TB_GUI_FIELD_SPANS;
    for (size_t index = 0; index < count; index++)
    {
        tb_text_box_span span = asked[index];
        span.begin = span.begin < reached ? reached : span.begin;
        span.end = span.end > end ? end : span.end;
        if (span.begin < span.end)
        {
            asked[kept] = span;
            kept++;
            reached = span.end;
        }
    }
    *spans = asked;
    return kept;
}

/* Draw the rows of a text of several lines that are seen, each as runs of
 * one color: its own, or a color its highlighter gave a range. A row out
 * of sight costs nothing, so a long text costs what its window does. */
static void tb_gui_field_draw_rows(tb_widget widget, const tb_gui_field *field, tb_gui_paint *paint,
                                   tb_gui_field_view *view, tb_canvas_rect clip,
                                   const tb_ui_text_run *run, tb_vec4 color)
{
    tb_gui *const gui = widget.gui;
    const float row_height = view->line_height / view->scale;
    tb_text_box_span *spans = NULL;
    size_t first = 0;
    size_t last = 0;
    size_t span = 0;

    if (!tb_gui_rows_seen(view, clip, &first, &last))
    {
        return;
    }
    const size_t count = view->show.length == 0 ? tb_gui_field_spans(widget, field, view->text,
                                                                     view->rows[first].begin,
                                                                     view->rows[last].end, &spans)
                                                : 0;
    for (size_t row = first; row <= last; row++)
    {
        const tb_gui_field_row *const bytes = &view->rows[row];
        const float top = (float)row * row_height + view->origin.y;
        const float right = view->origin.x + bytes->width / view->scale;
        size_t at = bytes->begin;

        while (at < bytes->end)
        {
            tb_vec4 ink = color;
            size_t until = bytes->end;

            while (span < count && spans[span].end <= at)
            {
                span++;
            }
            if (span < count && spans[span].begin <= at)
            {
                ink = spans[span].color;
                until = spans[span].end < until ? spans[span].end : until;
            }
            else if (span < count && spans[span].begin < until)
            {
                until = spans[span].begin;
            }
            /* A row in one color is drawn from its left with no more asked
             * of it; only a row in several is laid out, for where each of
             * its runs begins. */
            const float left = at == bytes->begin ? view->origin.x : tb_gui_row_x(view, row, at);
            const float end_x = until == bytes->end ? right : tb_gui_row_x(view, row, until);
            const tb_vec2 size = {fmaxf(end_x - left, 1.0f), row_height};
            tb_ui_paint_text_sized(&gui->paint, paint->layer, clip, run,
                                   tb_text_make(view->shown.bytes + at, until - at),
                                   TB_LITERAL(tb_vec2){left, top}, size, ink,
                                   (tb_ui_id)widget.index + 1u);
            at = until;
        }
    }
}

void tb_gui_field_draw(tb_widget widget, const tb_gui_field *field, tb_gui_paint *paint,
                       tb_canvas_rect rect, tb_text text)
{
    tb_gui *const gui = widget.gui;
    const uint32_t state = tb_widget_state(widget);
    const bool focused = (state & TB_WIDGET_FOCUSED) != 0;
    const tb_style *const style = tb_style_shown(widget, state);
    const tb_canvas_rect clip = tb_ui_rect_intersect(paint->clip, rect);
    const tb_gui_resolved_font resolved =
        tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO);
    tb_gui_field_view view = {0};

    if (!tb_gui_field_view_of(widget, field, text, rect, &view))
    {
        return;
    }
    if (text.length == 0 && field->placeholder.length > 0)
    {
        const tb_gui_text_block placeholder = {.text = tb_gui_string_text(&field->placeholder),
                                               .anchor = field->editor.multiline ? TB_GUI_ANCHOR_NW
                                                                                 : TB_GUI_ANCHOR_W};
        tb_gui_paint_text(paint, &placeholder, rect,
                          tb_style_color(style, TB_GUI_FIELD_PLACEHOLDER));
    }
    const size_t caret = field->editor.caret < text.length ? field->editor.caret : text.length;
    const size_t anchor = field->editor.anchor < text.length ? field->editor.anchor : text.length;
    if ((focused || field->keep_selection) && caret != anchor)
    {
        const size_t start = caret < anchor ? caret : anchor;
        const size_t end = caret < anchor ? anchor : caret;
        size_t first = 0;
        size_t last = 0;
        if (tb_gui_rows_seen(&view, clip, &first, &last))
        {
            for (size_t line = first; line <= last; line++)
            {
                tb_gui_field_draw_selection(paint, &view, line, start, end, clip);
            }
        }
    }
    if (view.shown.length > 0 && field->editor.multiline)
    {
        const tb_ui_text_run run = {.font = resolved.font, .size = resolved.size};
        tb_gui_field_draw_rows(widget, field, paint, &view, clip, &run, style->text_color);
    }
    else if (view.shown.length > 0)
    {
        const tb_ui_text_run run = {.font = resolved.font, .size = resolved.size};
        tb_ui_paint_text_sized(&gui->paint, paint->layer, clip, &run, view.shown, view.origin,
                               tb_gui_measure_run(gui, &run, view.shown), style->text_color,
                               (tb_ui_id)widget.index + 1u);
    }
    if (focused && fmod(gui->time - field->blink, 2.0 * TB_GUI_CARET_BLINK) < TB_GUI_CARET_BLINK)
    {
        const tb_gui_field_caret at = tb_gui_caret_at(&view, caret);
        tb_gui_paint_fill(
            paint,
            tb_ui_rect_intersect(TB_LITERAL(tb_canvas_rect){at.x, at.top, 1.0f, at.bottom - at.top},
                                 clip),
            0.0f, tb_style_color(style, TB_GUI_FIELD_CARET));
    }
}

tb_text tb_gui_field_shown_text(const tb_gui_field *field)
{
    const uint64_t version = tb_var_version(field->variable);

    if (version != 0 && version != field->synced)
    {
        return tb_var_get_text(field->variable);
    }
    return tb_gui_field_text(field);
}
