/* The editing primitives' benchmarks (docs/editing.md, library benchmark T):
 * what a keystroke costs, from the key to the edit, in buffers of one line,
 * 64 KiB and 1 MiB, and from a terminal's bytes to the line drawn again;
 * what searching a history of 10 000 and 100 000 entries costs, beside the C
 * library's strstr over the same lines; what matching and ranking 1000,
 * 10 000 and 100 000 candidates costs, by prefix and by subsequence; and
 * what resolving a key in Emacs's keymap costs. */
#include "tb_bench.h"

#include "badger/completion.h"
#include "badger/edit_actions.h"
#include "badger/fmt.h"
#include "badger/line_editor.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/text_builder.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Keys one run of a keystroke case presses. */
#define EDIT_KEYS ((size_t)2000)
/* Keys fed to the line editor for one entry. */
#define EDIT_LINE_KEYS ((size_t)200)
/* Keys one run of the keymap case resolves. */
#define EDIT_KEYMAP_KEYS ((size_t)10000)

/* ---------------------------------------------------------------------------
 * Keystrokes.
 * ------------------------------------------------------------------------- */

typedef struct edit_keys
{
    tb_edit_buffer *buffer;
    tb_keymap *keymap;
    tb_edit_context *context;
    tb_keymap_state state;
    size_t size; /* Bytes of text the buffer holds before a run. */
    size_t keys; /* Pairs of keys a run presses. */
} edit_keys;

/* Lines of 80 bytes, the last cut to fit. */
static void fill_lines(tb_text_builder *text, size_t size)
{
    static const char line[] =
        "    puts(\"the quick brown fox jumps over the lazy dog\", 42) # ok\n";
    while (text->length + sizeof(line) - 1u <= size)
    {
        tb_text_builder_append(text, TB_TEXT(line));
    }
    while (text->length < size)
    {
        tb_text_builder_append_byte(text, 'x');
    }
}

static void keys_setup(void *context)
{
    edit_keys *keys = (edit_keys *)context;
    tb_text_builder text = TB_TEXT_BUILDER_INIT;
    fill_lines(&text, keys->size);
    tb_edit_context_reset(keys->context);
    (void)tb_edit_buffer_set_text(keys->buffer, tb_text_builder_text(&text));
    tb_text_builder_release(&text);
    size_t middle = keys->size / 2u;
    while (!tb_edit_buffer_is_boundary(keys->buffer, middle))
    {
        middle--;
    }
    tb_edit_buffer_set_cursor(keys->buffer, middle);
    keys->state = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
}

/* A character typed and Backspace pressed, in the middle of the text, each
 * resolved by the keymap and done by the edit context, and the change taken
 * as a front end takes it before it draws. */
static void keys_run(void *context)
{
    edit_keys *keys = (edit_keys *)context;
    const tb_keystroke letter = TB_KEYSTROKE_CHAR('x', 0);
    const tb_keystroke backspace = TB_KEYSTROKE_KEY(TB_KEYSTROKE_BACKSPACE, 0);
    uint64_t changed = 0;
    for (size_t index = 0; index < keys->keys; index++)
    {
        tb_edit_change change = {0};
        (void)tb_edit_context_key(keys->context, keys->keymap, &keys->state, &letter);
        tb_edit_buffer_take_change(keys->buffer, &change);
        changed += change.new_end - change.begin;
        (void)tb_edit_context_key(keys->context, keys->keymap, &keys->state, &backspace);
        tb_edit_buffer_take_change(keys->buffer, &change);
        changed += change.old_end - change.begin;
    }
    tb_bench_keep(changed);
}

static void measure_keystrokes(tb_bench *bench)
{
    static const size_t sizes[] = {64, 65536, (size_t)1 << 20};
    static const char *const names[] = {
        "a keystroke in a line of 64 B",
        "a keystroke in a buffer of 64 KiB",
        "a keystroke in a buffer of 1 MiB",
    };
    edit_keys keys = {0};
    tb_edit_buffer_create(NULL, &keys.buffer);
    tb_keymap_create(NULL, &keys.keymap);
    tb_edit_actions_bind_emacs(keys.keymap);
    tb_edit_context_create(TB_TEMPORARY(tb_edit_context_options, .buffer = keys.buffer),
                           &keys.context);
    keys.keys = tb_bench_size(bench, EDIT_KEYS);
    for (size_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index++)
    {
        keys.size = tb_bench_size(bench, sizes[index]);
        const tb_bench_case cases[] = {
            {.name = names[index],
             .variant = "badger",
             .operations = (double)(keys.keys * 2u),
             .setup = keys_setup,
             .run = keys_run,
             .context = &keys},
        };
        tb_bench_measure(bench, "edit", cases, 1);
    }
    tb_edit_context_destroy(keys.context);
    tb_keymap_destroy(keys.keymap);
    tb_edit_buffer_destroy(keys.buffer);
}

