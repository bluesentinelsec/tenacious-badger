/* The text editor demo's interface: see text_editor_app.h. This file is
 * widgets made and wired; what a document is, and what its colors are, is
 * in text_document.c and text_highlight.c. */
#include "text_editor_app.h"

#include "text_document.h"
#include "text_highlight.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

#define EDITOR_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Documents open at once, and the tokens colored in a view of one. */
#define EDITOR_MOST_DOCUMENTS ((size_t)32)
#define EDITOR_MOST_TOKENS ((size_t)1024)
/* Rows of a document a gutter numbers in one frame. */
#define EDITOR_MOST_ROWS ((size_t)256)
/* Units between widgets, around a dialog's parts, and beside a number. */
#define EDITOR_GAP 8.0f
#define EDITOR_PAD 14.0f
#define EDITOR_GUTTER_PAD 10.0f
/* How dim the gutter's numbers are beside the text. */
#define EDITOR_GUTTER_ALPHA 0.5f
/* Bytes of a status bar's text, and of a preference read as text. */
#define EDITOR_TEXT_CAPACITY ((size_t)160)
/* Seconds a message stays in the status bar. */
#define EDITOR_MESSAGE_SECONDS 4.0
/* The widgets it builds in the root: the bars, and the dock. */
#define EDITOR_PARTS 5

/* The colors a user chooses; the other tokens take theirs from these. */
typedef enum editor_color
{
    EDITOR_COLOR_KEYWORD,
    EDITOR_COLOR_STRING,
    EDITOR_COLOR_COMMENT,
    EDITOR_COLOR_NUMBER,
    EDITOR_COLOR_COUNT
} editor_color;

/* A preference: its setting, and the variable its widget in the dialog
 * edits, which holds a change until Apply gives it to the setting. */
typedef struct editor_preference
{
    tb_setting *setting;
    tb_var variable;
} editor_preference;

typedef struct editor_preferences
{
    editor_preference font_size;
    editor_preference tab_width;
    editor_preference word_wrap;
    editor_preference line_numbers;
    editor_preference auto_indent;
    editor_preference syntax_colors;
    editor_preference text_scale;
    editor_preference extension;
    editor_preference colors[EDITOR_COLOR_COUNT];
    editor_preference look;
    editor_preference appearance;
} editor_preferences;

typedef struct editor_document
{
    bool used;
    text_editor *editor;
    int32_t number; /* of its panel's id, and of its name while it has no file */
    char id[24];
    char *path; /* owned; NULL until it is saved */
    /* What a document with no file is called, when it has a name of its
     * own: a sample's. NULL is "untitled", and its number. */
    const char *name;
    text_language language;
    bool crlf;
    bool modified;
    bool titled_modified; /* what its tab's title says */
    tb_widget panel;
    tb_widget gutter;
    tb_widget box;
    tb_widget bar;
    text_highlight_cache highlight;
    float bar_first; /* what its scroll bar shows */
    float bar_last;
    float gutter_width;
    bool lines_changed; /* its text changed since its gutter was sized */
} editor_document;

/* What a dialog's answer is waited on to do. */
typedef enum editor_pending
{
    EDITOR_PENDING_NONE,
    EDITOR_PENDING_SAVE,          /* Save As: write the document under the path */
    EDITOR_PENDING_SAVE_AND_CLOSE /* then close it */
} editor_pending;

struct text_editor
{
    tb_gui *gui;
    tb_settings *settings; /* owned */
    char *settings_path;   /* owned; NULL keeps nothing */
    char *directory;       /* owned: where the file dialogs begin; NULL the process's */
    editor_preferences preferences;
    uint64_t preferences_seen; /* the settings' versions as last applied */
    tb_vec4 token_colors[TEXT_TOKEN_COUNT];
    editor_document documents[EDITOR_MOST_DOCUMENTS];
    size_t current; /* a slot; SIZE_MAX for none */
    int32_t next_number;
    editor_pending pending;
    size_t pending_slot;
    tb_gui_timer tick;    /* the timer that keeps the bars up to date */
    tb_gui_timer message; /* the timer that takes the status bar's message down */
    /* Widgets. */
    tb_widget parts[EDITOR_PARTS]; /* what it built in the root */
    tb_widget dock;
    tb_widget edit_menu;
    tb_widget view_menu;
    size_t undo_item;
    size_t redo_item;
    size_t wrap_item;
    size_t numbers_item;
    size_t dark_item;
    tb_widget find_bar;
    tb_widget find;
    tb_widget replace;
    tb_widget matches;
    tb_var match_case;
    tb_var whole_word;
    tb_widget status;
    tb_widget position;
    tb_widget language;
    tb_widget ending;
    tb_widget state;
    /* A widget to give the focus once it has a place: one made or shown
     * in this update takes it in the next. */
    tb_widget focus_wanted;
    tb_widget dialog; /* the preferences, while they are shown */
    tb_widget dialog_error;
    tb_widget dialog_apply;
    /* What the status bar and the Edit menu say, to say it only when it
     * changes. */
    size_t shown_caret;
    size_t shown_length;
    size_t shown_slot;
    bool shown_undo;
    bool shown_redo;
    /* Room for what a frame asks of a document: the tokens in view, and
     * the rows a gutter numbers. Too large for the stack. */
    text_token tokens[EDITOR_MOST_TOKENS];
    tb_text_box_line rows[EDITOR_MOST_ROWS];
};

static void editor_apply_preferences(text_editor *editor);
static void editor_close(text_editor *editor, size_t slot);
static size_t editor_new_document(text_editor *editor, const char *path, const char *text,
                                  bool crlf);

/* ---------------------------------------------------------------------------
 * Small things.
 * ------------------------------------------------------------------------- */

static editor_document *editor_current(text_editor *editor)
{
    return editor->current < EDITOR_MOST_DOCUMENTS && editor->documents[editor->current].used
               ? &editor->documents[editor->current]
               : NULL;
}

static size_t editor_slot_of(const text_editor *editor, const editor_document *document)
{
    return (size_t)(document - editor->documents);
}

/* A widget's text as a terminated string, for the caller to free. */
static char *editor_text_copy(tb_text text)
{
    char *const copy = (char *)tb_malloc(text.length + 1);

    if (text.length > 0)
    {
        memcpy(copy, text.bytes, text.length);
    }
    copy[text.length] = '\0';
    return copy;
}

static void editor_on_message_over(tb_gui *gui, double seconds, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)gui;
    (void)seconds;
    (void)tb_widget_set_text(editor->status, "");
}

/* Say something in the status bar, for a few seconds. */
static void editor_say(text_editor *editor, const char *text)
{
    (void)tb_widget_set_text(editor->status, text);
    (void)tb_gui_timer_cancel(editor->message);
    editor->message =
        tb_gui_after(editor->gui, EDITOR_MESSAGE_SECONDS, editor_on_message_over, editor);
}

/* Give a widget the focus: now, or as soon as it has been laid out. */
static void editor_focus(text_editor *editor, tb_widget widget)
{
    editor->focus_wanted = tb_widget_focus(widget) ? TB_WIDGET_NONE : widget;
}

static void editor_set_label(tb_widget label, const char *text)
{
    if (!tb_text_equal(tb_widget_text(label), tb_text_from_cstr(text)))
    {
        (void)tb_widget_set_text(label, text);
    }
}

/* ---------------------------------------------------------------------------
 * Preferences, as settings.
 * ------------------------------------------------------------------------- */

static const char *const editor_color_names[EDITOR_COLOR_COUNT] = {
    TB_ENTRY(EDITOR_COLOR_KEYWORD, "colors.keyword"),
    TB_ENTRY(EDITOR_COLOR_STRING, "colors.string"),
    TB_ENTRY(EDITOR_COLOR_COMMENT, "colors.comment"),
    TB_ENTRY(EDITOR_COLOR_NUMBER, ) "colors.number"};

/* Colors that read on a light ground and on a dark one. */
static const char *const editor_color_defaults[EDITOR_COLOR_COUNT] = {
    TB_ENTRY(EDITOR_COLOR_KEYWORD, "#4d8fe0"), TB_ENTRY(EDITOR_COLOR_STRING, "#c97f45"),
    TB_ENTRY(EDITOR_COLOR_COMMENT, "#5f9e62"), TB_ENTRY(EDITOR_COLOR_NUMBER, ) "#a678d1"};

static const char *const editor_color_titles[EDITOR_COLOR_COUNT] = {
    TB_ENTRY(EDITOR_COLOR_KEYWORD, "Keywords and types"), TB_ENTRY(EDITOR_COLOR_STRING, "Strings"),
    TB_ENTRY(EDITOR_COLOR_COMMENT, "Comments"),
    TB_ENTRY(EDITOR_COLOR_NUMBER, ) "Numbers and directives"};

/* A preference: a setting defined, and a variable that defers to it. */
static editor_preference editor_define(text_editor *editor, const tb_setting_definition *definition,
                                       tb_var variable)
{
    const editor_preference made = {.setting = tb_settings_add(editor->settings, definition),
                                    .variable = variable};

    (void)tb_var_bind_setting_deferred(variable, made.setting);
    return made;
}

/* A preference over a setting a host has: only the variable is the editor's. */
static editor_preference editor_borrow(tb_setting *setting, tb_var variable)
{
    (void)tb_var_bind_setting_deferred(variable, setting);
    return TB_LITERAL(editor_preference){.setting = setting, .variable = variable};
}

