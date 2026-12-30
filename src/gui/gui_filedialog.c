/* File dialogs: to open a file, to save one, and to choose a folder. Each
 * is a file browser between a list of places and a row of fields, shown
 * modally over the root as a message dialog is, and answered with a path,
 * or with none when it is cancelled. The engine draws it: no dialog of the
 * operating system is asked for, so it is the same on every platform. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/str.h"

#include <stddef.h>
#include <string.h>

/* The most filters and places a dialog has. */
#define TB_GUI_DIALOG_MOST_FILTERS 16
#define TB_GUI_DIALOG_MOST_PLACES 6
/* Units around its parts, between them, and its list of places' width. */
#define TB_GUI_DIALOG_PADDING 16.0f
#define TB_GUI_DIALOG_GAP 8.0f
#define TB_GUI_DIALOG_PLACES_WIDTH 140.0f
/* Rows its browser shows. */
#define TB_GUI_DIALOG_ROWS 12
/* Bytes of a filter's label with its patterns. */
#define TB_GUI_DIALOG_LABEL 128u

typedef struct tb_gui_chooser
{
    tb_widget self;
    tb_file_dialog_mode mode;
    tb_file_dialog_callback *callback;
    void *user;
    tb_widget browser;
    tb_widget name;
    tb_widget filter;
    tb_widget places;
    tb_widget confirm; /* the question about a file in the way; none otherwise */
    char *patterns[TB_GUI_DIALOG_MOST_FILTERS]; /* owned */
    size_t filter_count;
    char *place_paths[TB_GUI_DIALOG_MOST_PLACES]; /* owned */
    size_t place_count;
    char *extension; /* owned; added to a name saved without one; NULL for none */
    char *pending;   /* owned: the path a question was asked about */
    bool no_confirm;
} tb_gui_chooser;

static const tb_widget_class *tb_gui_file_dialog_kind_of(void);

static tb_gui_chooser *tb_gui_file_dialog_of(tb_widget widget)
{
    if (tb_widget_class_of(widget) != tb_gui_file_dialog_kind_of())
    {
        return NULL;
    }
    return (tb_gui_chooser *)tb_widget_data(widget);
}

static void tb_gui_file_dialog_destroy(tb_widget widget, void *data)
{
    tb_gui_chooser *const dialog = (tb_gui_chooser *)data;

    (void)widget;
    /* A question still asked would answer a dialog that is gone. */
    tb_widget_destroy(dialog->confirm);
    for (size_t index = 0; index < dialog->filter_count; index++)
    {
        tb_blocks_free(&widget.gui->blocks, dialog->patterns[index]);
    }
    for (size_t index = 0; index < dialog->place_count; index++)
    {
        tb_blocks_free(&widget.gui->blocks, dialog->place_paths[index]);
    }
    tb_blocks_free(&widget.gui->blocks, dialog->extension);
    tb_blocks_free(&widget.gui->blocks, dialog->pending);
    *dialog = TB_LITERAL(tb_gui_chooser) TB_ZERO;
}

/* What a layout file cannot hold yet (tb_widget_class::unsaved). */
static const char *tb_gui_file_dialog_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)data;

    (void)widget;
    return tb_widget_alive(dialog->browser) ? "a file dialog's answer" : NULL;
}

static const tb_widget_class tb_gui_file_dialog_kind = {.name = "filedialog",
                                                        .data_size = sizeof(tb_gui_chooser),
                                                        .mouse_filter = TB_GUI_MOUSE_PASS,
                                                        .role = TB_GUI_ROLE_DIALOG,
                                                        .destroy = tb_gui_file_dialog_destroy,
                                                        .unsaved = tb_gui_file_dialog_unsaved};

static const tb_widget_class *tb_gui_file_dialog_kind_of(void)
{
    return &tb_gui_file_dialog_kind;
}

const tb_widget_class *tb_file_dialog_class(void)
{
    return &tb_gui_file_dialog_kind;
}

void tb_gui_register_file_dialog(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_file_dialog_kind);
}

/* The memory of the GUI a dialog is of. A function that answers a dialog,
 * which destroys it, takes a copy first for what it releases after. */
static const tb_blocks *tb_gui_chooser_blocks(const tb_gui_chooser *dialog)
{
    return &dialog->self.gui->blocks;
}