/* A whole entry read by the line editor from a virtual terminal: each key
 * decoded, resolved, done, and the line drawn again. */
typedef struct edit_line
{
    tb_terminal *terminal;
    tb_line_editor *editor;
    char keys[EDIT_LINE_KEYS + 1u];
    size_t count;
} edit_line;

static void line_setup(void *context)
{
    edit_line *line = (edit_line *)context;
    tb_terminal_clear_output(line->terminal);
    tb_terminal_feed(line->terminal, line->keys, line->count);
}

static void line_run(void *context)
{
    edit_line *line = (edit_line *)context;
    const char *entry = NULL;
    size_t length = 0;
    (void)tb_line_editor_read(line->editor, line->terminal, "> ", &entry, &length, NULL);
    tb_bench_keep(length);
}

static void measure_line_editor(tb_bench *bench)
{
    edit_line line = {0};
    tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 80, 24};
    tb_terminal_open_virtual(&options, &line.terminal);
    tb_line_editor_create(TB_TEMPORARY(tb_line_editor_options, .manual_history = true),
                          &line.editor);
    const size_t typed = tb_bench_size(bench, EDIT_LINE_KEYS);
    for (size_t index = 0; index < typed; index++)
    {
        line.keys[index] = (char)('a' + index % 26u);
    }
    line.keys[typed] = '\r';
    line.count = typed + 1u;
    const tb_bench_case cases[] = {
        {.name = "a key from a terminal to the line drawn again",
         .variant = "line editor",
         .operations = (double)line.count,
         .setup = line_setup,
         .run = line_run,
         .context = &line},
    };
    tb_bench_measure(bench, "edit", cases, 1);
    tb_line_editor_destroy(line.editor);
    tb_terminal_close(line.terminal);
}

/* ---------------------------------------------------------------------------
 * The history.
 * ------------------------------------------------------------------------- */

typedef struct edit_history
{
    tb_line_history *history;
    tb_line_search *search;
    char **lines; /* The same entries as C strings, for the C library. */
    size_t count;
} edit_history;

/* The oldest entry is the only one that holds the query, so every search
 * looks at every entry. */
static const char edit_query[] = "oldest-only";

static void history_find(void *context)
{
    const edit_history *history = (const edit_history *)context;
    size_t offset = 0;
    const size_t found =
        tb_line_history_find(history->history, TB_TEXT(edit_query), history->count,
                             TB_LINE_HISTORY_OLDER, TB_LINE_HISTORY_SUBSTRING, &offset);
    tb_bench_keep(found + offset);
}

static void history_strstr(void *context)
{
    const edit_history *history = (const edit_history *)context;
    size_t found = SIZE_MAX;
    for (size_t index = history->count; index > 0; index--)
    {
        if (strstr(history->lines[index - 1u], edit_query) != NULL)
        {
            found = index - 1u;
            break;
        }
    }
    tb_bench_keep(found);
}

/* Ctrl+R and the query typed a character at a time. */
static void history_incremental(void *context)
{
    const edit_history *history = (const edit_history *)context;
    tb_line_search_start(history->search, history->history, TB_LINE_HISTORY_OLDER);
    for (size_t index = 0; index < sizeof(edit_query) - 1u; index++)
    {
        (void)tb_line_search_type(history->search, history->history,
                                  tb_text_make(edit_query + index, 1));
    }
    tb_bench_keep(tb_line_search_index(history->search));
}