static void editor_define_preferences(text_editor *editor, const text_editor_options *options)
{
    static const char *const appearances[] = {"light", "dark"};
    tb_gui *const gui = editor->gui;
    editor_preferences *const all = &editor->preferences;

    tb_settings_add_family(editor->settings, TB_TEMPORARY(tb_settings_family, .name = "editor",
                                                          .title = "Editor", .for_players = true));
    tb_settings_add_family(editor->settings, TB_TEMPORARY(tb_settings_family, .name = "colors",
                                                          .title = "Colors", .for_players = true));
    tb_settings_add_family(editor->settings, TB_TEMPORARY(tb_settings_family, .name = "view",
                                                          .title = "View", .for_players = true));
    all->font_size = editor_define(
        editor,
        TB_TEMPORARY(tb_setting_definition, .name = "editor.font_size",
                     .description = "The size of a document's text.", .type = TB_SETTING_INTEGER,
                     .integer = {.default_value = 15, .minimum = 8, .maximum = 40}),
        tb_var_int(gui, 0));
    all->tab_width =
        editor_define(editor,
                      TB_TEMPORARY(tb_setting_definition, .name = "editor.tab_width",
                                   .description = "The spaces Tab types to the next stop.",
                                   .type = TB_SETTING_INTEGER,
                                   .integer = {.default_value = 4, .minimum = 1, .maximum = 8}),
                      tb_var_int(gui, 0));
    all->word_wrap =
        editor_define(editor,
                      TB_TEMPORARY(tb_setting_definition, .name = "editor.word_wrap",
                                   .description = "Lines wider than the window are wrapped.",
                                   .type = TB_SETTING_BOOLEAN),
                      tb_var_bool(gui, false));
    all->line_numbers =
        editor_define(editor,
                      TB_TEMPORARY(tb_setting_definition, .name = "editor.line_numbers",
                                   .description = "Lines are numbered in the margin.",
                                   .type = TB_SETTING_BOOLEAN, .boolean = {.default_value = true}),
                      tb_var_bool(gui, false));
    all->auto_indent = editor_define(
        editor,
        TB_TEMPORARY(tb_setting_definition, .name = "editor.auto_indent",
                     .description = "Enter begins a line as far in as the one before.",
                     .type = TB_SETTING_BOOLEAN, .boolean = {.default_value = true}),
        tb_var_bool(gui, false));
    all->syntax_colors =
        editor_define(editor,
                      TB_TEMPORARY(tb_setting_definition, .name = "editor.syntax_colors",
                                   .description = "C and JSON are drawn in colors.",
                                   .type = TB_SETTING_BOOLEAN, .boolean = {.default_value = true}),
                      tb_var_bool(gui, false));
    all->extension = editor_define(
        editor,
        TB_TEMPORARY(tb_setting_definition, .name = "editor.default_extension",
                     .description = "Given to a file saved without one.", .type = TB_SETTING_TEXT,
                     .text = {.default_value = ".txt", .limit = 9}),
        tb_var_string(gui, ""));
    for (size_t color = 0; color < EDITOR_COLOR_COUNT; color++)
    {
        all->colors[color] = editor_define(
            editor,
            TB_TEMPORARY(tb_setting_definition, .name = editor_color_names[color],
                         .description = editor_color_titles[color], .type = TB_SETTING_TEXT,
                         .text = {.default_value = editor_color_defaults[color], .limit = 9}),
            tb_var_string(gui, ""));
    }
    all->text_scale = editor_define(
        editor,
        TB_TEMPORARY(tb_setting_definition, .name = "view.text_scale",
                     .description = "How large the interface's text is.", .type = TB_SETTING_NUMBER,
                     .number = {.default_value = 1.0, .minimum = 0.8, .maximum = 1.6}),
        tb_var_float(gui, 0.0));
    all->look = options->look != NULL
                    ? editor_borrow(options->look, tb_var_string(gui, ""))
                    : editor_define(editor,
                                    TB_TEMPORARY(tb_setting_definition, .name = "view.look",
                                                 .description = "The look it is drawn by.",
                                                 .type = TB_SETTING_TEXT,
                                                 .text = {.default_value = TB_GUI_DEFAULT_LOOK}),
                                    tb_var_string(gui, ""));
    all->appearance =
        options->appearance != NULL
            ? editor_borrow(options->appearance, tb_var_int(gui, 0))
            : editor_define(
                  editor,
                  TB_TEMPORARY(tb_setting_definition, .name = "view.appearance",
                               .description = "Light, or dark.", .type = TB_SETTING_CHOICE,
                               .choice = {.names = appearances, .count = 2, .default_value = 1}),
                  tb_var_int(gui, 0));
}

/* Every preference, for what is done to each. */
static size_t editor_preference_list(const text_editor *editor, const editor_preference **list,
                                     size_t capacity)
{
    const editor_preferences *const all = &editor->preferences;
    const editor_preference *const fixed[] = {
        &all->font_size,   &all->tab_width,     &all->word_wrap,  &all->line_numbers,
        &all->auto_indent, &all->syntax_colors, &all->text_scale, &all->extension,
        &all->colors[0],   &all->colors[1],     &all->colors[2],  &all->colors[3],
        &all->look,        &all->appearance};
    size_t count = 0;

    for (size_t index = 0; index < EDITOR_COUNT_OF(fixed) && count < capacity; index++)
    {
        list[count] = fixed[index];
        count++;
    }
    return count;
}

/* A number that changes when any preference's setting does. */
static uint64_t editor_preferences_stamp(const text_editor *editor)
{
    const editor_preference *list[16] = {0};
    const size_t count = editor_preference_list(editor, list, EDITOR_COUNT_OF(list));
    uint64_t stamp = 0;

    for (size_t index = 0; index < count; index++)
    {
        TB_ASSERT(list[index] != NULL);
        stamp += tb_setting_version(list[index]->setting);
    }
    return stamp;
}

static void editor_save_preferences(text_editor *editor)
{
    if (editor->settings_path != NULL &&
        tb_settings_save_file(editor->settings,
                              TB_LITERAL(tb_path_view){editor->settings_path,
                                                       tb_str_length(editor->settings_path)}) !=
            TB_FS_OK)
    {
        editor_say(editor, "The preferences could not be saved.");
    }
}

/* The color of each kind of token, from the four a user chooses. */
static void editor_read_colors(text_editor *editor, tb_vec4 plain)
{
    tb_vec4 chosen[EDITOR_COLOR_COUNT] = TB_ZERO;
    char text[16] = {0};

    for (size_t color = 0; color < EDITOR_COLOR_COUNT; color++)
    {
        chosen[color] = plain;
        (void)tb_setting_text(editor->preferences.colors[color].setting, text, sizeof(text));
        (void)tb_color_parse(text, &chosen[color]);
    }
    editor->token_colors[TEXT_TOKEN_COMMENT] = chosen[EDITOR_COLOR_COMMENT];
    editor->token_colors[TEXT_TOKEN_STRING] = chosen[EDITOR_COLOR_STRING];
    editor->token_colors[TEXT_TOKEN_NUMBER] = chosen[EDITOR_COLOR_NUMBER];
    editor->token_colors[TEXT_TOKEN_KEYWORD] = chosen[EDITOR_COLOR_KEYWORD];
    editor->token_colors[TEXT_TOKEN_TYPE] = chosen[EDITOR_COLOR_KEYWORD];
    editor->token_colors[TEXT_TOKEN_PREPROCESSOR] = chosen[EDITOR_COLOR_NUMBER];
    editor->token_colors[TEXT_TOKEN_KEY] = chosen[EDITOR_COLOR_KEYWORD];
    editor->token_colors[TEXT_TOKEN_LITERAL] = chosen[EDITOR_COLOR_NUMBER];
}

/* ---------------------------------------------------------------------------
 * A document's widgets: a gutter, a text box, and a scroll bar.
 * ------------------------------------------------------------------------- */

static tb_font_spec editor_font(const text_editor *editor)
{
    return TB_LITERAL(tb_font_spec){
        .role = TB_FONT_ROLE_MONOSPACE,
        .weight = TB_FONT_WEIGHT_REGULAR,
        .size = (float)tb_setting_integer(editor->preferences.font_size.setting)};
}

/* The colors of what is in view: the text box asks each frame. */
static size_t editor_highlight(tb_widget widget, tb_text text, size_t begin, size_t end,
                               tb_text_box_span *spans, size_t capacity, void *user)
{
    editor_document *const document = (editor_document *)user;
    text_editor *const editor = document->editor;
    text_token *const tokens = editor->tokens;

    (void)widget;
    if (!tb_setting_boolean(editor->preferences.syntax_colors.setting))
    {
        return 0;
    }
    const size_t count = text_highlight_range(
        document->language, text.bytes, text.length, begin, end, &document->highlight, tokens,
        capacity < EDITOR_MOST_TOKENS ? capacity : EDITOR_MOST_TOKENS);
    for (size_t index = 0; index < count; index++)
    {
        spans[index] =
            TB_LITERAL(tb_text_box_span){.begin = tokens[index].begin,
                                         .end = tokens[index].end,
                                         .color = editor->token_colors[tokens[index].kind]};
    }
    return count;
}

/* The numbers of the lines in view, each beside the row that begins it. */
static void editor_draw_gutter(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const editor_document *const document = (const editor_document *)user;
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    tb_text_box_line *const rows = document->editor->rows;
    const size_t count = tb_text_box_lines(document->box, rows, EDITOR_MOST_ROWS);
    tb_vec4 color = tb_style_of(document->box)->text_color;
    char number[24] = {0};

    (void)widget;
    color.w *= EDITOR_GUTTER_ALPHA;
    for (size_t row = 0; row < count; row++)
    {
        if (!rows[row].begins)
        {
            continue;
        }
        const size_t length = tb_fmt_buffer(number, sizeof(number), "%zu", rows[row].number);
        const tb_gui_text_block block = {.text = tb_text_make(number, length),
                                         .font = editor_font(document->editor),
                                         .anchor = TB_GUI_ANCHOR_NE};
        tb_gui_paint_text(paint, &block,
                          TB_LITERAL(tb_canvas_rect){rect.x, rows[row].top,
                                                     rect.width - EDITOR_GUTTER_PAD,
                                                     rows[row].height},
                          color);
    }
}

static void editor_on_scroll_bar(const tb_gui_event *event, void *user)
{
    const editor_document *const document = (const editor_document *)user;
    tb_vec2 offset = {0};
    tb_vec2 content = {0};
    float first = 0.0f;
    float last = 0.0f;

    if (tb_scrollbar_get(event->widget, &first, &last) &&
        tb_text_box_scroll(document->box, &offset, &content, NULL))
    {
        (void)tb_text_box_scroll_to(document->box,
                                    TB_LITERAL(tb_vec2){offset.x, first * content.y});
    }
}

static void editor_on_text_changed(const tb_gui_event *event, void *user)
{
    editor_document *const document = (editor_document *)user;

    (void)event;
    document->modified = true;
    document->lines_changed = true;
    /* The state kept for the highlighter is of the text as it was. */
    document->highlight = TB_LITERAL(text_highlight_cache){0};
}