/* Answer a dialog: it ends, is destroyed, and its callback is called with
 * the path, or with NULL when it was cancelled. */
static void tb_gui_file_dialog_answer(tb_gui_chooser *dialog, const char *path)
{
    tb_file_dialog_callback *const callback = dialog->callback;
    void *const user = dialog->user;
    const tb_widget widget = dialog->self;
    const tb_blocks blocks = *tb_gui_chooser_blocks(dialog);
    char *const answer = path != NULL ? tb_blocks_copy_string(&blocks, path) : NULL;

    tb_widget_end_modal(widget);
    tb_widget_destroy(widget);
    if (callback != NULL)
    {
        callback(answer, user);
    }
    tb_blocks_free(&blocks, answer);
}

static void tb_gui_file_dialog_say(tb_gui_chooser *dialog, const char *text)
{
    dialog->confirm = tb_gui_message_box(dialog->self.gui, NULL, text, TB_MESSAGE_OK, NULL, NULL);
}

/* The answer to "replace it?": yes saves over the file asked about. */
static void tb_gui_file_dialog_on_replace(tb_message_result result, void *user)
{
    tb_gui_chooser *const dialog = (tb_gui_chooser *)user;
    const tb_blocks blocks = *tb_gui_chooser_blocks(dialog);
    char *const path = dialog->pending;

    dialog->pending = NULL;
    dialog->confirm = TB_WIDGET_NONE;
    if (result == TB_MESSAGE_RESULT_YES)
    {
        tb_gui_file_dialog_answer(dialog, path);
    }
    tb_blocks_free(&blocks, path);
}

/* Whether a path's last part has an extension. */
static bool tb_gui_file_dialog_has_extension(const char *path)
{
    tb_path_parts parts = TB_ZERO;

    return tb_path_parse(tb_fs_native_style(), TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                         &parts) == TB_PATH_OK &&
           parts.extension.length > 0;
}

/* A name was given to save as: with the dialog's extension when it has
 * none, and asked about when a file of that name is there. */
static void tb_gui_file_dialog_save(tb_gui_chooser *dialog, const char *path)
{
    const tb_blocks blocks = *tb_gui_chooser_blocks(dialog);
    char *whole = NULL;
    const char *target = path;
    tb_fs_info info = TB_ZERO;

    if (dialog->extension != NULL && !tb_gui_file_dialog_has_extension(path))
    {
        const size_t length = tb_str_length(path) + tb_str_length(dialog->extension);
        whole = (char *)tb_blocks_alloc(&blocks, length + 1);
        (void)tb_fmt_buffer(whole, length + 1, "%s%s", path, dialog->extension);
        target = whole;
    }
    const tb_fs_result found =
        tb_fs_query(TB_LITERAL(tb_path_view){target, tb_str_length(target)}, &info);
    if (found == TB_FS_OK && info.kind == TB_FS_DIRECTORY)
    {
        (void)tb_file_browser_set_directory(dialog->browser, target);
    }
    else if (found == TB_FS_OK && !dialog->no_confirm)
    {
        tb_blocks_free(&blocks, dialog->pending);
        dialog->pending = tb_blocks_copy_string(&blocks, target);
        dialog->confirm = tb_gui_message_box(
            dialog->self.gui, "Replace the file?",
            "A file of that name is there already. Saving replaces what it holds.",
            TB_MESSAGE_YES_NO, tb_gui_file_dialog_on_replace, dialog);
    }
    else
    {
        tb_gui_file_dialog_answer(dialog, target);
    }
    tb_blocks_free(&blocks, whole);
}

/* The name typed, without the spaces around it; the caller frees it. NULL
 * when nothing is typed. */
static char *tb_gui_file_dialog_typed(const tb_gui_chooser *dialog)
{
    tb_text typed = tb_widget_text(dialog->name);

    while (typed.length > 0 && typed.bytes[0] == ' ')
    {
        typed.bytes++;
        typed.length--;
    }
    while (typed.length > 0 && typed.bytes[typed.length - 1] == ' ')
    {
        typed.length--;
    }
    if (typed.length == 0)
    {
        return NULL;
    }
    char *const copy = (char *)tb_blocks_alloc(tb_gui_chooser_blocks(dialog), typed.length + 1);
    memcpy(copy, typed.bytes, typed.length);
    copy[typed.length] = '\0';
    return copy;
}

