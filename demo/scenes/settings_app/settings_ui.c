/* A settings application's window: see settings_ui.h. No field's row is
 * written here: the inspector makes each page from the preferences' table,
 * so a preference added to the table is in the window and in the file. */
#include "settings_ui.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

/* ---------------------------------------------------------------------------
 * What the window says, and what answers.
 * ------------------------------------------------------------------------- */

static void settings_say(settings_app *app, const char *message)
{
    (void)tb_widget_set_text(app->message, message);
}

bool settings_app_dirty(const settings_app *app)
{
    return !prefs_equal(&app->applied, &app->edited);
}

/* Apply and Cancel answer only while something differs; Defaults only
 * while the window does not show them already. */
static void settings_sync(settings_app *app)
{
    const bool dirty = settings_app_dirty(app);
    prefs defaults = {0};

    prefs_defaults(&defaults);
    tb_widget_set_enabled(app->apply, dirty);
    tb_widget_set_enabled(app->cancel, dirty);
    tb_widget_set_enabled(app->defaults, !prefs_equal(&app->edited, &defaults));
}

/* Put the applied look in force in the window itself. */
static void settings_use(settings_app *app)
{
    const tb_gui_appearance appearance =
        app->applied.dark ? TB_GUI_APPEARANCE_DARK : TB_GUI_APPEARANCE_LIGHT;
    const int32_t look =
        app->applied.look >= 0 && app->applied.look < PREFS_LOOK_COUNT ? app->applied.look : 0;

    if (!tb_gui_set_look(app->gui, prefs_look_names[look], appearance))
    {
        (void)tb_gui_set_look(app->gui, TB_GUI_DEFAULT_LOOK, appearance);
    }
}

/* ---------------------------------------------------------------------------
 * The page, as the inspector's source: an edit is checked, then written.
 * ------------------------------------------------------------------------- */

static bool settings_field_get(void *object, const tb_inspector_field *field,
                               tb_inspector_value *value)
{
    settings_app *const app = object;
    const tb_inspector_source source = tb_inspector_struct_source(field, 1, &app->edited);

    return source.get(source.object, field, value);
}

static bool settings_field_set(void *object, const tb_inspector_field *field,
                               const tb_inspector_value *value)
{
    settings_app *const app = object;
    const tb_inspector_source source = tb_inspector_struct_source(field, 1, &app->edited);
    const char *reason = "";

    if (!prefs_check(field, value, &reason))
    {
        settings_say(app, reason);
        return false;
    }
    if (!source.set(source.object, field, value))
    {
        return false;
    }
    settings_say(app, "");
    return true;
}

void settings_app_show_page(settings_app *app, prefs_category page)
{
    size_t count = 0;
    const tb_inspector_field *const fields = prefs_fields(page, &count);

    app->page = page;
    app->page_source = (tb_inspector_source){.fields = fields,
                                             .count = count,
                                             .get = settings_field_get,
                                             .set = settings_field_set,
                                             .object = app};
    (void)tb_inspector_show(app->inspector, &app->page_source);
    if (!tb_listbox_selected(app->pages, (size_t)page))
    {
        tb_listbox_clear_selection(app->pages);
        (void)tb_listbox_select(app->pages, (size_t)page, true);
        (void)tb_listbox_activate(app->pages, (size_t)page);
    }
}

/* ---------------------------------------------------------------------------
 * The file.
 * ------------------------------------------------------------------------- */

static bool settings_save(const settings_app *app)
{
    tb_stream file = {0};

    if (app->path[0] == '\0')
    {
        return true;
    }
    if (tb_stream_open_file((tb_path_view){app->path, tb_str_length(app->path)},
                            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL,
                            &file) != TB_FS_OK)
    {
        return false;
    }
    const bool written = prefs_write(&app->applied, &file);
    return tb_stream_close(&file) == TB_STREAM_OK && written;
}

/* Read the file at first: one that is not there is no fault; one at fault
 * is said, and the defaults stand. */
static void settings_load(settings_app *app)
{
    tb_stream file = {0};
    uint64_t size = 0;
    size_t line = 0;
    const char *reason = "";
    char text[160] = {0};

    if (app->path[0] == '\0' ||
        tb_stream_open_file((tb_path_view){app->path, tb_str_length(app->path)}, TB_FILE_READ, NULL,
                            &file) != TB_FS_OK)
    {
        return;
    }
    if (tb_stream_size(&file, &size) == TB_STREAM_OK && size < 65536)
    {
        char *const bytes = tb_malloc((size_t)size + 1);

        if (tb_stream_read_exact(&file, bytes, (size_t)size) == TB_STREAM_OK &&
            !prefs_read(&app->applied, tb_text_make(bytes, (size_t)size), &line, &reason))
        {
            (void)tb_fmt_buffer(text, sizeof(text), "The preferences file, line %zu: %s", line,
                                reason);
            settings_say(app, text);
        }
        tb_free(bytes);
    }
    (void)tb_stream_close(&file);
}

/* ---------------------------------------------------------------------------
 * What its buttons do.
 * ------------------------------------------------------------------------- */