static void editor_on_box_focus(const tb_gui_event *event, void *user)
{
    editor_document *const document = (editor_document *)user;

    (void)event;
    document->editor->current = editor_slot_of(document->editor, document);
}

/* Give a document's widgets what the preferences say. */
static void editor_style_document(text_editor *editor, editor_document *document)
{
    const editor_preferences *const all = &editor->preferences;
    const tb_gui_value wrap =
        tb_gui_enum(tb_setting_boolean(all->word_wrap.setting) ? (int32_t)TB_TEXT_WRAP_WORD
                                                               : (int32_t)TB_TEXT_WRAP_NONE);
    const tb_gui_value tab = tb_gui_int((int32_t)tb_setting_integer(all->tab_width.setting));
    const tb_gui_value indent = tb_gui_bool(tb_setting_boolean(all->auto_indent.setting));
    const tb_style_value font = {.type = TB_STYLE_FONT, .font = editor_font(editor)};

    (void)tb_widget_set(document->box, "wrap", &wrap);
    (void)tb_widget_set(document->box, "tab_spaces", &tab);
    (void)tb_widget_set(document->box, "auto_indent", &indent);
    (void)tb_widget_override_style(document->box, "font", 0, &font);
    tb_widget_set_visible(document->gutter, tb_setting_boolean(all->line_numbers.setting));
    /* Measured again in the next tick, for the font's digits. */
    document->gutter_width = 0.0f;
}

/* A document's title: its file's name, its own, or "untitled". */
static void editor_title_of(const editor_document *document, bool modified, char *title,
                            size_t capacity)
{
    /* A name of its own is read as a file's is, which it will be. */
    text_document_title(document->path != NULL ? document->path : document->name, document->number,
                        modified, title, capacity);
}

static void editor_title_document(text_editor *editor, editor_document *document)
{
    char title[TEXT_TITLE_CAPACITY] = {0};

    editor_title_of(document, document->modified, title, sizeof(title));
    (void)tb_dock_set_title(editor->dock, document->id, title);
    document->titled_modified = document->modified;
}

/* Make a document's panel, and put it among the tabs. */
static void editor_build_document(text_editor *editor, editor_document *document, const char *text)
{
    const tb_gui_value keep = tb_gui_bool(true);
    const editor_document *const beside = editor_current(editor);

    document->panel = tb_frame(editor->dock, NULL);
    document->gutter = tb_canvas_widget(
        document->panel,
        TB_TEMPORARY(tb_canvas_widget_desc, .draw = editor_draw_gutter, .user = document));
    (void)tb_grid(document->gutter, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NS));
    tb_widget_set_mouse_filter(document->gutter, TB_GUI_MOUSE_IGNORE);
    document->box = tb_text_box(document->panel, NULL);
    tb_widget_set_name(document->box, "text");
    (void)tb_widget_set_text(document->box, text);
    (void)tb_widget_set(document->box, "keep_selection", &keep);
    (void)tb_text_box_set_highlighter(document->box, editor_highlight, document);
    (void)tb_bind(document->box, TB_GUI_EVENT_CHANGED, editor_on_text_changed, document);
    (void)tb_bind(document->box, TB_GUI_EVENT_FOCUS_IN, editor_on_box_focus, document);
    (void)tb_grid(document->box,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NSEW));
    document->bar = tb_scrollbar(document->panel,
                                 TB_TEMPORARY(tb_scrollbar_desc, .orient = TB_GUI_ORIENT_VERTICAL,
                                              .command = editor_on_scroll_bar, .user = document));
    (void)tb_grid(document->bar,
                  TB_TEMPORARY(tb_grid_options, .column = 2, .sticky = TB_STICKY_NS));
    (void)tb_grid_column_configure(document->panel, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(document->panel, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    editor_style_document(editor, document);
    (void)tb_dock_add(editor->dock, document->panel,
                      TB_TEMPORARY(tb_dock_panel_desc, .id = document->id, .closable = true,
                                   .beside = beside != NULL ? beside->id : NULL));
    editor_title_document(editor, document);
}

/* Give a document with no file a name of its own, and its language. */
static void editor_name_document(text_editor *editor, editor_document *document, const char *name)
{
    document->name = name;
    document->language = text_language_of(name);
    editor_title_document(editor, document);
}

static size_t editor_new_document(text_editor *editor, const char *path, const char *text,
                                  bool crlf)
{
    size_t slot = 0;

    while (slot < EDITOR_MOST_DOCUMENTS && editor->documents[slot].used)
    {
        slot++;
    }
    if (slot == EDITOR_MOST_DOCUMENTS)
    {
        editor_say(editor, "No more documents can be opened; close one first.");
        return SIZE_MAX;
    }
    editor_document *const document = &editor->documents[slot];
    editor->next_number++;
    *document = TB_LITERAL(editor_document){.used = true,
                                            .editor = editor,
                                            .number = editor->next_number,
                                            .path = path != NULL ? tb_str_dup(NULL, path) : NULL,
                                            .crlf = crlf};
    /* A document with no file yet is in the language of the extension new
     * files are given. */
    char extension[16] = {0};
    char unnamed[32] = {0};
    (void)tb_setting_text(editor->preferences.extension.setting, extension, sizeof(extension));
    (void)tb_fmt_buffer(unnamed, sizeof(unnamed), "untitled%s", extension);
    document->language = text_language_of(path != NULL ? path : unnamed);
    (void)tb_fmt_buffer(document->id, sizeof(document->id), "document-%d", (int)document->number);
    editor_build_document(editor, document, text);
    editor->current = slot;
    (void)tb_dock_select(editor->dock, document->id);
    editor_focus(editor, document->box);
    return slot;
}

/* Take a document away: its tab, its widgets, and its place. */
static void editor_remove_document(text_editor *editor, size_t slot)
{
    editor_document *const document = &editor->documents[slot];

    (void)tb_dock_remove(editor->dock, document->id);
    tb_widget_destroy(document->panel);
    tb_str_free(NULL, document->path);
    *document = TB_LITERAL(editor_document){0};
    if (editor->current == slot)
    {
        editor->current = SIZE_MAX;
        for (size_t other = 0; other < EDITOR_MOST_DOCUMENTS; other++)
        {
            tb_dock_panel_info info = {0};
            if (editor->documents[other].used &&
                tb_dock_panel_find(editor->dock, editor->documents[other].id, &info) &&
                (editor->current == SIZE_MAX || info.selected))
            {
                editor->current = other;
            }
        }
    }
    /* An editor always has a document to type in. */
    if (text_editor_document_count(editor) == 0)
    {
        (void)editor_new_document(editor, NULL, "", false);
    }
    else if (editor_current(editor) != NULL)
    {
        (void)tb_dock_select(editor->dock, editor_current(editor)->id);
        editor_focus(editor, editor_current(editor)->box);
    }
}

/* ---------------------------------------------------------------------------
 * Files: open, save, and close.
 * ------------------------------------------------------------------------- */

static const tb_file_filter editor_filters[] = {
    {"C sources", "*.c;*.h"}, {"JSON", "*.json"}, {"Text", "*.txt;*.md"}, {"All files", "*"}};

/* A file dialog was answered: remember where, for the next one. */
static void editor_remember_directory(text_editor *editor, const char *path)
{
    tb_path_result result = TB_PATH_OK;
    char *const parent = tb_path_parent_new(
        NULL, tb_fs_native_style(), TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &result);

    if (parent != NULL)
    {
        tb_str_free(NULL, editor->directory);
        editor->directory = parent;
    }
}

bool text_editor_open_file(text_editor *editor, const char *path)
{
    char reason[TEXT_REASON_CAPACITY] = {0};
    text_file file = {0};

    TB_ASSERT(editor != NULL && path != NULL);
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        const editor_document *const open = &editor->documents[slot];
        if (open->used && open->path != NULL && tb_str_equal(open->path, path))
        {
            editor->current = slot;
            (void)tb_dock_select(editor->dock, open->id);
            editor_focus(editor, open->box);
            return true;
        }
    }
    if (!text_file_read(path, &file, reason, sizeof(reason)))
    {
        (void)tb_gui_message_box(editor->gui, "Open", reason, TB_MESSAGE_OK, NULL, NULL);
        return false;
    }
    /* An empty document never typed in gives its place to the file. */
    const editor_document *const before = editor_current(editor);
    const size_t spare = before != NULL && before->path == NULL && !before->modified &&
                                 tb_widget_text(before->box).length == 0
                             ? editor->current
                             : SIZE_MAX;
    const size_t slot = editor_new_document(editor, path, file.text, file.crlf);
    text_file_free(&file);
    if (slot == SIZE_MAX)
    {
        return false;
    }
    if (spare != SIZE_MAX)
    {
        editor_remove_document(editor, spare);
        editor->current = slot;
    }
    editor_remember_directory(editor, path);
    editor_say(editor, "Opened.");
    return true;
}

static void editor_on_open_answer(const char *path, void *user)
{
    if (path != NULL)
    {
        (void)text_editor_open_file((text_editor *)user, path);
    }
}

/* Write a document to a path, which becomes its file. */
static bool editor_write(text_editor *editor, size_t slot, const char *path)
{
    editor_document *const document = &editor->documents[slot];
    char reason[TEXT_REASON_CAPACITY] = {0};
    const tb_text text = tb_widget_text(document->box);

    if (!text_file_write(path, text.bytes, text.length, document->crlf, reason, sizeof(reason)))
    {
        (void)tb_gui_message_box(editor->gui, "Save", reason, TB_MESSAGE_OK, NULL, NULL);
        return false;
    }
    if (document->path == NULL || !tb_str_equal(document->path, path))
    {
        char *const kept = tb_str_dup(NULL, path);
        tb_str_free(NULL, document->path);
        document->path = kept;
        document->language = text_language_of(kept);
        document->highlight = TB_LITERAL(text_highlight_cache){0};
    }
    document->modified = false;
    editor_title_document(editor, document);
    editor_remember_directory(editor, path);
    editor_say(editor, "Saved.");
    return true;
}

