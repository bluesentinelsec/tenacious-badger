/* The allocator a GUI is made with (tb_gui_options::allocator): everything
 * the GUI allocates for itself comes from it and goes back to it, each block
 * released with the size it was given, and the heap gives only what the
 * header says is not from it. */
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"

#include "badger/test.h"
#include "counting_allocator.h"
#include "gui_fixture.h"

#include <stddef.h>
#include <string.h>

/* The heap blocks a GUI takes whatever its allocator, while it reads no
 * file: the arena of a frame's text, one chunk while a frame fits in it. */
#define GUI_HEAP_BLOCKS 1u

/* A fixture whose GUI is made again with an allocator, over the fixture's
 * font and theme, and given its frame as the fixture gives it. */
static void open_with_allocator(gui_fixture *fixture, const tb_allocator *allocator)
{
    gui_fixture_open(fixture, 1.0f);
    const tb_ui_theme theme = *tb_gui_theme(fixture->gui);
    tb_gui_destroy(fixture->gui);
    fixture->gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme, .allocator = allocator));
    gui_resize(fixture, (uint32_t)GUI_WIDTH, (uint32_t)GUI_HEIGHT, 1.0f);
    gui_update(fixture);
}

static void ignore(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)user;
}

static void ignore_var(tb_var var, void *user)
{
    (void)var;
    (void)user;
}

static void ignore_timer(tb_gui *gui, double seconds, void *user)
{
    (void)gui;
    (void)seconds;
    (void)user;
}

/* Another value of a property's type than the one it holds; false for a
 * type that has none to give. */
static bool changed_value(tb_gui *gui, const tb_gui_property *property, const tb_gui_value *now,
                          tb_gui_value *changed)
{
    *changed = *now;
    switch (property->type)
    {
    case TB_GUI_TYPE_BOOL:
        changed->boolean = !now->boolean;
        return true;
    case TB_GUI_TYPE_INT:
        changed->integer = now->integer + 1;
        return true;
    case TB_GUI_TYPE_FLOAT:
        changed->number = now->number + 2.5f;
        return true;
    case TB_GUI_TYPE_VEC2:
        changed->vec2 = TB_LITERAL(tb_vec2){now->vec2.x + 1.5f, now->vec2.y + 3.0f};
        return true;
    case TB_GUI_TYPE_COLOR:
        changed->color = TB_LITERAL(tb_vec4){0.25f, 0.5f, 0.75f, 1.0f};
        return true;
    case TB_GUI_TYPE_TEXT:
        changed->text = TB_TEXT("One\nTwo\nThree");
        return true;
    case TB_GUI_TYPE_FONT:
        changed->font =
            TB_LITERAL(tb_font_spec){.role = TB_FONT_ROLE_BODY, .weight = 600, .size = 17.0f};
        return true;
    case TB_GUI_TYPE_COMMAND:
        return tb_gui_find_command(gui, "command", &changed->command);
    case TB_GUI_TYPE_VARIABLE:
        changed->variable = tb_gui_find_var(gui, "var_text");
        return true;
    case TB_GUI_TYPE_ENUM:
        changed->integer = property->name_count > 0
                               ? (int32_t)(((size_t)now->integer + 1) % property->name_count)
                               : now->integer + 1;
        return true;
    case TB_GUI_TYPE_FLAGS:
        changed->flags = now->flags ^ 1u;
        return true;
    case TB_GUI_TYPE_COUNT:
        break;
    }
    return false;
}

/* Every kind the GUI registers, each with every property it takes set, a
 * style override, a name and a neighbour of navigation, in a grid of
 * configured tracks. */