bool settings_app_apply(settings_app *app)
{
    app->applied = app->edited;
    settings_use(app);
    const bool saved = settings_save(app);
    settings_say(app, saved ? "Applied." : "Applied, but the file could not be written.");
    settings_sync(app);
    return saved;
}

void settings_app_cancel(settings_app *app)
{
    app->edited = app->applied;
    tb_inspector_refresh(app->inspector);
    settings_say(app, "Nothing was changed.");
    settings_sync(app);
}

void settings_app_defaults(settings_app *app)
{
    prefs_defaults(&app->edited);
    tb_inspector_refresh(app->inspector);
    settings_say(app, "These are the defaults. Apply puts them in force.");
    settings_sync(app);
}

/* ---------------------------------------------------------------------------
 * Its widgets' commands.
 * ------------------------------------------------------------------------- */

static void settings_on_page(const tb_gui_event *event, void *user)
{
    settings_app *const app = user;
    const size_t page = tb_listbox_active(app->pages);

    (void)event;
    if (page < PREFS_CATEGORY_COUNT && (prefs_category)page != app->page)
    {
        settings_app_show_page(app, (prefs_category)page);
    }
}

/* A field was edited. */
static void settings_on_edit(const tb_gui_event *event, void *user)
{
    (void)event;
    settings_sync(user);
}

static void settings_on_apply(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)settings_app_apply(user);
}

static void settings_on_cancel(const tb_gui_event *event, void *user)
{
    (void)event;
    settings_app_cancel(user);
}

static void settings_on_defaults(const tb_gui_event *event, void *user)
{
    (void)event;
    settings_app_defaults(user);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

static tb_widget settings_button(tb_widget row, const char *text, int32_t column,
                                 tb_gui_callback *command, settings_app *app)
{
    const tb_widget button =
        tb_button(row, &(tb_button_desc){.text = text, .command = command, .user = app});

    (void)tb_grid(button, &(tb_grid_options){.column = column, .padx = {8.0f, 0.0f}});
    return button;
}

void settings_app_open(settings_app *app, tb_gui *gui, const char *path)
{
    const tb_widget root = tb_gui_root(gui);
    /* Both are filled with the look's background, so that the window is
     * light when its look is. */
    const tb_widget body = tb_frame(root, &(tb_frame_desc){.padding = 16.0f, .background = true});
    const tb_widget buttons =
        tb_frame(root, &(tb_frame_desc){.padding = 12.0f, .background = true});

    app->gui = gui;
    (void)tb_fmt_buffer(app->path, sizeof(app->path), "%s", path != NULL ? path : "");
    prefs_defaults(&app->applied);

    (void)tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(body, &(tb_grid_options){.row = 0, .sticky = TB_STICKY_NSEW});
    (void)tb_grid(tb_separator(root, NULL), &(tb_grid_options){.row = 1, .sticky = TB_STICKY_EW});
    (void)tb_grid(buttons, &(tb_grid_options){.row = 2, .sticky = TB_STICKY_EW});

    /* The pages at the left, the page chosen beside them. */
    app->pages = tb_listbox(
        body, &(tb_listbox_desc){.width = 180.0f, .command = settings_on_page, .user = app});
    for (int32_t page = 0; page < PREFS_CATEGORY_COUNT; page++)
    {
        (void)tb_listbox_insert(app->pages, (size_t)page,
                                prefs_category_name((prefs_category)page));
    }
    (void)tb_grid(app->pages,
                  &(tb_grid_options){.column = 0, .sticky = TB_STICKY_NS, .padx = {0.0f, 20.0f}});
    (void)tb_widget_set_accessible_name(app->pages, "Pages");
    app->inspector = tb_inspector(
        body,
        &(tb_inspector_desc){.label_width = 190.0f, .command = settings_on_edit, .user = app});
    (void)tb_grid(app->inspector, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_NSEW});
    (void)tb_grid_column_configure(body, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(body, 0, &(tb_grid_track){.weight = 1.0f});

    /* What was said at the left, the buttons at the right. */
    app->message = tb_label(buttons, &(tb_label_desc){.text = ""});
    (void)tb_grid(app->message, &(tb_grid_options){.column = 0, .sticky = TB_STICKY_W});
    (void)tb_grid_column_configure(buttons, 0, &(tb_grid_track){.weight = 1.0f});
    app->defaults = settings_button(buttons, "Defaults", 1, settings_on_defaults, app);
    app->cancel = settings_button(buttons, "Cancel", 2, settings_on_cancel, app);
    app->apply = settings_button(buttons, "Apply", 3, settings_on_apply, app);

    settings_load(app);
    app->edited = app->applied;
    settings_use(app);
    /* No page is shown yet, whatever the zeroed structure says. */
    app->page = PREFS_CATEGORY_COUNT;
    settings_app_show_page(app, PREFS_GENERAL);
    settings_sync(app);
}

void settings_app_close(settings_app *app)
{
    (void)tb_inspector_show(app->inspector, NULL);
}
