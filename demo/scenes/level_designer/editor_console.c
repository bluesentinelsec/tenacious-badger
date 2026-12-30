/* The editor's console: the log in a table, which draws the lines in view
 * and makes no widget for any of them; a check for each severity and a
 * search field that filter it; and a command line that remembers what was
 * typed and completes a command's name. */
#include "level_editor_internal.h"

#include <string.h>

/* Units the columns of the time and the severity are wide. */
#define CONSOLE_TIME_WIDTH 64.0f
#define CONSOLE_SEVERITY_WIDTH 76.0f
#define CONSOLE_MESSAGE_WIDTH 640.0f
/* The most lines one command writes to the log. */
#define CONSOLE_MOST_WRITTEN 200000u

enum
{
    CONSOLE_COLUMN_TIME,
    CONSOLE_COLUMN_SEVERITY,
    CONSOLE_COLUMN_MESSAGE
};

/* ---------------------------------------------------------------------------
 * The table's source: the log's lines.
 * ------------------------------------------------------------------------- */

static size_t console_count(void *user)
{
    const level_editor *const editor = (const level_editor *)user;

    return editor->console.line_count;
}

static tb_text console_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    const level_editor *const editor = (const level_editor *)user;
    const level_console *const console = &editor->console;

    if (row >= console->line_count)
    {
        return tb_text_make("", 0);
    }
    if (column == CONSOLE_COLUMN_TIME)
    {
        return tb_text_make(buffer,
                            tb_fmt_buffer(buffer, capacity, "%.2f", console->lines[row].time));
    }
    if (column == CONSOLE_COLUMN_SEVERITY)
    {
        return tb_text_from_cstr(level_severity_name((level_severity)console->lines[row].severity));
    }
    return level_console_text(console, row);
}

/* A line's color: by its severity, and the theme's own for information. */
static bool console_color(void *user, size_t row, size_t column, tb_vec4 *color)
{
    const level_editor *const editor = (const level_editor *)user;
    const level_console *const console = &editor->console;

    (void)column;
    if (row >= console->line_count)
    {
        return false;
    }
    switch ((level_severity)console->lines[row].severity)
    {
    case LEVEL_LOG_DEBUG:
        *color = editor_color(editor, TB_UI_COLOR_TEXT_DIM);
        return true;
    case LEVEL_LOG_WARNING:
        *color = TB_LITERAL(tb_vec4){0.95f, 0.70f, 0.20f, 1.0f};
        return true;
    case LEVEL_LOG_ERROR:
        *color = TB_LITERAL(tb_vec4){0.96f, 0.36f, 0.33f, 1.0f};
        return true;
    case LEVEL_LOG_COMMAND:
        *color = editor_color(editor, TB_UI_COLOR_ACCENT);
        return true;
    case LEVEL_LOG_INFO:
    case LEVEL_SEVERITY_COUNT:
        break;
    }
    return false;
}

/* The severities the checks show. A command typed is always shown. */
static uint32_t console_mask(const level_editor *editor)
{
    uint32_t mask = 1u << LEVEL_LOG_COMMAND;

    for (size_t severity = 0; severity < LEVEL_LOG_COMMAND; severity++)
    {
        mask |= tb_var_get_bool(editor->console_show[severity]) ? 1u << severity : 0u;
    }
    return mask;
}

static bool console_filter(void *user, size_t row)
{
    const level_editor *const editor = (const level_editor *)user;

    return level_console_shows(&editor->console, row, console_mask(editor),
                               tb_var_get_text(editor->console_search));
}

/* Show the log again: after a line is added, or the filter changed. The
 * table follows the newest line, unless the user has chosen one to read. */
static void console_refresh(level_editor *editor)
{
    const tb_widget table = editor->widgets.console_table;

    editor->console_shown = editor->console.revision;
    (void)tb_table_view_refresh(table);
    const size_t rows = tb_table_view_row_count(table);
    if (rows > 0 && tb_table_view_selection(table, NULL, 0) == 0)
    {
        (void)tb_table_view_see(table, tb_table_view_row_at(table, rows - 1u));
    }
}

void editor_console_tick(level_editor *editor)
{
    if (editor->console_shown != editor->console.revision)
    {
        console_refresh(editor);
    }
}

static void console_on_filter(tb_var var, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)var;
    /* Shown again at the next update. */
    editor->console_shown = editor->console.revision - 1u;
}