/* The entry chosen in the browser: its index, or SIZE_MAX for none. */
static size_t tb_gui_file_dialog_chosen(const tb_gui_chooser *dialog)
{
    size_t chosen = SIZE_MAX;

    return tb_file_browser_selection(dialog->browser, &chosen, 1) > 0 ? chosen : SIZE_MAX;
}

/* What the button that opens, saves or chooses does. */
static void tb_gui_file_dialog_accept(tb_gui_chooser *dialog)
{
    tb_fs_result found = TB_ZERO;
    const tb_blocks blocks = *tb_gui_chooser_blocks(dialog);
    char *typed = tb_gui_file_dialog_typed(dialog);
    char *directory = NULL;
    char *path = NULL;
    tb_fs_info info = TB_ZERO;
    const tb_text shown = tb_file_browser_directory(dialog->browser);

    directory = (char *)tb_blocks_alloc(&blocks, shown.length + 1);
    memcpy(directory, shown.bytes, shown.length);
    directory[shown.length] = '\0';
    if (typed == NULL)
    {
        tb_file_entry entry = TB_ZERO;
        const size_t chosen = tb_gui_file_dialog_chosen(dialog);
        if (dialog->mode == TB_FILE_DIALOG_FOLDER)
        {
            /* Nothing named: the folder shown is the one chosen. */
            tb_gui_file_dialog_answer(dialog, directory);
            goto done;
        }
        if (!tb_file_browser_entry(dialog->browser, chosen, &entry))
        {
            goto done;
        }
        typed = (char *)tb_blocks_alloc(&blocks, entry.name.length + 1);
        memcpy(typed, entry.name.bytes, entry.name.length);
        typed[entry.name.length] = '\0';
    }
    path = tb_gui_path_under(&blocks, directory, tb_text_from_cstr(typed));
    if (path == NULL)
    {
        tb_gui_file_dialog_say(dialog, "That is not a name a file can have.");
        goto done;
    }
    found = tb_fs_query(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &info);
    if (dialog->mode == TB_FILE_DIALOG_FOLDER)
    {
        if (found == TB_FS_OK && info.kind == TB_FS_DIRECTORY)
        {
            tb_gui_file_dialog_answer(dialog, path);
        }
        else
        {
            tb_gui_file_dialog_say(dialog, "There is no folder of that name.");
        }
        goto done;
    }
    if (found == TB_FS_OK && info.kind == TB_FS_DIRECTORY)
    {
        /* A folder named where a file is wanted is gone into. */
        if (tb_file_browser_set_directory(dialog->browser, path))
        {
            (void)tb_widget_set_text(dialog->name, "");
        }
        goto done;
    }
    if (dialog->mode == TB_FILE_DIALOG_SAVE)
    {
        tb_gui_file_dialog_save(dialog, path);
        goto done;
    }
    if (found == TB_FS_OK)
    {
        tb_gui_file_dialog_answer(dialog, path);
    }
    else
    {
        tb_gui_file_dialog_say(dialog, "There is no file of that name.");
    }
done:
    tb_blocks_free(&blocks, typed);
    tb_blocks_free(&blocks, directory);
    tb_blocks_free(&blocks, path);
}

/* ---------------------------------------------------------------------------
 * Its parts' commands.
 * ------------------------------------------------------------------------- */

static void tb_gui_file_dialog_on_accept(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_gui_file_dialog_accept((tb_gui_chooser *)user);
}

static void tb_gui_file_dialog_on_cancel(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_gui_file_dialog_answer((tb_gui_chooser *)user, NULL);
}

static void tb_gui_file_dialog_on_back(const tb_gui_event *event, void *user)
{
    tb_gui_accept_event(event);
    tb_gui_file_dialog_answer((tb_gui_chooser *)user, NULL);
}

/* Escape cancels at once, wherever the focus is: a list that has the keys
 * would otherwise take the first press to let them go. */
static void tb_gui_file_dialog_on_key(const tb_gui_event *event, void *user)
{
    if (event->key == TB_KEY_ESCAPE)
    {
        tb_gui_accept_event(event);
        tb_gui_file_dialog_answer((tb_gui_chooser *)user, NULL);
    }
}