static void make_every_kind(gui_fixture *fixture, tb_widget parent)
{
    tb_gui *const gui = fixture->gui;
    const tb_gui_value below = tb_gui_text(TB_TEXT("menu/play"));

    for (size_t kind_index = 0; kind_index < tb_gui_class_count(gui); kind_index++)
    {
        const tb_widget_class *const kind = tb_gui_class_at(gui, kind_index);
        const tb_widget made = tb_widget_create(parent, kind);

        TB_TEST_CONTEXT("kind %s", kind->name);
        TB_TEST_REQUIRE(tb_grid(made, TB_TEMPORARY(tb_grid_options, .row = (int32_t)kind_index)));
        tb_widget_set_name(made, kind->name);
        tb_widget_set_style(made, "changed");
        TB_TEST_REQUIRE(tb_widget_set_accessible_name(made, "A widget of the test"));
        TB_TEST_REQUIRE(tb_widget_set(made, "focus_down", &below));
        TB_TEST_REQUIRE(tb_widget_set_focus_neighbor(made, TB_GUI_NAV_NEXT, parent));
        TB_TEST_REQUIRE(
            tb_widget_override_style(made, "text_color", TB_WIDGET_HOVERED,
                                     TB_TEMPORARY(tb_style_value, .type = TB_STYLE_COLOR,
                                                  .color = {1.0f, 0.0f, 0.0f, 1.0f})));
        TB_TEST_REQUIRE(tb_bind(made, TB_GUI_EVENT_COMMAND, ignore, NULL));
        for (size_t index = 0; index < kind->property_count; index++)
        {
            const tb_gui_property *const property = &kind->properties[index];
            tb_gui_value now = TB_ZERO;
            tb_gui_value changed = TB_ZERO;

            if ((property->flags & TB_GUI_PROPERTY_READ_ONLY) != 0 ||
                !tb_widget_get(made, property->name, &now))
            {
                continue;
            }
            if (changed_value(gui, property, &now, &changed))
            {
                (void)tb_widget_set(made, property->name, &changed);
            }
        }
        /* What its text properties hold is read back: a kind that joins its
         * items keeps the joined text. */
        for (size_t index = 0; index < kind->property_count; index++)
        {
            tb_gui_value read = TB_ZERO;
            (void)tb_widget_get(made, kind->properties[index].name, &read);
        }
    }
    tb_test_context_clear();
    TB_TEST_REQUIRE(tb_grid_column_configure(
        parent, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .uniform = "all")));
    TB_TEST_REQUIRE(tb_grid_row_configure(
        parent, 0, TB_TEMPORARY(tb_grid_track, .minsize = 4.0f, .uniform = "all")));
}

/* The kinds that hold content of their own, filled as an application fills
 * them: items, tabs, columns, panes, panels, steps of undo. */
static void make_content(gui_fixture *fixture, tb_widget parent)
{
    static const char *const values[] = {"Low", "Medium", "High"};
    static const char *const cells[] = {"a value"};
    const unsigned char payload[] = {1, 2, 3, 4};
    tb_gui *const gui = fixture->gui;

    const tb_widget listbox = tb_listbox(parent, NULL);
    for (int index = 0; index < 40; index++)
    {
        TB_TEST_EXPECT_UINT(tb_listbox_insert(listbox, SIZE_MAX, "An item"), ==, (size_t)index);
    }

    const tb_widget combobox =
        tb_combobox(parent, TB_TEMPORARY(tb_combobox_desc, .values = values, .value_count = 3));
    TB_TEST_EXPECT(tb_widget_alive(combobox));

    const tb_widget menubar = tb_menubar(parent);
    const tb_widget menu = tb_menu(parent);
    for (int index = 0; index < 12; index++)
    {
        (void)tb_menu_add(
            menu, TB_TEMPORARY(tb_menu_item_desc, .label = "&Open", .accelerator = "Ctrl+O"));
    }
    (void)tb_menubar_add(menubar, "&File", menu);

    const tb_widget tree = tb_treeview(parent, NULL);
    (void)tb_treeview_add_column(tree, TB_TEMPORARY(tb_treeview_column_desc, .heading = "Value"));
    tb_tree_item branch = TB_TREE_ROOT;
    for (int index = 0; index < 24; index++)
    {
        const tb_tree_item item =
            tb_treeview_insert(tree, branch, SIZE_MAX,
                               TB_TEMPORARY(tb_tree_item_desc, .text = "A node", .values = cells,
                                            .value_count = 1, .open = true));
        TB_TEST_EXPECT(tb_treeview_set_value(tree, item, 1, "another value"));
        branch = index % 4 == 0 ? item : branch;
    }

    const tb_widget table = tb_table_view(parent, NULL);
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Name"));
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Size"));

    const tb_widget notebook = tb_notebook(parent, NULL);
    for (int index = 0; index < 6; index++)
    {
        (void)tb_notebook_add(notebook, tb_frame(notebook, NULL), "A tab");
    }

    const tb_widget paned = tb_panedwindow(parent, NULL);
    for (int index = 0; index < 5; index++)
    {
        (void)tb_panedwindow_add(paned, tb_frame(paned, NULL), NULL);
    }

    const tb_widget dock = tb_dock(parent, NULL);
    TB_TEST_EXPECT(tb_dock_add(dock, tb_frame(dock, NULL),
                               TB_TEMPORARY(tb_dock_panel_desc, .id = "scene", .title = "Scene")));
    TB_TEST_EXPECT(
        tb_dock_add(dock, tb_frame(dock, NULL),
                    TB_TEMPORARY(tb_dock_panel_desc, .id = "inspector", .title = "Inspector",
                                 .beside = "scene", .side = TB_DOCK_RIGHT)));
    TB_TEST_EXPECT(tb_dock_add(dock, tb_frame(dock, NULL),
                               TB_TEMPORARY(tb_dock_panel_desc, .id = "console", .title = "Console",
                                            .floating = {40.0f, 40.0f, 200.0f, 120.0f})));
    TB_TEST_EXPECT(tb_dock_set_title(dock, "console", "Output"));
    TB_TEST_EXPECT(tb_dock_set_default(dock));

    const tb_widget entry = tb_entry(parent, NULL);
    TB_TEST_EXPECT(tb_widget_set_text(entry, "some text"));
    const tb_widget box = tb_text_box(parent, NULL);
    TB_TEST_EXPECT(tb_widget_set_text(box, "a line\nanother line\na third line"));
    (void)tb_tooltip(entry, TB_TEMPORARY(tb_tooltip_desc, .text = "What to type"));

    const tb_widget inspector = tb_inspector(parent, NULL);
    TB_TEST_EXPECT(tb_inspector_show_widget(inspector, entry));

    const tb_widget toasts = tb_toasts(parent, NULL);
    TB_TEST_EXPECT(tb_widget_alive(tb_toast(toasts, "Saved")));

    TB_TEST_EXPECT(
        tb_drag_source(listbox, TB_TEMPORARY(tb_gui_drag_desc, .type = "item", .data = payload,
                                             .size = sizeof(payload), .text = "An item")));
    (void)tb_gui_message_box(gui, "A question", "Is it so?", TB_MESSAGE_OK, NULL, NULL);
}