/* ---------------------------------------------------------------------------
 * The commands.
 * ------------------------------------------------------------------------- */

static void console_run_help(void *user, const tb_text *words, size_t count);

static void console_say(level_editor *editor, level_severity severity, const char *text)
{
    level_console_log(&editor->console, severity, editor->seconds, text);
}

/* A whole number from a word; `otherwise` when it is none. */
static size_t console_number(tb_text word, size_t otherwise)
{
    size_t value = 0;

    if (word.length == 0 || word.length > 9)
    {
        return otherwise;
    }
    for (size_t at = 0; at < word.length; at++)
    {
        if (word.bytes[at] < '0' || word.bytes[at] > '9')
        {
            return otherwise;
        }
        value = value * 10u + (size_t)(word.bytes[at] - '0');
    }
    return value;
}

static void console_run_clear(void *user, const tb_text *words, size_t count)
{
    level_editor *const editor = (level_editor *)user;

    (void)words;
    (void)count;
    level_console_clear(&editor->console);
}

static void console_run_add(void *user, const tb_text *words, size_t count)
{
    level_editor *const editor = (level_editor *)user;

    for (size_t kind = 0; count > 1 && kind < LEVEL_KIND_COUNT; kind++)
    {
        const char *const name = level_kind_name((level_kind)kind);
        /* By its name, whatever the case of its first letter. */
        if (words[1].length == tb_str_length(name) &&
            (words[1].bytes[0] | 0x20) == (name[0] | 0x20) &&
            memcmp(words[1].bytes + 1, name + 1, words[1].length - 1u) == 0)
        {
            editor_add(editor, (level_kind)kind, editor->target.x, editor->target.z);
            return;
        }
    }
    console_say(editor, LEVEL_LOG_ERROR,
                "add what? One of: player, enemy, pickup, finish, crate, group.");
}

static void console_run_select(void *user, const tb_text *words, size_t count)
{
    level_editor *const editor = (level_editor *)user;
    const level_world *const world = &editor->world;
    char line[LEVEL_CONSOLE_LINE] = {0};

    /* The actor whose name the words are, with the spaces between them. */
    for (size_t index = 0; count > 1 && index < world->actor_count; index++)
    {
        const tb_text name = tb_text_from_cstr(world->actors[index].name);
        const size_t length =
            (size_t)(words[count - 1u].bytes + words[count - 1u].length - words[1].bytes);
        if (tb_text_equal(name, tb_text_make(words[1].bytes, length)))
        {
            editor_select_only(editor, world->actors[index].id);
            (void)tb_fmt_buffer(line, sizeof(line), "Selected %s.", world->actors[index].name);
            console_say(editor, LEVEL_LOG_INFO, line);
            return;
        }
    }
    console_say(editor, LEVEL_LOG_ERROR, "No actor has that name.");
}

static void console_run_delete(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    level_editor_delete((level_editor *)user);
}

static void console_run_duplicate(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    level_editor_duplicate((level_editor *)user);
}

static void console_run_undo(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    level_editor_undo((level_editor *)user);
}

static void console_run_redo(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    level_editor_redo((level_editor *)user);
}

static void console_run_play(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    level_editor_toggle_play((level_editor *)user);
}

static void console_run_new(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    (void)level_editor_new((level_editor *)user);
}

static void console_run_save(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    (void)level_editor_save((level_editor *)user);
}

static void console_run_open(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    (void)level_editor_open((level_editor *)user);
}

static void console_run_frame(void *user, const tb_text *words, size_t count)
{
    (void)words;
    (void)count;
    editor_frame_selection((level_editor *)user);
}

/* Write many lines, to see that the log holds them. */
static void console_run_log(void *user, const tb_text *words, size_t count)
{
    static const char *const said[] = {"Streamed a chunk of the level", "Baked a light probe",
                                       "A texture is larger than its budget",
                                       "A shader failed to compile"};
    level_editor *const editor = (level_editor *)user;
    const size_t asked = count > 1 ? console_number(words[1], 0) : 1000u;
    const size_t lines = asked < CONSOLE_MOST_WRITTEN ? asked : CONSOLE_MOST_WRITTEN;
    char line[LEVEL_CONSOLE_LINE] = {0};

    for (size_t index = 0; index < lines; index++)
    {
        /* Mostly information, some warnings, a few errors. */
        const level_severity severity = index % 97u == 96u   ? LEVEL_LOG_ERROR
                                        : index % 13u == 12u ? LEVEL_LOG_WARNING
                                        : index % 5u == 4u   ? LEVEL_LOG_DEBUG
                                                             : LEVEL_LOG_INFO;
        (void)tb_fmt_buffer(line, sizeof(line), "%s (%u)", said[severity], (unsigned)index + 1u);
        console_say(editor, severity, line);
    }
    (void)tb_fmt_buffer(line, sizeof(line), "Wrote %u lines.", (unsigned)lines);
    console_say(editor, LEVEL_LOG_INFO, line);
}

