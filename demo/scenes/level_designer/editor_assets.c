/* The editor's asset browser: a tree of folders, a grid of the assets in
 * the folder chosen, a search field and a filter by type, a preview of the
 * asset chosen, and a menu. The grid is the GUI's icon grid over the
 * catalog: an asset is a cell drawn when it is in view, and its thumbnail
 * is drawn the first time it is seen, a few an update, so that a folder of
 * a thousand opens at once and fills in. */
#include "level_editor_internal.h"

#include <string.h>

/* Units a cell of the grid is across and down, and the preview's picture. */
#define ASSETS_CELL_WIDTH 84.0f
#define ASSETS_CELL_HEIGHT 88.0f
#define ASSETS_PREVIEW 96.0f
#define ASSETS_FOLDERS_WIDTH 150.0f
#define ASSETS_PREVIEW_WIDTH 170.0f

static const char *const assets_types[] = {"All", "Actors", "Materials"};

/* ---------------------------------------------------------------------------
 * The grid's source: the assets the filter shows.
 * ------------------------------------------------------------------------- */

static size_t assets_count(void *user)
{
    const level_editor *const editor = (const level_editor *)user;

    return editor->assets.shown_count;
}

static tb_text assets_label(void *user, size_t index, char *buffer, size_t capacity)
{
    const level_editor *const editor = (const level_editor *)user;

    (void)buffer;
    (void)capacity;
    if (index >= editor->assets.shown_count)
    {
        return tb_text_make("", 0);
    }
    return tb_text_from_cstr(editor->assets.assets[editor->assets.shown[index]].name);
}

/* An item's picture: its thumbnail when it has been drawn. One asked for
 * and not yet drawn waits its turn, and is shown without a picture until
 * then. */
static const tb_image *assets_image(void *user, size_t index)
{
    level_editor *const editor = (level_editor *)user;

    if (index >= editor->assets.shown_count)
    {
        return NULL;
    }
    const size_t asset = editor->assets.shown[index];
    level_assets_want(&editor->assets, asset);
    return editor->thumbnails[asset];
}

/* What an item dragged out of the grid carries: an actor's kind, or a
 * material's place in the catalog. */
static bool assets_drag(void *user, size_t index, tb_gui_drag_desc *desc)
{
    level_editor *const editor = (level_editor *)user;

    if (index >= editor->assets.shown_count)
    {
        return false;
    }
    const level_asset *const asset = &editor->assets.assets[editor->assets.shown[index]];
    if (asset->type == LEVEL_ASSET_ACTOR)
    {
        editor->kind_dragged = asset->kind;
        *desc = TB_LITERAL(tb_gui_drag_desc){.type = "actor",
                                             .data = &editor->kind_dragged,
                                             .size = sizeof(editor->kind_dragged),
                                             .text = asset->name};
        return true;
    }
    editor->asset_dragged = editor->assets.shown[index];
    *desc = TB_LITERAL(tb_gui_drag_desc){.type = "material",
                                         .data = &editor->asset_dragged,
                                         .size = sizeof(editor->asset_dragged),
                                         .text = asset->name};
    return true;
}

/* ---------------------------------------------------------------------------
 * What is done with an asset.
 * ------------------------------------------------------------------------- */

/* The asset chosen in the grid; SIZE_MAX for none. */
static size_t assets_chosen(const level_editor *editor)
{
    size_t index = 0;

    if (tb_iconview_selection(editor->widgets.asset_grid, &index, 1) == 0 ||
        index >= editor->assets.shown_count)
    {
        return SIZE_MAX;
    }
    return editor->assets.shown[index];
}

void editor_paint_selection(level_editor *editor, size_t asset)
{
    level_world *const world = &editor->world;
    size_t painted = 0;

    if (asset >= editor->assets.count || world->playing)
    {
        return;
    }
    const level_asset *const material = &editor->assets.assets[asset];
    tb_history_begin(editor->edit.history, "Paint");
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        level_actor *const actor = level_find_actor(world, editor->selected[index]);
        if (actor == NULL)
        {
            continue;
        }
        const level_actor before = *actor;
        actor->color = material->color;
        painted += level_edit_changed(&editor->edit, "Paint", &before) ? 1u : 0u;
    }
    tb_history_end(editor->edit.history);
    if (painted > 0)
    {
        (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Painted %u with %s.",
                            (unsigned)painted, material->name);
        level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    }
}