/* What a GUI keeps beside its widgets: variables and their traces, named
 * commands, timers, animations, a look, and its clipboard. */
static void make_the_rest(gui_fixture *fixture, tb_widget parent)
{
    tb_gui *const gui = fixture->gui;
    const tb_widget label = tb_label(parent, TB_TEMPORARY(tb_label_desc, .text = "Animated"));

    for (int index = 0; index < 40; index++)
    {
        const tb_var var = tb_var_string(gui, "a value kept in a variable");
        TB_TEST_EXPECT(tb_var_trace(var, ignore_var, NULL));
        if (index % 3 == 0)
        {
            tb_var_destroy(var);
        }
    }
    for (int index = 0; index < 20; index++)
    {
        (void)tb_gui_after(gui, 0.5 + index, ignore_timer, NULL);
    }
    const tb_gui_value faint = tb_gui_float(0.25f);
    (void)tb_widget_animate(label, TB_TEMPORARY(tb_animation_desc, .property = "opacity",
                                                .to = faint, .duration = 0.5));
    TB_TEST_EXPECT(tb_gui_set_look(gui, "solarized", TB_GUI_APPEARANCE_LIGHT));
    TB_TEST_EXPECT(tb_gui_set_look(gui, "badger", TB_GUI_APPEARANCE_DARK));
    tb_gui_set_clipboard(gui, TB_TEXT("copied by the test"));
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("copied by the test")));
}

/* Input over the whole frame: the mouse crosses and clicks, keys move the
 * focus and type, the wheel scrolls. Widgets open, close, edit and draw. */