static void editor_on_save_answer(const char *path, void *user)
{
    text_editor *const editor = (text_editor *)user;
    const editor_pending pending = editor->pending;
    const size_t slot = editor->pending_slot;

    editor->pending = EDITOR_PENDING_NONE;
    if (path == NULL || slot >= EDITOR_MOST_DOCUMENTS || !editor->documents[slot].used)
    {
        return;
    }
    if (editor_write(editor, slot, path) && pending == EDITOR_PENDING_SAVE_AND_CLOSE)
    {
        editor_remove_document(editor, slot);
    }
}

/* Ask where to save a document, and what to do once it is. */
static void editor_save_as(text_editor *editor, size_t slot, editor_pending then)
{
    const editor_document *const document = &editor->documents[slot];
    char title[TEXT_TITLE_CAPACITY] = {0};
    char extension[16] = {0};

    editor_title_of(document, false, title, sizeof(title));
    (void)tb_setting_text(editor->preferences.extension.setting, extension, sizeof(extension));
    editor->pending = then;
    editor->pending_slot = slot;
    (void)tb_gui_file_dialog(editor->gui,
                             TB_TEMPORARY(tb_file_dialog_desc, .mode = TB_FILE_DIALOG_SAVE,
                                          .directory = editor->directory, .name = title,
                                          .filters = editor_filters,
                                          .filter_count = EDITOR_COUNT_OF(editor_filters),
                                          .default_extension = extension,
                                          .callback = editor_on_save_answer, .user = editor));
}

/* Save a document: to its file, or to one asked for when it has none. */
static void editor_save(text_editor *editor, size_t slot, editor_pending then)
{
    const editor_document *const document = &editor->documents[slot];

    if (document->path == NULL)
    {
        editor_save_as(editor, slot, then);
    }
    else if (editor_write(editor, slot, document->path) && then == EDITOR_PENDING_SAVE_AND_CLOSE)
    {
        editor_remove_document(editor, slot);
    }
}

/* The answer to "save the changes?" before a document is closed. */
static void editor_on_close_answer(tb_message_result result, void *user)
{
    text_editor *const editor = (text_editor *)user;
    const size_t slot = editor->pending_slot;

    if (slot >= EDITOR_MOST_DOCUMENTS || !editor->documents[slot].used)
    {
        return;
    }
    if (result == TB_MESSAGE_RESULT_YES)
    {
        editor_save(editor, slot, EDITOR_PENDING_SAVE_AND_CLOSE);
    }
    else if (result == TB_MESSAGE_RESULT_NO)
    {
        editor_remove_document(editor, slot);
    }
}

/* Close a document, asking first when it holds changes not saved. */
static void editor_close(text_editor *editor, size_t slot)
{
    const editor_document *const document = &editor->documents[slot];
    char title[TEXT_TITLE_CAPACITY] = {0};
    char question[EDITOR_TEXT_CAPACITY] = {0};

    if (!document->modified)
    {
        editor_remove_document(editor, slot);
        return;
    }
    editor_title_of(document, false, title, sizeof(title));
    (void)tb_fmt_buffer(question, sizeof(question),
                        "Save the changes to %s? Closing without saving loses them.", title);
    editor->pending_slot = slot;
    (void)tb_gui_message_box(editor->gui, "Unsaved changes", question, TB_MESSAGE_YES_NO_CANCEL,
                             editor_on_close_answer, editor);
}

/* The dock's arrangement changed: a tab whose mark was pressed is closed
 * as File > Close closes it, brought back first when it must ask; and the
 * tab chosen is the document the commands act on. */
static void editor_on_dock(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        const editor_document *const document = &editor->documents[slot];
        tb_dock_panel_info info = {0};
        if (!document->used || !tb_dock_panel_find(editor->dock, document->id, &info))
        {
            continue;
        }
        if (info.state == TB_DOCK_PANEL_CLOSED)
        {
            (void)tb_dock_show(editor->dock, document->id);
            editor_close(editor, slot);
            return;
        }
    }
    const editor_document *const current = editor_current(editor);
    tb_dock_panel_info shown = {0};
    if (current != NULL && tb_dock_panel_find(editor->dock, current->id, &shown) && shown.selected)
    {
        return;
    }
    /* Another tab of the current document's group was chosen. */
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        const editor_document *const document = &editor->documents[slot];
        tb_dock_panel_info info = {0};
        if (document->used && tb_dock_panel_find(editor->dock, document->id, &info) &&
            info.selected && (current == NULL || info.group == shown.group))
        {
            editor->current = slot;
            editor_focus(editor, document->box);
            return;
        }
    }
}

/* ---------------------------------------------------------------------------
 * The File menu's commands.
 * ------------------------------------------------------------------------- */

static void editor_on_new(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)editor_new_document((text_editor *)user, NULL, "", false);
}

static void editor_on_open(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    (void)tb_gui_file_dialog(editor->gui,
                             TB_TEMPORARY(tb_file_dialog_desc, .directory = editor->directory,
                                          .filters = editor_filters,
                                          .filter_count = EDITOR_COUNT_OF(editor_filters),
                                          .callback = editor_on_open_answer, .user = editor));
}

static void editor_on_save(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    if (editor_current(editor) != NULL)
    {
        editor_save(editor, editor->current, EDITOR_PENDING_SAVE);
    }
}

static void editor_on_save_as(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    if (editor_current(editor) != NULL)
    {
        editor_save_as(editor, editor->current, EDITOR_PENDING_SAVE);
    }
}

static void editor_on_close(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    if (editor_current(editor) != NULL)
    {
        editor_close(editor, editor->current);
    }
}

/* ---------------------------------------------------------------------------
 * The Edit menu's commands, on the current document's text box.
 * ------------------------------------------------------------------------- */

/* The selection of the current document: false when there is no document. */
static bool editor_selection(text_editor *editor, tb_widget *box, size_t *begin, size_t *end)
{
    const editor_document *const document = editor_current(editor);
    size_t caret = 0;
    size_t anchor = 0;

    if (document == NULL || !tb_widget_selection(document->box, &caret, &anchor))
    {
        return false;
    }
    *box = document->box;
    *begin = caret < anchor ? caret : anchor;
    *end = caret < anchor ? anchor : caret;
    return true;
}

static void editor_on_undo(const tb_gui_event *event, void *user)
{
    const editor_document *const document = editor_current((text_editor *)user);

    (void)event;
    if (document != NULL && tb_widget_undo(document->box))
    {
        (void)tb_widget_see_caret(document->box);
    }
}

static void editor_on_redo(const tb_gui_event *event, void *user)
{
    const editor_document *const document = editor_current((text_editor *)user);

    (void)event;
    if (document != NULL && tb_widget_redo(document->box))
    {
        (void)tb_widget_see_caret(document->box);
    }
}

static void editor_copy(text_editor *editor, bool cut)
{
    tb_widget box = TB_WIDGET_NONE;
    size_t begin = 0;
    size_t end = 0;

    if (!editor_selection(editor, &box, &begin, &end) || begin == end)
    {
        return;
    }
    const tb_text text = tb_widget_text(box);
    tb_gui_set_clipboard(editor->gui, tb_text_make(text.bytes + begin, end - begin));
    if (cut)
    {
        (void)tb_widget_edit_text(box, begin, end, tb_text_make("", 0));
    }
}

static void editor_on_cut(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_copy((text_editor *)user, true);
}

static void editor_on_copy(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_copy((text_editor *)user, false);
}

static void editor_on_paste(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;
    tb_widget box = TB_WIDGET_NONE;
    size_t begin = 0;
    size_t end = 0;

    (void)event;
    if (editor_selection(editor, &box, &begin, &end))
    {
        /* The clipboard's text is the GUI's: a copy outlives the edit. */
        char *const pasted = editor_text_copy(tb_gui_clipboard(editor->gui));
        (void)tb_widget_edit_text(box, begin, end, tb_text_from_cstr(pasted));
        (void)tb_widget_see_caret(box);
        tb_free(pasted);
    }
}

static void editor_on_select_all(const tb_gui_event *event, void *user)
{
    const editor_document *const document = editor_current((text_editor *)user);

    (void)event;
    if (document != NULL)
    {
        (void)tb_widget_select(document->box, tb_widget_text(document->box).length, 0);
    }
}

/* ---------------------------------------------------------------------------
 * Find and Replace.
 * ------------------------------------------------------------------------- */

static text_search editor_search(const text_editor *editor)
{
    return TB_LITERAL(text_search){.match_case = tb_var_get_bool(editor->match_case),
                                   .whole_word = tb_var_get_bool(editor->whole_word)};
}

static uint32_t editor_find_flags(const text_editor *editor)
{
    const text_search search = editor_search(editor);

    return (search.match_case ? 0u : (uint32_t)TB_GUI_FIND_IGNORE_CASE) |
           (search.whole_word ? (uint32_t)TB_GUI_FIND_WHOLE_WORD : 0u);
}

/* Say how many matches the current document has. */
static void editor_count_matches(text_editor *editor)
{
    const editor_document *const document = editor_current(editor);
    char *const needle = editor_text_copy(tb_widget_text(editor->find));
    char text[EDITOR_TEXT_CAPACITY] = {0};

    if (document != NULL && needle[0] != '\0')
    {
        const tb_text all = tb_widget_text(document->box);
        const text_search search = editor_search(editor);
        const size_t count = text_count_matches(all.bytes, all.length, needle, &search);
        (void)tb_fmt_buffer(text, sizeof(text), count == 1 ? "%zu match" : "%zu matches", count);
    }
    editor_set_label(editor->matches, text);
    tb_free(needle);
}

/* Choose the next match from the selection, or the one before it, going
 * around the text's ends: false when there is none. */