/* Use an asset: an actor is added where the camera looks, and a material
 * colors what is chosen. */
static void assets_use(level_editor *editor, size_t asset)
{
    if (asset >= editor->assets.count)
    {
        return;
    }
    const level_asset *const found = &editor->assets.assets[asset];
    if (found->type == LEVEL_ASSET_ACTOR)
    {
        editor_add(editor, found->kind, editor->target.x, editor->target.z);
    }
    else if (editor->selected_count == 0)
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "Choose an actor to give the material to.");
    }
    else
    {
        editor_paint_selection(editor, asset);
    }
}

static void assets_on_activate(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const size_t index = tb_iconview_active(editor->widgets.asset_grid);

    (void)event;
    if (index < editor->assets.shown_count)
    {
        assets_use(editor, editor->assets.shown[index]);
    }
}

static void assets_on_use(const tb_gui_event *event, void *user)
{
    (void)event;
    assets_use((level_editor *)user, assets_chosen((const level_editor *)user));
}

static void assets_on_copy_name(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const size_t asset = assets_chosen(editor);

    (void)event;
    if (asset != SIZE_MAX)
    {
        tb_gui_set_clipboard(editor->gui, tb_text_from_cstr(editor->assets.assets[asset].name));
    }
}

/* A press of the right button chooses the item under it and opens the
 * menu there. */
static void assets_on_press(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const tb_widget grid = editor->widgets.asset_grid;

    if (event->button != TB_MOUSE_BUTTON_RIGHT)
    {
        return;
    }
    const size_t index = tb_iconview_item_at(grid, event->position);
    if (index < editor->assets.shown_count)
    {
        tb_iconview_clear_selection(grid);
        (void)tb_iconview_select(grid, index, true);
        (void)tb_menu_popup(editor->widgets.asset_menu, event->position);
    }
    tb_gui_accept_event(event);
}

/* ---------------------------------------------------------------------------
 * The folders, the search and the filter.
 * ------------------------------------------------------------------------- */

/* Show what the folder, the type and the search choose. */
static void assets_filter(level_editor *editor)
{
    const tb_text type = tb_var_get_text(editor->asset_type);
    level_asset_type shown = LEVEL_ASSET_TYPE_COUNT;

    if (tb_text_equal(type, tb_text_from_cstr(assets_types[1])))
    {
        shown = LEVEL_ASSET_ACTOR;
    }
    else if (tb_text_equal(type, tb_text_from_cstr(assets_types[2])))
    {
        shown = LEVEL_ASSET_MATERIAL;
    }
    level_assets_filter(&editor->assets, editor->folder, shown,
                        tb_var_get_text(editor->asset_search));
}

static void assets_on_filter(tb_var var, void *user)
{
    (void)var;
    assets_filter((level_editor *)user);
}