static void use_it(gui_fixture *fixture)
{
    for (int step = 0; step < 12; step++)
    {
        const tb_vec2 at = {40.0f + 60.0f * (float)step, 30.0f + 45.0f * (float)step};
        gui_click(fixture, at);
        gui_type(fixture, "typed");
        gui_key(fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
        gui_key(fixture, TB_KEY_TAB, 0);
        gui_key(fixture, TB_KEY_DOWN, 0);
        gui_key(fixture, TB_KEY_ENTER, 0);
        gui_wheel(fixture, -1.0f);
        gui_key(fixture, TB_KEY_ESCAPE, 0);
        gui_update(fixture);
    }
    for (int frame = 0; frame < 90; frame++)
    {
        gui_update(fixture);
    }
}

/* A GUI of every registered kind, filled, laid out, worked by the mouse and
 * the keys and run for a while, holds everything in its allocator's blocks:
 * destroying it releases every one, none with a wrong size, and the heap
 * gave the frame's arena and nothing else. This is what lets a game give
 * its GUI an arena or a budget of its own. */
TB_TEST(gui_allocator, a_gui_takes_its_memory_from_its_allocator)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_ui_theme theme = *tb_gui_theme(fixture.gui);
    tb_gui_destroy(fixture.gui);
    const size_t heap_before = tb_memory_allocations_made();
    fixture.gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme, .allocator = &allocator));
    gui_resize(&fixture, (uint32_t)GUI_WIDTH, (uint32_t)GUI_HEIGHT, 1.0f);
    gui_update(&fixture);
    tb_gui *const gui = fixture.gui;
    const tb_widget root = tb_gui_root(gui);

    TB_TEST_REQUIRE(tb_gui_register_command(gui, "command", ignore, NULL));
    tb_var_set_name(tb_var_string(gui, "Text"), "var_text");
    const tb_widget kinds = tb_scrollframe(root, NULL);
    TB_TEST_REQUIRE(tb_grid(kinds, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW)));
    make_every_kind(&fixture, kinds);
    const tb_widget content = tb_frame(root, NULL);
    TB_TEST_REQUIRE(
        tb_grid(content, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NSEW)));
    make_content(&fixture, content);
    make_the_rest(&fixture, content);
    use_it(&fixture);
    const size_t live_while_used = tb_counting_allocator_live(&counting);
    /* Some go while the GUI lives, and their memory with them. */
    tb_widget_destroy(content);
    gui_update(&fixture);
    const size_t live_after_some = tb_counting_allocator_live(&counting);

    tb_gui_destroy(fixture.gui);
    fixture.gui = NULL;
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(live_while_used, >, 500);
    TB_TEST_EXPECT_UINT(live_after_some, <, live_while_used);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    /* What the heap gave beside the allocator's own blocks is the arena. */
    TB_TEST_EXPECT_UINT(heap_moved - tb_counting_allocator_made(&counting), ==, GUI_HEAP_BLOCKS);
    gui_fixture_close(&fixture);
}

/* Widgets a layout file holds whole: text, values, a variable by name. */
static void make_form(tb_widget parent)
{
    static const char *const values[] = {"Low", "Medium", "High"};

    (void)tb_grid(tb_label(parent, TB_TEMPORARY(tb_label_desc, .text = "Quality")), NULL);
    (void)tb_grid(
        tb_combobox(parent, TB_TEMPORARY(tb_combobox_desc, .values = values, .value_count = 3)),
        TB_TEMPORARY(tb_grid_options, .column = 1));
    const tb_widget entry = tb_entry(parent, NULL);
    (void)tb_widget_set_text(entry, "a name");
    (void)tb_grid(entry, TB_TEMPORARY(tb_grid_options, .row = 1));
    const tb_widget box = tb_text_box(parent, NULL);
    (void)tb_widget_set_text(box, "a line\nanother line");
    (void)tb_grid(box, TB_TEMPORARY(tb_grid_options, .row = 2));
    const tb_widget entry_of_variable = tb_entry(parent, NULL);
    const tb_gui_value variable = tb_gui_variable(tb_gui_find_var(parent.gui, "var_text"));
    (void)tb_widget_set(entry_of_variable, "variable", &variable);
    (void)tb_grid(entry_of_variable, TB_TEMPORARY(tb_grid_options, .row = 3));
    (void)tb_grid_column_configure(parent, 1,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .uniform = "wide"));
}

/* A widget saved, as text in a buffer of the allocator's; the caller
 * closes the stream. */