static bool editor_find(text_editor *editor, bool backward, bool from_start_of_selection)
{
    const tb_text needle = tb_widget_text(editor->find);
    const uint32_t flags = editor_find_flags(editor);
    tb_widget box = TB_WIDGET_NONE;
    size_t begin = 0;
    size_t end = 0;

    if (needle.length == 0 || !editor_selection(editor, &box, &begin, &end))
    {
        return false;
    }
    const tb_text text = tb_widget_text(box);
    size_t found = SIZE_MAX;
    if (backward)
    {
        found = tb_gui_find_text(text, needle, begin, flags | TB_GUI_FIND_BACKWARD);
        if (found == SIZE_MAX)
        {
            found = tb_gui_find_text(text, needle, text.length, flags | TB_GUI_FIND_BACKWARD);
        }
    }
    else
    {
        found = tb_gui_find_text(text, needle, from_start_of_selection ? begin : end, flags);
        if (found == SIZE_MAX)
        {
            found = tb_gui_find_text(text, needle, 0, flags);
        }
    }
    if (found == SIZE_MAX)
    {
        editor_say(editor, "Not found.");
        return false;
    }
    (void)tb_widget_select(box, found + needle.length, found);
    (void)tb_widget_see_caret(box);
    return true;
}

static void editor_on_find_next(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)editor_find((text_editor *)user, false, false);
}

static void editor_on_find_previous(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)editor_find((text_editor *)user, true, false);
}

/* The needle changed, or how it is looked for: the nearest match from
 * where the selection begins is chosen as it is typed. */
static void editor_on_find_changed(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    editor_count_matches(editor);
    if (tb_widget_text(editor->find).length > 0)
    {
        (void)editor_find(editor, false, true);
    }
}

/* Whether the selection is a match of what is looked for. */
static bool editor_selection_matches(text_editor *editor, tb_widget *box, size_t *begin,
                                     size_t *end)
{
    const tb_text needle = tb_widget_text(editor->find);

    if (needle.length == 0 || !editor_selection(editor, box, begin, end) ||
        *end - *begin != needle.length)
    {
        return false;
    }
    return tb_gui_find_text(tb_widget_text(*box), needle, *begin, editor_find_flags(editor)) ==
           *begin;
}

/* Replace the match chosen, and choose the next; with none chosen, choose
 * the next and replace nothing. */
static void editor_on_replace(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;
    tb_widget box = TB_WIDGET_NONE;
    size_t begin = 0;
    size_t end = 0;

    (void)event;
    if (editor_selection_matches(editor, &box, &begin, &end))
    {
        char *const put = editor_text_copy(tb_widget_text(editor->replace));
        (void)tb_widget_edit_text(box, begin, end, tb_text_from_cstr(put));
        tb_free(put);
        editor_count_matches(editor);
    }
    (void)editor_find(editor, false, false);
}

/* Replace every match, as one edit to take back. */
static void editor_on_replace_all(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;
    const editor_document *const document = editor_current(editor);
    char said[EDITOR_TEXT_CAPACITY] = {0};
    size_t length = 0;
    size_t replaced = 0;

    (void)event;
    if (document == NULL)
    {
        return;
    }
    char *const needle = editor_text_copy(tb_widget_text(editor->find));
    char *const put = editor_text_copy(tb_widget_text(editor->replace));
    const tb_text all = tb_widget_text(document->box);
    const text_search search = editor_search(editor);
    char *const result =
        text_replace_all(all.bytes, all.length, needle, put, &search, &length, &replaced);
    if (result != NULL)
    {
        (void)tb_widget_edit_text(document->box, 0, all.length, tb_text_make(result, length));
        (void)tb_widget_see_caret(document->box);
    }
    (void)tb_fmt_buffer(said, sizeof(said),
                        replaced == 1 ? "Replaced %zu match." : "Replaced %zu matches.", replaced);
    editor_say(editor, said);
    editor_count_matches(editor);
    tb_free(result);
    tb_free(put);
    tb_free(needle);
}

static void editor_hide_find(text_editor *editor)
{
    const editor_document *const document = editor_current(editor);

    tb_widget_set_visible(editor->find_bar, false);
    if (document != NULL)
    {
        editor_focus(editor, document->box);
    }
}

/* Show the Find bar, looking for what is selected when that is one line. */
static void editor_show_find(text_editor *editor, bool replace)
{
    tb_widget box = TB_WIDGET_NONE;
    size_t begin = 0;
    size_t end = 0;

    tb_widget_set_visible(editor->find_bar, true);
    if (editor_selection(editor, &box, &begin, &end) && end > begin)
    {
        const tb_text text = tb_widget_text(box);
        if (memchr(text.bytes + begin, '\n', end - begin) == NULL)
        {
            char *const chosen = editor_text_copy(tb_text_make(text.bytes + begin, end - begin));
            (void)tb_widget_set_text(editor->find, chosen);
            tb_free(chosen);
        }
    }
    const tb_widget field = replace ? editor->replace : editor->find;
    editor_focus(editor, field);
    (void)tb_widget_select(field, tb_widget_text(field).length, 0);
    editor_count_matches(editor);
}

static void editor_on_find(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_show_find((text_editor *)user, false);
}

static void editor_on_replace_show(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_show_find((text_editor *)user, true);
}

static void editor_on_find_close(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_hide_find((text_editor *)user);
}

/* In the Find bar's fields: Enter finds the next, with Shift the one
 * before; Escape puts the bar away. */
static void editor_on_find_key(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    if (event->key == TB_KEY_ENTER)
    {
        tb_gui_accept_event(event);
        (void)editor_find(editor, (event->modifiers & TB_MODIFIER_SHIFT) != 0, false);
    }
    else if (event->key == TB_KEY_ESCAPE)
    {
        tb_gui_accept_event(event);
        editor_hide_find(editor);
    }
}

static tb_widget editor_bar_button(tb_widget bar, int32_t column, const char *text,
                                   tb_gui_callback *command, text_editor *editor)
{
    const tb_widget button = tb_button(
        bar, TB_TEMPORARY(tb_button_desc, .text = text, .command = command, .user = editor));

    tb_widget_set_style(button, "Tool.Button");
    (void)tb_grid(button,
                  TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    return button;
}

static void editor_build_find_bar(text_editor *editor, tb_widget root, int32_t row)
{
    const tb_widget bar = tb_toolbar(root);
    int32_t column = 0;

    editor->find_bar = bar;
    editor->match_case = tb_var_bool(editor->gui, false);
    editor->whole_word = tb_var_bool(editor->gui, false);
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_EW));
    (void)tb_grid(tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = "Find")),
                  TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    column++;
    editor->find = tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .width = 22));
    (void)tb_grid(editor->find,
                  TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_bind(editor->find, TB_GUI_EVENT_CHANGED, editor_on_find_changed, editor);
    (void)tb_bind(editor->find, TB_GUI_EVENT_KEY, editor_on_find_key, editor);
    column++;
    (void)editor_bar_button(bar, column, "Previous", editor_on_find_previous, editor);
    column++;
    (void)editor_bar_button(bar, column, "Next", editor_on_find_next, editor);
    column++;
    (void)tb_grid(
        tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = "Replace")),
        TB_TEMPORARY(tb_grid_options, .column = column, .padx = {EDITOR_GAP, EDITOR_GAP}));
    column++;
    editor->replace = tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .width = 18));
    (void)tb_grid(editor->replace,
                  TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_bind(editor->replace, TB_GUI_EVENT_KEY, editor_on_find_key, editor);
    column++;
    (void)editor_bar_button(bar, column, "Replace", editor_on_replace, editor);
    column++;
    (void)editor_bar_button(bar, column, "Replace All", editor_on_replace_all, editor);
    column++;
    (void)tb_grid(
        tb_checkbutton(bar, TB_TEMPORARY(tb_checkbutton_desc, .text = "Match case",
                                         .variable = editor->match_case,
                                         .command = editor_on_find_changed, .user = editor)),
        TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    column++;
    (void)tb_grid(
        tb_checkbutton(bar, TB_TEMPORARY(tb_checkbutton_desc, .text = "Whole word",
                                         .variable = editor->whole_word,
                                         .command = editor_on_find_changed, .user = editor)),
        TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, EDITOR_GAP}));
    column++;
    editor->matches = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    tb_widget_set_style(editor->matches, "Secondary.Label");
    (void)tb_grid(editor->matches,
                  TB_TEMPORARY(tb_grid_options, .column = column, .sticky = TB_STICKY_W));
    (void)tb_grid_column_configure(bar, (size_t)column,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    column++;
    (void)editor_bar_button(bar, column, "Close", editor_on_find_close, editor);
    tb_widget_set_visible(bar, false);
}

/* ---------------------------------------------------------------------------
 * The Preferences dialog.
 * ------------------------------------------------------------------------- */

/* Whether text is an extension: nothing, or a point and up to eight
 * letters and digits. */
static bool editor_is_extension(tb_text text)
{
    if (text.length == 0)
    {
        return true;
    }
    if (text.bytes[0] != '.' || text.length < 2 || text.length > 9)
    {
        return false;
    }
    for (size_t index = 1; index < text.length; index++)
    {
        const char byte = text.bytes[index];
        const bool letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
        if (!letter && !(byte >= '0' && byte <= '9'))
        {
            return false;
        }
    }
    return true;
}

/* An extension is typed a character at a time: what could not become one
 * is refused as it is typed, and what is not one yet when it is applied. */
static void editor_on_extension_typed(const tb_gui_event *event, void *user)
{
    (void)user;
    for (const char *at = event->text; *at != '\0'; at++)
    {
        const bool letter = (*at >= 'a' && *at <= 'z') || (*at >= 'A' && *at <= 'Z');
        const bool digit = *at >= '0' && *at <= '9';
        if (!letter && !digit && !(*at == '.' && at == event->text))
        {
            tb_gui_refuse_edit(event->widget);
            return;
        }
    }
    if (tb_str_length(event->text) > 9)
    {
        tb_gui_refuse_edit(event->widget);
    }
}

static void editor_close_preferences(text_editor *editor)
{
    const editor_document *const document = editor_current(editor);

    tb_widget_end_modal(editor->dialog);
    tb_widget_destroy(editor->dialog);
    editor->dialog = TB_WIDGET_NONE;
    if (document != NULL)
    {
        editor_focus(editor, document->box);
    }
}

/* Give the settings what the dialog holds: false, and nothing changes,
 * when a value is not one a setting takes. */
static bool editor_apply_dialog(text_editor *editor)
{
    if (!editor_is_extension(tb_var_get_text(editor->preferences.extension.variable)))
    {
        (void)tb_widget_set_text(editor->dialog_error, "An extension is a point and letters: .txt");
        return false;
    }
    if (!tb_gui_apply_settings(editor->gui))
    {
        (void)tb_widget_set_text(editor->dialog_error, "A value is out of its range.");
        return false;
    }
    (void)tb_widget_set_text(editor->dialog_error, "");
    editor_apply_preferences(editor);
    editor_save_preferences(editor);
    return true;
}