/* Enter in the name field does what the button does. */
static void tb_gui_file_dialog_on_name_key(const tb_gui_event *event, void *user)
{
    if (event->key == TB_KEY_ENTER)
    {
        tb_gui_accept_event(event);
        tb_gui_file_dialog_accept((tb_gui_chooser *)user);
    }
}

/* An entry was chosen: its name is the name proposed, a file's where a
 * file is wanted and a folder's where a folder is. */
static void tb_gui_file_dialog_on_select(const tb_gui_event *event, void *user)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)user;
    tb_file_entry entry = TB_ZERO;

    (void)event;
    if (!tb_file_browser_entry(dialog->browser, tb_gui_file_dialog_chosen(dialog), &entry) ||
        entry.directory != (dialog->mode == TB_FILE_DIALOG_FOLDER))
    {
        return;
    }
    char *const name =
        (char *)tb_blocks_alloc(tb_gui_chooser_blocks(dialog), entry.name.length + 1);
    memcpy(name, entry.name.bytes, entry.name.length);
    name[entry.name.length] = '\0';
    (void)tb_widget_set_text(dialog->name, name);
    tb_blocks_free(tb_gui_chooser_blocks(dialog), name);
}

/* A file was activated, by a double click or Enter: it is the answer. */
static void tb_gui_file_dialog_on_activate(const tb_gui_event *event, void *user)
{
    tb_gui_chooser *const dialog = (tb_gui_chooser *)user;

    tb_gui_file_dialog_on_select(event, user);
    tb_gui_file_dialog_accept(dialog);
}

/* Another folder is shown: a folder's name proposed is of the one left. */
static void tb_gui_file_dialog_on_directory(const tb_gui_event *event, void *user)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)user;

    (void)event;
    if (dialog->mode == TB_FILE_DIALOG_FOLDER && tb_widget_alive(dialog->name) &&
        tb_file_browser_loading(dialog->browser))
    {
        (void)tb_widget_set_text(dialog->name, "");
    }
}

static void tb_gui_file_dialog_on_filter(const tb_gui_event *event, void *user)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)user;
    tb_gui_value current = TB_ZERO;

    if (tb_widget_get(event->widget, "current", &current) && current.integer >= 0 &&
        (size_t)current.integer < dialog->filter_count)
    {
        (void)tb_file_browser_set_patterns(dialog->browser, dialog->patterns[current.integer]);
    }
}

static void tb_gui_file_dialog_on_place(const tb_gui_event *event, void *user)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)user;
    const size_t place = tb_listbox_active(event->widget);

    if (place < dialog->place_count)
    {
        (void)tb_file_browser_set_directory(dialog->browser, dialog->place_paths[place]);
    }
}

static void tb_gui_file_dialog_on_new_folder(const tb_gui_event *event, void *user)
{
    const tb_gui_chooser *const dialog = (const tb_gui_chooser *)user;

    (void)event;
    if (tb_file_browser_make_directory(dialog->browser, NULL))
    {
        (void)tb_file_browser_rename(dialog->browser, tb_file_browser_active(dialog->browser));
    }
}

/* ---------------------------------------------------------------------------
 * Its parts, made.
 * ------------------------------------------------------------------------- */

/* A place to go to, when the file system has it. */
static void tb_gui_file_dialog_add_place(tb_gui_chooser *dialog, const char *label,
                                         const char *path)
{
    if (path == NULL || path[0] == '\0' || dialog->place_count == TB_GUI_DIALOG_MOST_PLACES)
    {
        return;
    }
    dialog->place_paths[dialog->place_count] =
        tb_blocks_copy_string(tb_gui_chooser_blocks(dialog), path);
    dialog->place_count++;
    (void)tb_listbox_insert(dialog->places, SIZE_MAX, label);
}

static void tb_gui_file_dialog_add_location(tb_gui_chooser *dialog, const char *label,
                                            tb_fs_location location)
{
    size_t required = 0;

    (void)tb_fs_get_location(location, NULL, 0, &required);
    if (required == 0)
    {
        return;
    }
    char *const path = (char *)tb_blocks_alloc(tb_gui_chooser_blocks(dialog), required);
    if (tb_fs_get_location(location, path, required, &required) == TB_FS_OK)
    {
        tb_gui_file_dialog_add_place(dialog, label, path);
    }
    tb_blocks_free(tb_gui_chooser_blocks(dialog), path);
}