static tb_text saved_text(tb_widget widget, const tb_allocator *allocator, tb_stream *stream)
{
    size_t length = 0;

    tb_stream_open_buffer(allocator, stream);
    TB_TEST_REQUIRE_UINT(tb_gui_save(widget, stream, NULL), ==, TB_GUI_FILE_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(stream, &length);
    return tb_text_make((const char *)bytes, length);
}

/* Layouts and workspaces written and read again give back what they took:
 * the widgets and variables a layout makes are the allocator's, and so is
 * what a failed load built before it failed. The arena a file is parsed in
 * is the heap's, which is why this case counts no heap blocks. */
TB_TEST(gui_allocator, layouts_and_workspaces_give_back_what_they_take)
{
    static const char broken[] = "{\"format\": \"badger-gui\", \"version\": 1, \"root\": "
                                 "{\"kind\": \"frame\", \"children\": [{\"kind\": \"nothing\"}]}}";
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    gui_fixture fixture = {0};
    tb_stream stream = {0};
    tb_widget again = TB_WIDGET_NONE;
    tb_gui_file_error error = TB_ZERO;

    open_with_allocator(&fixture, &allocator);
    const tb_widget root = tb_gui_root(fixture.gui);
    TB_TEST_REQUIRE(tb_gui_register_command(fixture.gui, "command", ignore, NULL));
    tb_var_set_name(tb_var_string(fixture.gui, "Text"), "var_text");
    const tb_widget form = tb_frame(root, NULL);
    make_form(form);
    gui_update(&fixture);

    const tb_text layout = saved_text(form, &allocator, &stream);
    TB_TEST_EXPECT_UINT(tb_gui_load(root, layout.bytes, layout.length, "saved", &again, &error), ==,
                        TB_GUI_FILE_OK);
    TB_TEST_EXPECT(tb_widget_alive(again));
    (void)tb_stream_close(&stream);
    /* Content a file cannot hold yet: the save fails part of the way. */
    const tb_widget content = tb_frame(root, NULL);
    make_content(&fixture, content);
    tb_stream_open_buffer(&allocator, &stream);
    TB_TEST_EXPECT_UINT(tb_gui_save(content, &stream, &error), !=, TB_GUI_FILE_OK);
    (void)tb_stream_close(&stream);
    TB_TEST_EXPECT_UINT(tb_gui_load(root, broken, sizeof(broken) - 1, "broken", &again, &error), ==,
                        TB_GUI_FILE_INVALID);

    const tb_widget dock = tb_dock(root, NULL);
    TB_TEST_REQUIRE(tb_dock_add(dock, tb_frame(dock, NULL),
                                TB_TEMPORARY(tb_dock_panel_desc, .id = "one", .title = "One")));
    TB_TEST_REQUIRE(tb_dock_add(dock, tb_frame(dock, NULL),
                                TB_TEMPORARY(tb_dock_panel_desc, .id = "two", .title = "Two",
                                             .beside = "one", .side = TB_DOCK_BOTTOM)));
    tb_stream_open_buffer(&allocator, &stream);
    TB_TEST_REQUIRE_UINT(tb_dock_save(dock, &stream, NULL), ==, TB_GUI_FILE_OK);
    size_t length = 0;
    const unsigned char *const workspace = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_EXPECT_UINT(tb_dock_load(dock, (const char *)workspace, length, "workspace", &error),
                        ==, TB_GUI_FILE_OK);
    (void)tb_stream_close(&stream);
    TB_TEST_EXPECT(tb_dock_set_default(dock));
    TB_TEST_EXPECT(tb_dock_reset(dock));
    gui_update(&fixture);

    gui_fixture_close(&fixture);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), >, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
}

/* Two GUIs with an allocator each keep their memory apart: what one makes
 * and destroys leaves the other's count as it was, and no block of one is
 * ever resized or released through the other, which the allocators would
 * report. */
TB_TEST(gui_allocator, two_guis_keep_their_memory_apart)
{
    tb_counting_allocator first_counting = TB_ZERO;
    tb_counting_allocator second_counting = TB_ZERO;
    const tb_allocator first_allocator = tb_counting_allocator_start(&first_counting);
    const tb_allocator second_allocator = tb_counting_allocator_start(&second_counting);
    gui_fixture first = {0};
    gui_fixture second = {0};

    open_with_allocator(&first, &first_allocator);
    open_with_allocator(&second, &second_allocator);
    const size_t second_made = tb_counting_allocator_made(&second_counting);
    const size_t second_live = tb_counting_allocator_live(&second_counting);

    make_content(&first, tb_gui_root(first.gui));
    use_it(&first);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&first_counting), >, second_live);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&second_counting), ==, second_made);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&second_counting), ==, second_live);

    make_content(&second, tb_gui_root(second.gui));
    const size_t second_filled = tb_counting_allocator_live(&second_counting);
    gui_fixture_close(&first);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&first_counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&second_counting), ==, second_filled);
    use_it(&second);
    gui_fixture_close(&second);

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&first_counting), ==, "none");
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&second_counting), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&second_counting), ==, 0);
}