static void editor_on_dialog_apply(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)editor_apply_dialog((text_editor *)user);
}

static void editor_on_dialog_ok(const tb_gui_event *event, void *user)
{
    (void)event;
    if (editor_apply_dialog((text_editor *)user))
    {
        editor_close_preferences((text_editor *)user);
    }
}

static void editor_on_dialog_cancel(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    tb_gui_revert_settings(editor->gui);
    editor_close_preferences(editor);
}

static void editor_on_dialog_defaults(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    tb_gui_restore_default_settings(editor->gui);
    (void)tb_widget_set_text(editor->dialog_error, "Defaults are shown; Apply keeps them.");
}

static void editor_on_dialog_key(const tb_gui_event *event, void *user)
{
    if (event->key == TB_KEY_ESCAPE)
    {
        tb_gui_accept_event(event);
        editor_on_dialog_cancel(event, user);
    }
}

/* A row of a page: what it is called, and the widget that sets it. */
static void editor_dialog_row(tb_widget page, int32_t row, const char *label, tb_widget control)
{
    if (label != NULL)
    {
        (void)tb_grid(tb_label(page, TB_TEMPORARY(tb_label_desc, .text = label)),
                      TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_W,
                                   .padx = {0.0f, EDITOR_PAD}, .pady = {0.0f, EDITOR_GAP}));
    }
    (void)tb_grid(control, TB_TEMPORARY(tb_grid_options, .row = row, .column = 1,
                                        .sticky = TB_STICKY_W, .pady = {0.0f, EDITOR_GAP}));
}

static tb_widget editor_dialog_page(tb_widget notebook, const char *title)
{
    const tb_widget page = tb_frame(notebook, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD));

    (void)tb_notebook_add(notebook, page, title);
    return page;
}

static void editor_build_editor_page(text_editor *editor, tb_widget notebook)
{
    const editor_preferences *const all = &editor->preferences;
    const tb_widget page = editor_dialog_page(notebook, "Editor");

    editor_dialog_row(
        page, 0, "Font size",
        tb_spinbox(page, TB_TEMPORARY(tb_spinbox_desc, .variable = all->font_size.variable,
                                      .from = 8.0f, .to = 40.0f, .width = 4)));
    editor_dialog_row(
        page, 1, "Tab width",
        tb_spinbox(page, TB_TEMPORARY(tb_spinbox_desc, .variable = all->tab_width.variable,
                                      .from = 1.0f, .to = 8.0f, .width = 4)));
    editor_dialog_row(page, 2, NULL,
                      tb_checkbutton(page, TB_TEMPORARY(tb_checkbutton_desc,
                                                        .text = "Wrap lines at the window's edge",
                                                        .variable = all->word_wrap.variable)));
    editor_dialog_row(
        page, 3, NULL,
        tb_checkbutton(page, TB_TEMPORARY(tb_checkbutton_desc, .text = "Number the lines",
                                          .variable = all->line_numbers.variable)));
    editor_dialog_row(
        page, 4, NULL,
        tb_checkbutton(page, TB_TEMPORARY(tb_checkbutton_desc, .text = "Keep a line's indent",
                                          .variable = all->auto_indent.variable)));
    editor_dialog_row(
        page, 5, "New files end in",
        tb_entry(page, TB_TEMPORARY(tb_entry_desc, .variable = all->extension.variable,
                                    .placeholder = ".txt", .width = 8,
                                    .validate = editor_on_extension_typed)));
}

static void editor_build_look_page(text_editor *editor, tb_widget notebook)
{
    const editor_preferences *const all = &editor->preferences;
    const tb_widget page = editor_dialog_page(notebook, "Appearance");
    const char *looks[16] = {0};
    size_t look_count = 0;

    while (look_count < EDITOR_COUNT_OF(looks) && tb_gui_look_at(editor->gui, look_count) != NULL)
    {
        looks[look_count] = tb_gui_look_at(editor->gui, look_count)->name;
        look_count++;
    }
    editor_dialog_row(
        page, 0, "Look",
        tb_combobox(page, TB_TEMPORARY(tb_combobox_desc, .values = looks, .value_count = look_count,
                                       .variable = all->look.variable, .width = 14)));
    editor_dialog_row(page, 1, "Appearance",
                      tb_segmented(page, TB_TEMPORARY(tb_segmented_desc, .values = "Light\nDark",
                                                      .variable = all->appearance.variable)));
    editor_dialog_row(
        page, 2, "Text scale",
        tb_scale(page, TB_TEMPORARY(tb_scale_desc, .variable = all->text_scale.variable,
                                    .from = 0.8f, .to = 1.6f, .resolution = 0.05f,
                                    .show_value = true, .format = "%.2f")));
}

static void editor_build_colors_page(text_editor *editor, tb_widget notebook)
{
    const editor_preferences *const all = &editor->preferences;
    const tb_widget page = editor_dialog_page(notebook, "Colors");

    editor_dialog_row(
        page, 0, NULL,
        tb_checkbutton(page, TB_TEMPORARY(tb_checkbutton_desc, .text = "Color C and JSON",
                                          .variable = all->syntax_colors.variable)));
    for (size_t color = 0; color < EDITOR_COLOR_COUNT; color++)
    {
        editor_dialog_row(
            page, (int32_t)color + 1, editor_color_titles[color],
            tb_colorbutton(page,
                           TB_TEMPORARY(tb_color_desc, .variable = all->colors[color].variable)));
    }
}

static void editor_on_preferences(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;
    const tb_widget root = tb_gui_root(editor->gui);
    size_t columns = 0;
    size_t rows = 0;

    (void)event;
    if (tb_widget_alive(editor->dialog))
    {
        return;
    }
    /* What the dialog shows is what the settings hold now. */
    tb_gui_revert_settings(editor->gui);
    tb_grid_size(root, &columns, &rows);
    const tb_widget dialog = tb_frame(root, NULL);
    editor->dialog = dialog;
    (void)tb_grid(dialog, TB_TEMPORARY(tb_grid_options, .row_span = rows > 0 ? (int32_t)rows : 1,
                                       .column_span = columns > 0 ? (int32_t)columns : 1,
                                       .sticky = TB_STICKY_NSEW));
    tb_grid_anchor(dialog, TB_GUI_ANCHOR_CENTER);
    const tb_widget box = tb_frame(dialog, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD,
                                                        .background = true, .border = true));
    tb_widget_set_style(box, "Dialog.Frame");
    (void)tb_grid(box, NULL);
    const tb_widget title = tb_label(box, TB_TEMPORARY(tb_label_desc, .text = "Preferences"));
    tb_widget_set_style(title, "Title.Label");
    (void)tb_grid(title,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W, .pady = {0.0f, EDITOR_GAP}));

    const tb_widget notebook = tb_notebook(box, NULL);
    (void)tb_grid(notebook, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    editor_build_editor_page(editor, notebook);
    editor_build_look_page(editor, notebook);
    editor_build_colors_page(editor, notebook);

    editor->dialog_error = tb_label(box, TB_TEMPORARY(tb_label_desc, .text = ""));
    tb_widget_set_style(editor->dialog_error, "Secondary.Label");
    (void)tb_grid(editor->dialog_error,
                  TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W,
                               .pady = {EDITOR_GAP, EDITOR_GAP}));
    const tb_widget buttons = tb_frame(box, NULL);
    (void)tb_grid(buttons, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_EW));
    (void)tb_grid(
        tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Restore Defaults",
                                        .command = editor_on_dialog_defaults, .user = editor)),
        TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    (void)tb_grid_column_configure(
        buttons, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .minsize = EDITOR_PAD));
    (void)tb_grid(tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "OK",
                                                  .command = editor_on_dialog_ok, .user = editor,
                                                  .is_default = true)),
                  TB_TEMPORARY(tb_grid_options, .column = 2, .sticky = TB_STICKY_EW));
    (void)tb_grid(
        tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Cancel",
                                        .command = editor_on_dialog_cancel, .user = editor)),
        TB_TEMPORARY(tb_grid_options, .column = 3, .sticky = TB_STICKY_EW,
                     .padx = {EDITOR_GAP, EDITOR_GAP}));
    editor->dialog_apply =
        tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Apply",
                                        .command = editor_on_dialog_apply, .user = editor));
    (void)tb_grid(editor->dialog_apply,
                  TB_TEMPORARY(tb_grid_options, .column = 4, .sticky = TB_STICKY_EW));
    for (size_t column = 2; column <= 4; column++)
    {
        (void)tb_grid_column_configure(buttons, column,
                                       TB_TEMPORARY(tb_grid_track, .uniform = "answers"));
    }
    (void)tb_bind(dialog, TB_GUI_EVENT_KEY, editor_on_dialog_key, editor);
    (void)tb_widget_show_modal(dialog);
    (void)tb_widget_focus_default(dialog);
}

/* ---------------------------------------------------------------------------
 * The preferences, applied to what is on the screen.
 * ------------------------------------------------------------------------- */

static void editor_apply_preferences(text_editor *editor)
{
    const editor_preferences *const all = &editor->preferences;
    const tb_gui_appearance appearance = tb_setting_choice(all->appearance.setting) == 1
                                             ? TB_GUI_APPEARANCE_DARK
                                             : TB_GUI_APPEARANCE_LIGHT;
    const tb_gui_look *const current = tb_gui_look_of(editor->gui);
    char look[64] = {0};

    (void)tb_setting_text(all->look.setting, look, sizeof(look));
    if (current == NULL || !tb_str_equal(current->name, look) ||
        tb_gui_appearance_of(editor->gui) != appearance)
    {
        if (!tb_gui_set_look(editor->gui, look, appearance))
        {
            (void)tb_gui_set_look(editor->gui, TB_GUI_DEFAULT_LOOK, appearance);
        }
    }
    tb_gui_set_text_scale(editor->gui, (float)tb_setting_number(all->text_scale.setting));
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        if (editor->documents[slot].used)
        {
            editor_style_document(editor, &editor->documents[slot]);
        }
    }
    editor_read_colors(editor, tb_style_of(tb_gui_root(editor->gui))->text_color);
    (void)tb_menu_set_checked(editor->view_menu, editor->wrap_item,
                              tb_setting_boolean(all->word_wrap.setting));
    (void)tb_menu_set_checked(editor->view_menu, editor->numbers_item,
                              tb_setting_boolean(all->line_numbers.setting));
    (void)tb_menu_set_checked(editor->view_menu, editor->dark_item,
                              appearance == TB_GUI_APPEARANCE_DARK);
    editor->preferences_seen = editor_preferences_stamp(editor);
}