static void measure_history(tb_bench *bench, size_t full_count, const char *find_name,
                            const char *search_name)
{
    edit_history history = {0};
    history.count = tb_bench_size(bench, full_count);
    tb_line_history_create(TB_TEMPORARY(tb_line_history_options, .capacity = history.count),
                           &history.history);
    tb_line_search_create(NULL, &history.search);
    history.lines = (char **)tb_calloc(history.count, sizeof(char *));
    for (size_t index = 0; index < history.count; index++)
    {
        history.lines[index] =
            index == 0 ? tb_fmt_string(NULL, "%s entry", edit_query)
                       : tb_fmt_string(NULL, "puts(items.select { |item| item.id == %zu })", index);
        (void)tb_line_history_add(history.history, tb_text_from_cstr(history.lines[index]), index);
    }
    const tb_bench_case finds[] = {
        {.name = find_name,
         .variant = "strstr",
         .operations = (double)history.count,
         .run = history_strstr,
         .context = &history},
        {.name = find_name,
         .variant = "badger",
         .operations = (double)history.count,
         .run = history_find,
         .context = &history},
    };
    tb_bench_compare(bench, "edit", finds, 2, 0);
    const tb_bench_case searches[] = {
        {.name = search_name,
         .variant = "badger",
         .operations = (double)history.count,
         .run = history_incremental,
         .context = &history},
    };
    tb_bench_measure(bench, "edit", searches, 1);
    for (size_t index = 0; index < history.count; index++)
    {
        tb_str_free(NULL, history.lines[index]);
    }
    tb_free(history.lines);
    tb_line_search_destroy(history.search);
    tb_line_history_destroy(history.history);
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

typedef struct edit_completion
{
    tb_completion *completion;
    char **names;
    size_t count;
    const char *word;
} edit_completion;

static void give_names(tb_completion *completion, const tb_completion_request *request, void *user)
{
    const edit_completion *names = (const edit_completion *)user;
    (void)request;
    for (size_t index = 0; index < names->count; index++)
    {
        tb_completion_candidate candidate = TB_ZERO;
        candidate.text = tb_text_from_cstr(names->names[index]);
        (void)tb_completion_add(completion, &candidate);
    }
}

static void completion_run(void *context)
{
    edit_completion *names = (edit_completion *)context;
    const tb_text word = tb_text_from_cstr(names->word);
    tb_bench_keep(tb_completion_begin(names->completion, word, word.length));
}

static void measure_completion(tb_bench *bench, size_t full_count, tb_completion_matching matching,
                               const char *word, const char *name)
{
    static const char *const stems[] = {
        "each",     "each_with_index", "select",  "reject",   "map",
        "flat_map", "reduce",          "sort_by", "group_by", "first"};
    edit_completion names = {0};
    names.count = tb_bench_size(bench, full_count);
    names.word = word;
    names.names = (char **)tb_calloc(names.count, sizeof(char *));
    for (size_t index = 0; index < names.count; index++)
    {
        names.names[index] = tb_fmt_string(NULL, "%s_%zu", stems[index % 10u], index);
    }
    tb_completion_create(TB_TEMPORARY(tb_completion_options, .matching = matching),
                         &names.completion);
    (void)tb_completion_add_source(names.completion,
                                   TB_TEMPORARY(tb_completion_source, .name = "names",
                                                .function = give_names, .user = &names));
    const tb_bench_case cases[] = {
        {.name = name,
         .variant = "badger",
         .operations = (double)names.count,
         .run = completion_run,
         .context = &names},
    };
    tb_bench_measure(bench, "edit", cases, 1);
    tb_completion_destroy(names.completion);
    for (size_t index = 0; index < names.count; index++)
    {
        tb_str_free(NULL, names.names[index]);
    }
    tb_free(names.names);
}

/* ---------------------------------------------------------------------------
 * The keymap.
 * ------------------------------------------------------------------------- */

typedef struct edit_keymap
{
    tb_keymap *keymap;
    tb_keystroke keys[8];
    size_t count;
} edit_keymap;

static void keymap_run(void *context)
{
    const edit_keymap *map = (const edit_keymap *)context;
    tb_keymap_state state = TB_KEYMAP_STATE_INIT;
    uint64_t bound = 0;
    for (size_t index = 0; index < map->count; index++)
    {
        tb_keymap_match match = TB_ZERO;
        const tb_keymap_outcome outcome =
            tb_keymap_feed(map->keymap, &state, &map->keys[index % 8u], &match);
        bound += outcome == TB_KEYMAP_BOUND ? 1u : 0u;
    }
    tb_bench_keep(bound);
}

static void measure_keymap(tb_bench *bench)
{
    edit_keymap map = {0};
    tb_keymap_create(NULL, &map.keymap);
    tb_edit_actions_bind_emacs(map.keymap);
    size_t count = 0;
    /* Bound keys, a sequence of two, and characters bound to nothing. */
    (void)tb_keystroke_parse(TB_TEXT("C-a M-f a C-x C-u Left b Tab"), map.keys, 8, &count, NULL);
    map.count = tb_bench_size(bench, EDIT_KEYMAP_KEYS);
    const tb_bench_case cases[] = {
        {.name = "a key resolved in Emacs's keymap",
         .variant = "badger",
         .operations = (double)map.count,
         .run = keymap_run,
         .context = &map},
    };
    tb_bench_measure(bench, "edit", cases, 1);
    tb_keymap_destroy(map.keymap);
}

void tb_bench_edit(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "edit"))
    {
        return;
    }
    measure_keystrokes(bench);
    measure_line_editor(bench);
    measure_history(bench, 10000, "find in a history of 10 000 (per entry)",
                    "an incremental search of 10 000 (per entry)");
    measure_history(bench, 100000, "find in a history of 100 000 (per entry)",
                    "an incremental search of 100 000 (per entry)");
    measure_completion(bench, 1000, TB_COMPLETION_PREFIX, "sel",
                       "complete a prefix of 1000 candidates (per candidate)");
    measure_completion(bench, 10000, TB_COMPLETION_PREFIX, "sel",
                       "complete a prefix of 10 000 candidates (per candidate)");
    measure_completion(bench, 100000, TB_COMPLETION_PREFIX, "sel",
                       "complete a prefix of 100 000 candidates (per candidate)");
    measure_completion(bench, 10000, TB_COMPLETION_SUBSEQUENCE, "ewi",
                       "complete a subsequence of 10 000 candidates (per candidate)");
    measure_keymap(bench);
}