static void assets_on_folder(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    tb_tree_item item = TB_TREE_ROOT;

    (void)event;
    if (tb_treeview_selection(editor->widgets.asset_folders, &item, 1) == 0)
    {
        return;
    }
    /* The first item is every folder; the others are the folders in order. */
    for (size_t index = 0; index <= LEVEL_FOLDER_COUNT; index++)
    {
        if (editor->folder_items[index] == item)
        {
            editor->folder = index == 0 ? LEVEL_FOLDER_ANY : index - 1u;
            assets_filter(editor);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Each update.
 * ------------------------------------------------------------------------- */

/* Draw the thumbnails that have waited longest, as many as an update may:
 * each becomes a picture of the renderer's, where there is one. */
static void assets_load(level_editor *editor)
{
    const size_t most =
        editor->desc.thumbnails_per_update > 0 ? editor->desc.thumbnails_per_update : 2u;

    for (size_t drawn = 0; drawn < most; drawn++)
    {
        const size_t asset = level_assets_load_next(&editor->assets, editor->pixels);
        if (asset == SIZE_MAX)
        {
            return;
        }
        if (editor->desc.renderer != NULL)
        {
            editor->thumbnails[asset] =
                tb_image_create(editor->desc.renderer,
                                TB_TEMPORARY(tb_image_desc, .width = LEVEL_THUMBNAIL_SIDE,
                                             .height = LEVEL_THUMBNAIL_SIDE,
                                             .name = editor->assets.assets[asset].name),
                                editor->pixels, LEVEL_THUMBNAIL_BYTES);
        }
    }
}

/* The preview: the asset chosen, larger, with what it is. */
static void assets_preview(level_editor *editor)
{
    const size_t asset = assets_chosen(editor);
    char detail[EDITOR_TEXT] = {0};
    char color[TB_COLOR_TEXT_SIZE] = {0};

    if (asset == SIZE_MAX)
    {
        editor_show(&editor->asset_name, "No asset chosen");
        editor_show(&editor->asset_detail, "Choose one to see it here.");
        if (editor->asset_previewed != SIZE_MAX)
        {
            (void)tb_image_widget_set_image(editor->asset_image, NULL);
            editor->asset_previewed = SIZE_MAX;
        }
        return;
    }
    const level_asset *const found = &editor->assets.assets[asset];
    level_assets_want(&editor->assets, asset);
    if (found->type == LEVEL_ASSET_MATERIAL)
    {
        tb_color_format(found->color, false, color);
        (void)tb_fmt_buffer(detail, sizeof(detail), "Material  %s\n%s", color,
                            level_folder_name(found->folder));
    }
    else
    {
        (void)tb_fmt_buffer(detail, sizeof(detail), "Actor\n%s", level_folder_name(found->folder));
    }
    editor_show(&editor->asset_name, found->name);
    editor_show(&editor->asset_detail, detail);
    if (tb_image_widget_image(editor->asset_image) != editor->thumbnails[asset])
    {
        (void)tb_image_widget_set_image(editor->asset_image, editor->thumbnails[asset]);
    }
    editor->asset_previewed = asset;
}

void editor_assets_tick(level_editor *editor)
{
    assets_load(editor);
    if (editor->assets_shown != editor->assets.revision)
    {
        /* Another set of items: none of the last is chosen in it. */
        editor->assets_shown = editor->assets.revision;
        tb_iconview_clear_selection(editor->widgets.asset_grid);
        (void)tb_iconview_refresh(editor->widgets.asset_grid);
    }
    assets_preview(editor);
}

void editor_assets_free(level_editor *editor)
{
    for (size_t index = 0; editor->thumbnails != NULL && index < editor->assets.count; index++)
    {
        if (editor->thumbnails[index] != NULL)
        {
            tb_image_destroy(editor->desc.renderer, editor->thumbnails[index]);
        }
    }
    tb_free(editor->thumbnails);
    tb_free(editor->pixels);
}

/* ---------------------------------------------------------------------------
 * Building the panel.
 * ------------------------------------------------------------------------- */

static tb_widget assets_build_folders(level_editor *editor, tb_widget parent)
{
    const tb_widget tree =
        tb_treeview(parent, TB_TEMPORARY(tb_treeview_desc, .height = 4, .no_headings = true,
                                         .tree_width = ASSETS_FOLDERS_WIDTH,
                                         .command = assets_on_folder, .user = editor));

    editor->widgets.asset_folders = tree;
    editor->folder_items[0] =
        tb_treeview_insert(tree, TB_TREE_ROOT, SIZE_MAX,
                           TB_TEMPORARY(tb_tree_item_desc, .text = "All Assets", .open = true));
    for (size_t folder = 0; folder < LEVEL_FOLDER_COUNT; folder++)
    {
        const size_t parent_folder = level_folder_parent(folder);
        const tb_tree_item inside =
            editor->folder_items[parent_folder == LEVEL_FOLDER_ANY ? 0 : parent_folder + 1u];
        editor->folder_items[folder + 1u] = tb_treeview_insert(
            tree, inside, SIZE_MAX,
            TB_TEMPORARY(tb_tree_item_desc, .text = level_folder_name(folder), .open = true));
    }
    (void)tb_treeview_select(tree, editor->folder_items[0], true);
    return tree;
}

static tb_widget assets_build_preview(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD));
    const tb_widget image =
        tb_image_widget(page, TB_TEMPORARY(tb_image_widget_desc, .fit = TB_IMAGE_FIT_CONTAIN,
                                           .width = ASSETS_PREVIEW, .height = ASSETS_PREVIEW));
    const tb_widget name = tb_label(page, TB_TEMPORARY(tb_label_desc, .text = ""));
    const tb_widget detail =
        tb_label(page, TB_TEMPORARY(tb_label_desc, .text = "",
                                    .wrap_length = ASSETS_PREVIEW_WIDTH - 2.0f * EDITOR_PAD));
    const tb_widget use = tb_button(page, TB_TEMPORARY(tb_button_desc, .text = "Use",
                                                       .command = assets_on_use, .user = editor));

    editor->widgets.asset_preview = page;
    editor->asset_image = image;
    editor->asset_name.widget = name;
    editor->asset_detail.widget = detail;
    tb_widget_set_style(detail, "Secondary.Label");
    (void)tb_tooltip(
        use, TB_TEMPORARY(tb_tooltip_desc, .text = "Add the actor where the camera looks, or "
                                                   "give the material to what is chosen"));
    (void)tb_grid(image, TB_TEMPORARY(tb_grid_options, .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(name, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W));
    (void)tb_grid(detail, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W,
                                       .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(use, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_EW));
    (void)tb_grid_column_configure(
        page, 0,
        TB_TEMPORARY(tb_grid_track, .weight = 1.0f,
                     .minsize = ASSETS_PREVIEW_WIDTH - 2.0f * EDITOR_PAD));
    return page;
}

tb_widget editor_build_assets(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget folders = assets_build_folders(editor, page);
    const tb_widget middle = tb_frame(page, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget search =
        tb_entry(middle, TB_TEMPORARY(tb_entry_desc, .variable = editor->asset_search,
                                      .placeholder = "Search assets", .width = 12));
    const tb_widget type =
        tb_combobox(middle, TB_TEMPORARY(tb_combobox_desc, .values = assets_types,
                                         .value_count = EDITOR_COUNT_OF(assets_types),
                                         .variable = editor->asset_type, .width = 9));
    const tb_widget grid = tb_iconview(
        middle, TB_TEMPORARY(tb_iconview_desc,
                             .source = {.user = editor,
                                        .count = assets_count,
                                        .label = assets_label,
                                        .image = assets_image,
                                        .drag = assets_drag},
                             .cell_width = ASSETS_CELL_WIDTH, .cell_height = ASSETS_CELL_HEIGHT,
                             .width = 2.0f * ASSETS_CELL_WIDTH, .height = ASSETS_CELL_HEIGHT,
                             .activate_command = assets_on_activate, .user = editor));
    const tb_widget preview = assets_build_preview(editor, page);
    const tb_widget menu = tb_menu(grid);

    editor->widgets.asset_grid = grid;
    editor->widgets.asset_search = search;
    editor->widgets.asset_menu = menu;
    editor->thumbnails = (tb_image **)tb_calloc(editor->assets.count, sizeof(*editor->thumbnails));
    editor->pixels = (uint8_t *)tb_calloc(1, LEVEL_THUMBNAIL_BYTES);
    (void)tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .label = "&Use",
                                         .command = assets_on_use, .user = editor));
    (void)tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .label = "&Copy Name",
                                         .command = assets_on_copy_name, .user = editor));
    (void)tb_grid(folders, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NS));
    (void)tb_grid(middle, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid(preview, TB_TEMPORARY(tb_grid_options, .column = 2, .sticky = TB_STICKY_NS));
    (void)tb_grid_column_configure(page, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(search,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW,
                               .padx = {EDITOR_GAP, EDITOR_GAP}, .pady = {EDITOR_GAP, EDITOR_GAP}));
    (void)tb_grid(type, TB_TEMPORARY(tb_grid_options, .column = 1, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(
        grid, TB_TEMPORARY(tb_grid_options, .row = 1, .column_span = 2, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(middle, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(middle, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_bind(grid, TB_GUI_EVENT_PRESS, assets_on_press, editor);
    (void)tb_var_trace(editor->asset_search, assets_on_filter, editor);
    (void)tb_var_trace(editor->asset_type, assets_on_filter, editor);
    return page;
}