/* Replace the level's actors with generated ones, to see a long hierarchy. */
static void console_run_generate(void *user, const tb_text *words, size_t count)
{
    level_editor *const editor = (level_editor *)user;
    const size_t asked = count > 1 ? console_number(words[1], 0) : 1000u;
    char line[LEVEL_CONSOLE_LINE] = {0};

    if (editor->world.playing)
    {
        return;
    }
    level_generate(&editor->world, asked < 12000u ? asked : 12000u, 25);
    /* The level is another: nothing of the last is taken back. */
    level_edit_reset(&editor->edit);
    editor_select_only(editor, 0);
    (void)tb_fmt_buffer(line, sizeof(line), "Generated %u actors.",
                        (unsigned)editor->world.actor_count);
    console_say(editor, LEVEL_LOG_INFO, line);
}

static const level_command console_commands[] = {
    {"help", "help", "List the commands.", console_run_help},
    {"clear", "clear", "Clear the log.", console_run_clear},
    {"add", "add <kind>", "Add an actor where the camera looks.", console_run_add},
    {"select", "select <name>", "Choose an actor by its name.", console_run_select},
    {"delete", "delete", "Delete what is chosen.", console_run_delete},
    {"duplicate", "duplicate", "Copy what is chosen.", console_run_duplicate},
    {"undo", "undo", "Take back the last step.", console_run_undo},
    {"redo", "redo", "Make it again.", console_run_redo},
    {"play", "play", "Play the level, or stop.", console_run_play},
    {"frame", "frame", "Look at what is chosen.", console_run_frame},
    {"new", "new", "A new level.", console_run_new},
    {"save", "save", "Save the level.", console_run_save},
    {"open", "open", "Open the level saved.", console_run_open},
    {"log", "log <count>", "Write lines to the log.", console_run_log},
    {"generate", "generate <count>", "Replace the actors with generated ones.",
     console_run_generate},
};
static const size_t console_command_count = EDITOR_COUNT_OF(console_commands);

static void console_run_help(void *user, const tb_text *words, size_t count)
{
    level_editor *const editor = (level_editor *)user;
    char line[LEVEL_CONSOLE_LINE] = {0};

    (void)words;
    (void)count;
    for (size_t index = 0; index < console_command_count; index++)
    {
        (void)tb_fmt_buffer(line, sizeof(line), "%s: %s", console_commands[index].usage,
                            console_commands[index].help);
        console_say(editor, LEVEL_LOG_INFO, line);
    }
}

bool level_editor_run(level_editor *editor, const char *command)
{
    return level_console_run(&editor->console, console_commands, console_command_count, command,
                             editor->seconds, editor);
}

/* ---------------------------------------------------------------------------
 * The command line.
 * ------------------------------------------------------------------------- */

/* Put text in the command line, with the caret after it. */
static void console_type(level_editor *editor, const char *text)
{
    const size_t length = tb_str_length(text);

    (void)tb_var_set_text(editor->console_command, text);
    (void)tb_widget_select(editor->widgets.console_entry, length, length);
}

/* The command line's keys: Enter runs what is typed, Up and Down recall
 * the commands typed before, and Tab completes the command's name, each
 * Tab the next that fits. */