/* A preference the View menu turns on and off at once. */
static void editor_toggle(text_editor *editor, tb_setting *setting)
{
    if (tb_setting_type_of(setting) == TB_SETTING_CHOICE)
    {
        (void)tb_setting_set_choice(setting, tb_setting_choice(setting) == 1 ? 0 : 1);
    }
    else
    {
        (void)tb_setting_set_boolean(setting, !tb_setting_boolean(setting));
    }
    editor_apply_preferences(editor);
    editor_save_preferences(editor);
}

static void editor_on_toggle_wrap(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    editor_toggle(editor, editor->preferences.word_wrap.setting);
}

static void editor_on_toggle_numbers(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    editor_toggle(editor, editor->preferences.line_numbers.setting);
}

static void editor_on_toggle_dark(const tb_gui_event *event, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)event;
    editor_toggle(editor, editor->preferences.appearance.setting);
}

/* ---------------------------------------------------------------------------
 * Menus, the tool bar, and the status bar.
 * ------------------------------------------------------------------------- */

static void editor_on_about(const tb_gui_event *event, void *user)
{
    const text_editor *const editor = (const text_editor *)user;

    (void)event;
    (void)tb_gui_message_box(editor->gui, "Text Editor",
                             "A text editor made with Tenacious Badger's GUI: documents in tabs, "
                             "colors for C and JSON, Find and Replace, and preferences that are "
                             "kept.",
                             TB_MESSAGE_OK, NULL, NULL);
}

static size_t editor_item(tb_widget menu, const char *label, const char *accelerator,
                          tb_gui_callback *command, text_editor *editor)
{
    return tb_menu_add(menu,
                       TB_TEMPORARY(tb_menu_item_desc, .label = label, .accelerator = accelerator,
                                    .command = command, .user = editor));
}

static size_t editor_check_item(tb_widget menu, const char *label, tb_gui_callback *command,
                                text_editor *editor)
{
    return tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .kind = TB_MENU_ITEM_CHECK,
                                          .label = label, .command = command, .user = editor));
}

static void editor_separator(tb_widget menu)
{
    (void)tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .kind = TB_MENU_ITEM_SEPARATOR));
}

static void editor_build_menus(text_editor *editor, tb_widget root)
{
    const tb_widget bar = tb_menubar(root);
    editor->parts[0] = bar;
    const tb_widget file = tb_menu(bar);
    const tb_widget edit = tb_menu(bar);
    const tb_widget view = tb_menu(bar);
    const tb_widget help = tb_menu(bar);

    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW));
    (void)editor_item(file, "&New", "Ctrl+N", editor_on_new, editor);
    (void)editor_item(file, "&Open...", "Ctrl+O", editor_on_open, editor);
    (void)editor_item(file, "&Save", "Ctrl+S", editor_on_save, editor);
    (void)editor_item(file, "Save &As...", "Ctrl+Shift+S", editor_on_save_as, editor);
    (void)editor_item(file, "&Close", "Ctrl+W", editor_on_close, editor);
    editor_separator(file);
    (void)editor_item(file, "&Preferences...", "Ctrl+Shift+P", editor_on_preferences, editor);

    editor->edit_menu = edit;
    editor->undo_item = editor_item(edit, "&Undo", "Ctrl+Z", editor_on_undo, editor);
    editor->redo_item = editor_item(edit, "&Redo", "Ctrl+Y", editor_on_redo, editor);
    editor_separator(edit);
    (void)editor_item(edit, "Cu&t", "Ctrl+X", editor_on_cut, editor);
    (void)editor_item(edit, "&Copy", "Ctrl+C", editor_on_copy, editor);
    (void)editor_item(edit, "&Paste", "Ctrl+V", editor_on_paste, editor);
    (void)editor_item(edit, "Select &All", "Ctrl+A", editor_on_select_all, editor);
    editor_separator(edit);
    (void)editor_item(edit, "&Find...", "Ctrl+F", editor_on_find, editor);
    (void)editor_item(edit, "R&eplace...", "Ctrl+H", editor_on_replace_show, editor);
    (void)editor_item(edit, "Find &Next", "F3", editor_on_find_next, editor);
    (void)editor_item(edit, "Find Pre&vious", "Shift+F3", editor_on_find_previous, editor);

    editor->view_menu = view;
    editor->wrap_item = editor_check_item(view, "&Word Wrap", editor_on_toggle_wrap, editor);
    editor->numbers_item =
        editor_check_item(view, "&Line Numbers", editor_on_toggle_numbers, editor);
    editor_separator(view);
    editor->dark_item = editor_check_item(view, "&Dark", editor_on_toggle_dark, editor);

    (void)editor_item(help, "&About", NULL, editor_on_about, editor);
    (void)tb_menubar_add(bar, "&File", file);
    (void)tb_menubar_add(bar, "&Edit", edit);
    (void)tb_menubar_add(bar, "&View", view);
    (void)tb_menubar_add(bar, "&Help", help);
}

static void editor_build_tool_bar(text_editor *editor, tb_widget root, int32_t row)
{
    const tb_widget bar = tb_toolbar(root);
    int32_t column = 0;

    editor->parts[1] = bar;
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_EW));
    (void)editor_bar_button(bar, column, "New", editor_on_new, editor);
    column++;
    (void)editor_bar_button(bar, column, "Open", editor_on_open, editor);
    column++;
    (void)editor_bar_button(bar, column, "Save", editor_on_save, editor);
    column++;
    (void)tb_grid(
        tb_separator(bar, TB_TEMPORARY(tb_separator_desc, .orient = TB_GUI_ORIENT_VERTICAL)),
        TB_TEMPORARY(tb_grid_options, .column = column, .sticky = TB_STICKY_NS,
                     .padx = {0.0f, EDITOR_GAP}));
    column++;
    (void)editor_bar_button(bar, column, "Undo", editor_on_undo, editor);
    column++;
    (void)editor_bar_button(bar, column, "Redo", editor_on_redo, editor);
    column++;
    (void)editor_bar_button(bar, column, "Find", editor_on_find, editor);
    column++;
    (void)editor_bar_button(bar, column, "Preferences", editor_on_preferences, editor);
}

static tb_widget editor_status_label(tb_widget bar, int32_t column, const char *style)
{
    const tb_widget label = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));

    if (style != NULL)
    {
        tb_widget_set_style(label, style);
    }
    (void)tb_grid(
        label, TB_TEMPORARY(tb_grid_options, .column = column,
                            .sticky = column == 0 ? (uint32_t)TB_STICKY_W : (uint32_t)TB_STICKY_E,
                            .padx = {column == 0 ? 0.0f : EDITOR_PAD, 0.0f}));
    return label;
}

static void editor_build_status_bar(text_editor *editor, tb_widget root, int32_t row)
{
    const tb_widget bar = tb_statusbar(root);

    editor->parts[2] = bar;
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_EW));
    editor->status = editor_status_label(bar, 0, NULL);
    editor->position = editor_status_label(bar, 1, NULL);
    editor->language = editor_status_label(bar, 2, "Secondary.Label");
    editor->ending = editor_status_label(bar, 3, "Secondary.Label");
    editor->state = editor_status_label(bar, 4, "Secondary.Label");
    (void)tb_grid_column_configure(bar, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
}

/* ---------------------------------------------------------------------------
 * Each update: the bars follow the documents.
 * ------------------------------------------------------------------------- */

/* A document's scroll bar shows what of it is seen, and its gutter is as
 * wide as its largest line number. */
static void editor_follow_document(text_editor *editor, editor_document *document)
{
    tb_dock_panel_info panel = {0};
    tb_vec2 offset = {0};
    tb_vec2 content = {0};
    tb_vec2 view = {0};
    float first = 0.0f;
    float last = 1.0f;

    if (document->modified != document->titled_modified)
    {
        editor_title_document(editor, document);
    }
    /* A document behind another tab has no place to be asked about. */
    if (!tb_dock_panel_find(editor->dock, document->id, &panel) || !panel.selected ||
        !tb_text_box_scroll(document->box, &offset, &content, &view))
    {
        return;
    }
    if (content.y > view.y && content.y > 0.0f)
    {
        first = fminf(fmaxf(offset.y / content.y, 0.0f), 1.0f);
        last = fminf(fmaxf((offset.y + view.y) / content.y, first), 1.0f);
    }
    if (first != document->bar_first || last != document->bar_last)
    {
        (void)tb_scrollbar_set(document->bar, first, last);
        document->bar_first = first;
        document->bar_last = last;
    }
    /* Room for the digits of the last line's number, and one more: found
     * again when the text changed, not each update. */
    if (document->gutter_width == 0.0f || document->lines_changed)
    {
        const tb_text text = tb_widget_text(document->box);
        char widest[24] = {0};
        size_t lines = 0;
        size_t column = 0;
        document->lines_changed = false;
        tb_gui_text_position(text, text.length, &lines, &column);
        size_t digits = 2;
        for (size_t rest = lines; rest >= 100; rest /= 10)
        {
            digits++;
        }
        memset(widest, '0', digits);
        const tb_gui_text_block block = {.text = tb_text_make(widest, digits),
                                         .font = editor_font(editor)};
        const float width =
            ceilf(tb_gui_measure_text(editor->gui, &block).x) + 2.0f * EDITOR_GUTTER_PAD;
        if (width != document->gutter_width)
        {
            const tb_gui_value value = tb_gui_float(width);
            (void)tb_widget_set(document->gutter, "width", &value);
            document->gutter_width = width;
        }
    }
}