/* The places every platform has: where the program runs, where it is, and
 * the user's directories the engine knows. */
static void tb_gui_file_dialog_make_places(tb_gui_chooser *dialog, tb_widget parent,
                                           const char *first)
{
    const size_t length = tb_process_current_directory(NULL, 0);

    dialog->places = tb_listbox(
        parent, TB_TEMPORARY(tb_listbox_desc, .selectmode = TB_LISTBOX_SINGLE,
                             .width = TB_GUI_DIALOG_PLACES_WIDTH, .height = TB_GUI_DIALOG_ROWS,
                             .command = tb_gui_file_dialog_on_place, .user = dialog));
    tb_widget_set_name(dialog->places, "places");
    (void)tb_grid(dialog->places, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NS,
                                               .padx = {0.0f, TB_GUI_DIALOG_GAP}));
    tb_gui_file_dialog_add_place(dialog, "Starting folder", first);
    if (length > 0)
    {
        char *const current = (char *)tb_blocks_alloc(tb_gui_chooser_blocks(dialog), length + 1);
        if (tb_process_current_directory(current, length + 1) == length)
        {
            tb_gui_file_dialog_add_place(dialog, "Working folder", current);
        }
        tb_blocks_free(tb_gui_chooser_blocks(dialog), current);
    }
    tb_gui_file_dialog_add_location(dialog, "Program", TB_FS_EXECUTABLE);
    tb_gui_file_dialog_add_location(dialog, "User data", TB_FS_USER_DATA);
    tb_gui_file_dialog_add_location(dialog, "Settings", TB_FS_USER_CONFIG);
    tb_gui_file_dialog_add_location(dialog, "Temporary", TB_FS_TEMP);
}

/* The row of the name and the filters. */
static void tb_gui_file_dialog_make_fields(tb_gui_chooser *dialog, tb_widget row,
                                           const tb_file_dialog_desc *desc)
{
    const char *labels[TB_GUI_DIALOG_MOST_FILTERS] = {0};
    char texts[TB_GUI_DIALOG_MOST_FILTERS][TB_GUI_DIALOG_LABEL] = {{0}};
    const tb_widget label = tb_label(
        row, TB_TEMPORARY(tb_label_desc,
                          .text = desc->mode == TB_FILE_DIALOG_FOLDER ? "Folder:" : "Name:"));

    (void)tb_grid(label, TB_TEMPORARY(tb_grid_options, .padx = {0.0f, TB_GUI_DIALOG_GAP}));
    dialog->name = tb_entry(row, TB_TEMPORARY(tb_entry_desc, .width = 30));
    tb_widget_set_name(dialog->name, "name");
    (void)tb_bind(dialog->name, TB_GUI_EVENT_KEY, tb_gui_file_dialog_on_name_key, dialog);
    (void)tb_grid(dialog->name, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_EW));
    (void)tb_grid_column_configure(row, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    if (desc->name != NULL)
    {
        (void)tb_widget_set_text(dialog->name, desc->name);
    }
    for (size_t index = 0; index < desc->filter_count && index < TB_GUI_DIALOG_MOST_FILTERS;
         index++)
    {
        const tb_file_filter *const filter = &desc->filters[index];
        const char *const patterns = filter->patterns != NULL ? filter->patterns : "*";
        (void)tb_fmt_buffer(texts[index], sizeof(texts[index]), "%s (%s)",
                            filter->label != NULL ? filter->label : "Files", patterns);
        labels[index] = texts[index];
        dialog->patterns[index] = tb_blocks_copy_string(tb_gui_chooser_blocks(dialog), patterns);
        dialog->filter_count++;
    }
    if (dialog->filter_count > 0)
    {
        dialog->filter =
            tb_combobox(row, TB_TEMPORARY(tb_combobox_desc, .values = labels,
                                          .value_count = dialog->filter_count, .current = 0,
                                          .command = tb_gui_file_dialog_on_filter, .user = dialog));
        tb_widget_set_name(dialog->filter, "filters");
        (void)tb_grid(dialog->filter, TB_TEMPORARY(tb_grid_options, .column = 2,
                                                   .padx = {TB_GUI_DIALOG_GAP, 0.0f}));
    }
}