static void console_on_key(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    char typed[LEVEL_CONSOLE_LINE] = {0};
    const tb_text text = tb_var_get_text(editor->console_command);

    (void)tb_fmt_buffer(typed, sizeof(typed), "%.*s", (int)text.length, text.bytes);
    if (event->key == TB_KEY_ENTER)
    {
        editor->completed = false;
        (void)level_editor_run(editor, typed);
        console_type(editor, "");
        tb_gui_accept_event(event);
    }
    else if (event->key == TB_KEY_UP || event->key == TB_KEY_DOWN)
    {
        const char *const recalled =
            level_console_recall(&editor->console, event->key == TB_KEY_UP);
        editor->completed = false;
        if (recalled != NULL)
        {
            console_type(editor, recalled);
        }
        tb_gui_accept_event(event);
    }
    else if (event->key == TB_KEY_TAB)
    {
        /* The first Tab keeps what was typed, to complete from again. */
        if (!editor->completed)
        {
            (void)tb_fmt_buffer(editor->completing, sizeof(editor->completing), "%s", typed);
        }
        const char *const name = level_console_complete(
            console_commands, console_command_count, tb_text_from_cstr(editor->completing), text);
        if (name != NULL)
        {
            console_type(editor, name);
            editor->completed = true;
        }
        tb_gui_accept_event(event);
    }
    else
    {
        editor->completed = false;
    }
}

static void console_on_clear(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    level_console_clear(&editor->console);
}

static void console_on_copy(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    if (tb_table_view_copy_rows(editor->widgets.console_table) == 0)
    {
        level_editor_say(editor, LEVEL_LOG_INFO, "Choose lines of the log to copy.");
    }
}

tb_widget editor_build_console(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget bar = tb_frame(page, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget search =
        tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .variable = editor->console_search,
                                   .placeholder = "Search the log", .width = 14));
    const tb_widget copy = tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Copy",
                                                       .command = console_on_copy, .user = editor));
    const tb_widget clear =
        tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Clear", .command = console_on_clear,
                                    .user = editor));
    const tb_widget table =
        tb_table_view(page, TB_TEMPORARY(tb_table_view_desc,
                                         .source = {.user = editor,
                                                    .row_count = console_count,
                                                    .cell_text = console_cell,
                                                    .cell_color = console_color},
                                         .selectmode = TB_LISTBOX_EXTENDED, .height = 3,
                                         .width = 320.0f, .no_headings = true));
    const tb_widget entry = tb_entry(
        page,
        TB_TEMPORARY(tb_entry_desc, .variable = editor->console_command,
                     .placeholder = "Type a command: help lists them. Tab completes, Up recalls.",
                     .width = 20, .max_length = LEVEL_CONSOLE_LINE - 1));

    editor->widgets.console_table = table;
    editor->widgets.console_entry = entry;
    editor->widgets.console_search = search;
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Time",
                                                .width = CONSOLE_TIME_WIDTH, .no_sort = true));
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Severity",
                                                .width = CONSOLE_SEVERITY_WIDTH, .no_sort = true));
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Message",
                                                .width = CONSOLE_MESSAGE_WIDTH, .no_sort = true));
    (void)tb_table_view_set_filter(table, console_filter, editor);
    for (size_t severity = 0; severity < LEVEL_LOG_COMMAND; severity++)
    {
        const tb_widget check =
            tb_checkbutton(bar, TB_TEMPORARY(tb_checkbutton_desc,
                                             .text = level_severity_name((level_severity)severity),
                                             .variable = editor->console_show[severity]));
        editor->widgets.console_filters[severity] = check;
        (void)tb_grid(check, TB_TEMPORARY(tb_grid_options, .column = (int32_t)severity,
                                          .padx = {0.0f, EDITOR_PAD}));
        (void)tb_var_trace(editor->console_show[severity], console_on_filter, editor);
    }
    tb_widget_set_style(copy, "Tool.Button");
    tb_widget_set_style(clear, "Tool.Button");
    (void)tb_grid(bar,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW,
                               .padx = {EDITOR_GAP, EDITOR_GAP}, .pady = {EDITOR_GAP, EDITOR_GAP}));
    (void)tb_grid(search, TB_TEMPORARY(tb_grid_options, .column = LEVEL_LOG_COMMAND + 1,
                                       .sticky = TB_STICKY_EW, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(copy, TB_TEMPORARY(tb_grid_options, .column = LEVEL_LOG_COMMAND + 2));
    (void)tb_grid(clear, TB_TEMPORARY(tb_grid_options, .column = LEVEL_LOG_COMMAND + 3));
    (void)tb_grid_column_configure(bar, LEVEL_LOG_COMMAND + 1,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(table, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid(entry,
                  TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_EW,
                               .padx = {EDITOR_GAP, EDITOR_GAP}, .pady = {EDITOR_GAP, EDITOR_GAP}));
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(page, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_bind(entry, TB_GUI_EVENT_KEY, console_on_key, editor);
    (void)tb_var_trace(editor->console_search, console_on_filter, editor);
    return page;
}