/* The status bar says where the caret is, and what the document is. */
static void editor_follow_status(text_editor *editor)
{
    const editor_document *const document = editor_current(editor);
    char text[EDITOR_TEXT_CAPACITY] = {0};
    size_t caret = 0;
    size_t anchor = 0;

    if (document == NULL || !tb_widget_selection(document->box, &caret, &anchor))
    {
        return;
    }
    const tb_text all = tb_widget_text(document->box);
    if (caret != editor->shown_caret || all.length != editor->shown_length ||
        editor->current != editor->shown_slot)
    {
        size_t line = 0;
        size_t column = 0;
        tb_gui_text_position(all, caret, &line, &column);
        (void)tb_fmt_buffer(text, sizeof(text), "Ln %zu, Col %zu", line, column);
        editor_set_label(editor->position, text);
        editor->shown_caret = caret;
        editor->shown_length = all.length;
        editor->shown_slot = editor->current;
    }
    editor_set_label(editor->language, text_language_name(document->language));
    editor_set_label(editor->ending, document->crlf ? "CRLF" : "LF");
    editor_set_label(editor->state, document->modified ? "Modified" : "Saved");
    const bool undo = tb_widget_undo_count(document->box) > 0;
    const bool redo = tb_widget_redo_count(document->box) > 0;
    if (undo != editor->shown_undo || redo != editor->shown_redo)
    {
        (void)tb_menu_set_item_enabled(editor->edit_menu, editor->undo_item, undo);
        (void)tb_menu_set_item_enabled(editor->edit_menu, editor->redo_item, redo);
        editor->shown_undo = undo;
        editor->shown_redo = redo;
    }
}

/* Every update (tb_gui_every()). */
static void editor_tick(tb_gui *gui, double seconds, void *user)
{
    text_editor *const editor = (text_editor *)user;

    (void)seconds;
    /* A host, or the View menu, changed a setting: the screen follows. */
    if (editor_preferences_stamp(editor) != editor->preferences_seen)
    {
        editor_apply_preferences(editor);
    }
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        if (editor->documents[slot].used)
        {
            editor_follow_document(editor, &editor->documents[slot]);
        }
    }
    editor_follow_status(editor);
    if (tb_widget_alive(editor->focus_wanted) && tb_widget_focus(editor->focus_wanted))
    {
        editor->focus_wanted = TB_WIDGET_NONE;
    }
    if (tb_widget_alive(editor->dialog))
    {
        tb_widget_set_enabled(editor->dialog_apply, tb_gui_settings_pending(gui));
    }
}

/* ---------------------------------------------------------------------------
 * The editor, made.
 * ------------------------------------------------------------------------- */

static const char editor_sample_c[] =
    "/* A sample to show the editor's colors. Type in it: Ctrl+Z takes an\n"
    " * edit back, Ctrl+F finds, and File > Open reads a file of your own. */\n"
    "#include <stdio.h>\n"
    "\n"
    "#define GREETINGS 3\n"
    "\n"
    "typedef struct badger\n"
    "{\n"
    "    const char *name;\n"
    "    size_t burrows; /* dug so far */\n"
    "} badger;\n"
    "\n"
    "static int greet(const badger *who, int times)\n"
    "{\n"
    "    for (int index = 0; index < times; index++)\n"
    "    {\n"
    "        printf(\"%s has dug %zu burrows.\\n\", who->name, who->burrows);\n"
    "    }\n"
    "    return times > 0 ? 0 : 1;\n"
    "}\n"
    "\n"
    "int main(void)\n"
    "{\n"
    "    const badger tenacious = {.name = \"Tenacious\", .burrows = 0x2a};\n"
    "\n"
    "    return greet(&tenacious, GREETINGS);\n"
    "}\n";

static const char editor_sample_json[] =
    "{\n"
    "    \"name\": \"Tenacious Badger\",\n"
    "    \"kind\": \"app\",\n"
    "    \"version\": \"0.1.0\",\n"
    "    \"window\": {\"width\": 1280, \"height\": 720, \"resizable\": true},\n"
    "    \"features\": [\"gui\", \"audio\", \"scripting\"],\n"
    "    \"publisher\": null\n"
    "}\n";

text_editor *text_editor_create(tb_gui *gui, const text_editor_options *options)
{
    const text_editor_options chosen =
        options != NULL ? *options : TB_LITERAL(text_editor_options){0};
    text_editor *const editor = (text_editor *)tb_calloc(1, sizeof(*editor));
    const tb_widget root = tb_gui_root(gui);

    TB_ASSERT(gui != NULL);
    editor->gui = gui;
    editor->current = SIZE_MAX;
    editor->shown_slot = SIZE_MAX;
    editor->settings = tb_settings_create();
    editor->settings_path =
        chosen.settings_path != NULL ? tb_str_dup(NULL, chosen.settings_path) : NULL;
    editor->directory = chosen.directory != NULL ? tb_str_dup(NULL, chosen.directory) : NULL;
    editor_define_preferences(editor, &chosen);
    if (editor->settings_path != NULL)
    {
        /* None yet is the usual answer before the first save. */
        (void)tb_settings_load_file(
            editor->settings, TB_SETTING_LAYER_PLAYER_FILE,
            TB_LITERAL(tb_path_view){editor->settings_path, tb_str_length(editor->settings_path)},
            NULL, NULL);
    }
    tb_gui_revert_settings(gui);

    editor_build_menus(editor, root);
    editor_build_tool_bar(editor, root, 1);
    editor->dock =
        tb_dock(root, TB_TEMPORARY(tb_dock_desc, .command = editor_on_dock, .user = editor));
    (void)tb_grid(editor->dock, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 2, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    editor_build_find_bar(editor, root, 3);
    editor_build_status_bar(editor, root, 4);
    editor->parts[3] = editor->dock;
    editor->parts[4] = editor->find_bar;
    editor_apply_preferences(editor);
    if (chosen.samples)
    {
        const size_t json = editor_new_document(editor, NULL, editor_sample_json, false);
        const size_t code = editor_new_document(editor, NULL, editor_sample_c, false);
        if (json != SIZE_MAX && code != SIZE_MAX)
        {
            editor_name_document(editor, &editor->documents[json], "project.json");
            editor_name_document(editor, &editor->documents[code], "sample.c");
        }
    }
    else
    {
        (void)editor_new_document(editor, NULL, "", false);
    }
    editor->tick = tb_gui_every(gui, 0.0, editor_tick, editor);
    return editor;
}

void text_editor_destroy(text_editor *editor)
{
    if (editor == NULL)
    {
        return;
    }
    (void)tb_gui_timer_cancel(editor->tick);
    (void)tb_gui_timer_cancel(editor->message);
    /* Every widget it made is given the editor: they go before it does. */
    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        if (editor->documents[slot].used)
        {
            tb_widget_destroy(editor->documents[slot].panel);
            tb_str_free(NULL, editor->documents[slot].path);
        }
    }
    tb_widget_destroy(editor->dialog);
    for (size_t part = 0; part < EDITOR_PARTS; part++)
    {
        tb_widget_destroy(editor->parts[part]);
    }
    /* The variables let go of the settings before the settings go. */
    const editor_preference *list[16] = {0};
    const size_t count = editor_preference_list(editor, list, EDITOR_COUNT_OF(list));
    for (size_t index = 0; index < count; index++)
    {
        TB_ASSERT(list[index] != NULL);
        tb_var_destroy(list[index]->variable);
    }
    tb_settings_destroy(editor->settings);
    tb_str_free(NULL, editor->settings_path);
    tb_str_free(NULL, editor->directory);
    tb_free(editor);
}

/* ---------------------------------------------------------------------------
 * What a host and a test ask of it.
 * ------------------------------------------------------------------------- */

size_t text_editor_document_count(const text_editor *editor)
{
    size_t count = 0;

    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        count += editor->documents[slot].used ? 1u : 0u;
    }
    return count;
}

size_t text_editor_current(const text_editor *editor)
{
    return editor->current < EDITOR_MOST_DOCUMENTS && editor->documents[editor->current].used
               ? editor->current
               : SIZE_MAX;
}

size_t text_editor_document_at(const text_editor *editor, size_t nth)
{
    size_t seen = 0;

    for (size_t slot = 0; slot < EDITOR_MOST_DOCUMENTS; slot++)
    {
        if (!editor->documents[slot].used)
        {
            continue;
        }
        if (seen == nth)
        {
            return slot;
        }
        seen++;
    }
    return SIZE_MAX;
}

tb_widget text_editor_text_box(const text_editor *editor, size_t slot)
{
    return slot < EDITOR_MOST_DOCUMENTS && editor->documents[slot].used
               ? editor->documents[slot].box
               : TB_WIDGET_NONE;
}

const char *text_editor_path(const text_editor *editor, size_t slot)
{
    return slot < EDITOR_MOST_DOCUMENTS && editor->documents[slot].used &&
                   editor->documents[slot].path != NULL
               ? editor->documents[slot].path
               : "";
}

bool text_editor_modified(const text_editor *editor, size_t slot)
{
    return slot < EDITOR_MOST_DOCUMENTS && editor->documents[slot].used &&
           editor->documents[slot].modified;
}

tb_widget text_editor_widget(const text_editor *editor, const char *name)
{
    const struct
    {
        const char *name;
        tb_widget widget;
    } parts[] = {{"dock", editor->dock},
                 {"find_bar", editor->find_bar},
                 {"find", editor->find},
                 {"replace", editor->replace},
                 {"matches", editor->matches},
                 {"status", editor->status},
                 {"position", editor->position},
                 {"language", editor->language},
                 {"state", editor->state},
                 {"preferences", editor->dialog},
                 {"preferences_error", editor->dialog_error},
                 {"edit_menu", editor->edit_menu}};

    for (size_t index = 0; index < EDITOR_COUNT_OF(parts); index++)
    {
        if (tb_str_equal(parts[index].name, name))
        {
            return parts[index].widget;
        }
    }
    return TB_WIDGET_NONE;
}

tb_settings *text_editor_settings(text_editor *editor)
{
    return editor->settings;
}

bool text_editor_wants_escape(const text_editor *editor)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(editor->gui, &stats);
    return tb_widget_alive(stats.modal) || tb_widget_alive(stats.popup) ||
           tb_widget_visible(editor->find_bar);
}