/* The row of buttons: a new folder at the left, the answer at the right. */
static tb_widget tb_gui_file_dialog_make_buttons(tb_gui_chooser *dialog, tb_widget row,
                                                 tb_file_dialog_mode mode)
{
    const char *const accept =
        mode == TB_FILE_DIALOG_SAVE ? "Save" : (mode == TB_FILE_DIALOG_FOLDER ? "Choose" : "Open");
    const tb_widget folder =
        tb_button(row, TB_TEMPORARY(tb_button_desc, .text = "New Folder",
                                    .command = tb_gui_file_dialog_on_new_folder, .user = dialog));
    const tb_widget yes = tb_button(row, TB_TEMPORARY(tb_button_desc, .text = accept,
                                                      .command = tb_gui_file_dialog_on_accept,
                                                      .user = dialog, .is_default = true));
    const tb_widget no =
        tb_button(row, TB_TEMPORARY(tb_button_desc, .text = "Cancel",
                                    .command = tb_gui_file_dialog_on_cancel, .user = dialog));

    tb_widget_set_name(folder, "new_folder");
    tb_widget_set_name(yes, "accept");
    tb_widget_set_name(no, "cancel");
    (void)tb_grid(folder, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    tb_widget_set_visible(folder, mode != TB_FILE_DIALOG_OPEN);
    (void)tb_grid_column_configure(row, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(yes, TB_TEMPORARY(tb_grid_options, .column = 2, .sticky = TB_STICKY_EW));
    (void)tb_grid(no, TB_TEMPORARY(tb_grid_options, .column = 3, .sticky = TB_STICKY_EW,
                                   .padx = {TB_GUI_DIALOG_GAP, 0.0f}));
    (void)tb_grid_column_configure(row, 2, TB_TEMPORARY(tb_grid_track, .uniform = "answers"));
    (void)tb_grid_column_configure(row, 3, TB_TEMPORARY(tb_grid_track, .uniform = "answers"));
    return yes;
}

static const char *tb_gui_file_dialog_title(const tb_file_dialog_desc *desc)
{
    if (desc->title != NULL)
    {
        return desc->title;
    }
    switch (desc->mode)
    {
    case TB_FILE_DIALOG_SAVE:
        return "Save As";
    case TB_FILE_DIALOG_FOLDER:
        return "Choose a Folder";
    case TB_FILE_DIALOG_OPEN:
        break;
    }
    return "Open";
}

tb_widget tb_gui_file_dialog(tb_gui *gui, const tb_file_dialog_desc *desc)
{
    const tb_file_dialog_desc chosen =
        desc != NULL ? *desc : TB_LITERAL(tb_file_dialog_desc) TB_ZERO;
    const tb_widget root = tb_gui_root(gui);
    size_t columns = 0;
    size_t rows = 0;

    TB_ASSERT(gui != NULL);
    TB_ASSERT(chosen.filters != NULL || chosen.filter_count == 0);
    /* Over every cell of the root's grid, in their middle. */
    tb_gui_layout(gui);
    tb_grid_size(root, &columns, &rows);
    const tb_widget widget = tb_widget_create(root, &tb_gui_file_dialog_kind);
    tb_gui_chooser *const dialog = tb_gui_file_dialog_of(widget);
    TB_ASSERT(dialog != NULL);
    dialog->self = widget;
    dialog->mode = chosen.mode;
    dialog->callback = chosen.callback;
    dialog->user = chosen.user;
    dialog->no_confirm = chosen.no_overwrite_confirm;
    dialog->extension = chosen.default_extension != NULL && chosen.default_extension[0] != '\0'
                            ? tb_blocks_copy_string(&gui->blocks, chosen.default_extension)
                            : NULL;
    (void)tb_grid(widget, TB_TEMPORARY(tb_grid_options, .row_span = rows > 0 ? (int32_t)rows : 1,
                                       .column_span = columns > 0 ? (int32_t)columns : 1,
                                       .sticky = TB_STICKY_NSEW));
    tb_grid_anchor(widget, TB_GUI_ANCHOR_CENTER);
    const tb_widget box =
        tb_frame(widget, TB_TEMPORARY(tb_frame_desc, .padding = TB_GUI_DIALOG_PADDING,
                                      .background = true, .border = true));
    tb_widget_set_style(box, "Dialog.Frame");
    (void)tb_grid(box, NULL);

    const tb_widget title =
        tb_label(box, TB_TEMPORARY(tb_label_desc, .text = tb_gui_file_dialog_title(&chosen)));
    tb_widget_set_style(title, "Title.Label");
    (void)tb_grid(title, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W,
                                      .pady = {0.0f, TB_GUI_DIALOG_GAP}));

    const tb_widget body = tb_frame(box, NULL);
    (void)tb_grid(body, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(body, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(body, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    const tb_widget fields = tb_frame(box, NULL);
    (void)tb_grid(fields, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_EW,
                                       .pady = {TB_GUI_DIALOG_GAP, TB_GUI_DIALOG_GAP}));
    tb_gui_file_dialog_make_fields(dialog, fields, &chosen);
    dialog->browser = tb_file_browser(
        body, TB_TEMPORARY(tb_file_browser_desc, .directory = chosen.directory,
                           .patterns = dialog->filter_count > 0 ? dialog->patterns[0] : NULL,
                           .height = TB_GUI_DIALOG_ROWS,
                           .directories_only = chosen.mode == TB_FILE_DIALOG_FOLDER,
                           .folder_image = chosen.folder_image, .file_image = chosen.file_image,
                           .command = tb_gui_file_dialog_on_select,
                           .activate_command = tb_gui_file_dialog_on_activate,
                           .directory_command = tb_gui_file_dialog_on_directory, .user = dialog));
    tb_widget_set_name(dialog->browser, "browser");
    (void)tb_grid(dialog->browser,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NSEW));
    const tb_text shown = tb_file_browser_directory(dialog->browser);
    char *const start = (char *)tb_blocks_alloc(&gui->blocks, shown.length + 1);
    memcpy(start, shown.bytes, shown.length);
    start[shown.length] = '\0';
    tb_gui_file_dialog_make_places(dialog, body, start);
    tb_blocks_free(&gui->blocks, start);

    const tb_widget buttons = tb_frame(box, NULL);
    (void)tb_grid(buttons, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_EW));
    (void)tb_gui_file_dialog_make_buttons(dialog, buttons, chosen.mode);
    (void)tb_bind(widget, TB_GUI_EVENT_BACK, tb_gui_file_dialog_on_back, dialog);
    (void)tb_bind(widget, TB_GUI_EVENT_KEY, tb_gui_file_dialog_on_key, dialog);
    (void)tb_widget_show_modal(widget);
    /* The name has the focus where one is typed; the list where one is
     * picked. */
    tb_gui_layout(gui);
    if (chosen.mode == TB_FILE_DIALOG_SAVE)
    {
        (void)tb_widget_focus(dialog->name);
        (void)tb_widget_select(dialog->name, tb_widget_text(dialog->name).length, 0);
    }
    else
    {
        (void)tb_widget_focus(tb_file_browser_list(dialog->browser));
    }
    return widget;
}

tb_widget tb_file_dialog_browser(tb_widget widget)
{
    const tb_gui_chooser *const dialog = tb_gui_file_dialog_of(widget);

    return dialog != NULL ? dialog->browser : TB_WIDGET_NONE;
}

tb_widget tb_file_dialog_name_field(tb_widget widget)
{
    const tb_gui_chooser *const dialog = tb_gui_file_dialog_of(widget);

    return dialog != NULL ? dialog->name : TB_WIDGET_NONE;
}

bool tb_file_dialog_accept(tb_widget widget)
{
    tb_gui_chooser *const dialog = tb_gui_file_dialog_of(widget);

    if (dialog == NULL)
    {
        return false;
    }
    tb_gui_file_dialog_accept(dialog);
    return true;
}

bool tb_file_dialog_cancel(tb_widget widget)
{
    tb_gui_chooser *const dialog = tb_gui_file_dialog_of(widget);

    if (dialog == NULL)
    {
        return false;
    }
    tb_gui_file_dialog_answer(dialog, NULL);
    return true;
}
