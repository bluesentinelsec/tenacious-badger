/* What a widget is to something that cannot see it: every kind's role; a
 * widget's name, from the one it is given, its own text, or the label
 * before it; its value and its states; and the tree of what a GUI shows,
 * walked as a screen reader, a test or a tool would read it. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Every role has a name of its own, and a value that is no role has none. */
TB_TEST(gui_accessible, every_role_has_a_name_of_its_own)
{
    for (int32_t role = 0; role < (int32_t)TB_GUI_ROLE_COUNT; role++)
    {
        const char *const name = tb_gui_role_name((tb_gui_role)role);

        TB_TEST_CONTEXT("role %d", role);
        TB_TEST_REQUIRE_POINTER(name, !=, NULL);
        TB_TEST_EXPECT(name[0] != '\0');
        TB_TEST_EXPECT(!tb_str_equal(name, "unknown"));
        for (int32_t other = 0; other < role; other++)
        {
            TB_TEST_EXPECT(!tb_str_equal(name, tb_gui_role_name((tb_gui_role)other)));
        }
    }
    TB_TEST_EXPECT_STRING(tb_gui_role_name(TB_GUI_ROLE_BUTTON), ==, "button");
    TB_TEST_EXPECT_STRING(tb_gui_role_name(TB_GUI_ROLE_TEXT_FIELD), ==, "text_field");
    TB_TEST_EXPECT_STRING(tb_gui_role_name(TB_GUI_ROLE_COUNT), ==, "unknown");
    TB_TEST_EXPECT_STRING(tb_gui_role_name((tb_gui_role)-1), ==, "unknown");
}

/* Every kind the engine registers says what its widgets are, but the frame,
 * which only arranges. */
TB_TEST(gui_accessible, every_kind_of_the_engines_has_a_role)
{
    static const struct
    {
        const char *kind;
        tb_gui_role role;
    } expected[] = {{"button", TB_GUI_ROLE_BUTTON},
                    {"label", TB_GUI_ROLE_LABEL},
                    {"checkbutton", TB_GUI_ROLE_CHECK_BOX},
                    {"radiobutton", TB_GUI_ROLE_RADIO_BUTTON},
                    {"switch", TB_GUI_ROLE_SWITCH},
                    {"entry", TB_GUI_ROLE_TEXT_FIELD},
                    {"text", TB_GUI_ROLE_TEXT_FIELD},
                    {"spinbox", TB_GUI_ROLE_SPIN_BOX},
                    {"scale", TB_GUI_ROLE_SLIDER},
                    {"progressbar", TB_GUI_ROLE_PROGRESS},
                    {"combobox", TB_GUI_ROLE_COMBO_BOX},
                    {"listbox", TB_GUI_ROLE_LIST},
                    {"treeview", TB_GUI_ROLE_TREE},
                    {"notebook", TB_GUI_ROLE_TAB_LIST},
                    {"menu", TB_GUI_ROLE_MENU},
                    {"menubar", TB_GUI_ROLE_MENU_BAR},
                    {"scrollbar", TB_GUI_ROLE_SCROLL_BAR},
                    {"scrollframe", TB_GUI_ROLE_SCROLL_AREA},
                    {"panedwindow", TB_GUI_ROLE_SPLITTER},
                    {"separator", TB_GUI_ROLE_SEPARATOR},
                    {"image", TB_GUI_ROLE_IMAGE},
                    {"canvas", TB_GUI_ROLE_CANVAS},
                    {"tooltip", TB_GUI_ROLE_TOOLTIP},
                    {"expander", TB_GUI_ROLE_DISCLOSURE},
                    {"colorbutton", TB_GUI_ROLE_COLOR_WELL}};
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    for (size_t index = 0; index < tb_gui_class_count(fixture.gui); index++)
    {
        const tb_widget_class *const kind = tb_gui_class_at(fixture.gui, index);

        TB_TEST_CONTEXT("kind %s", kind->name);
        if (!tb_str_equal(kind->name, "frame"))
        {
            TB_TEST_EXPECT_UINT(kind->role, !=, TB_GUI_ROLE_NONE);
        }
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(expected); index++)
    {
        const tb_widget_class *const kind = tb_gui_find_class(fixture.gui, expected[index].kind);

        TB_TEST_CONTEXT("kind %s", expected[index].kind);
        TB_TEST_REQUIRE_POINTER(kind, !=, NULL);
        TB_TEST_EXPECT_UINT(kind->role, ==, expected[index].role);
    }
    /* The bars of a window are frames given a role. */
    TB_TEST_EXPECT_UINT(tb_widget_role(tb_toolbar(tb_gui_root(fixture.gui))), ==,
                        TB_GUI_ROLE_TOOL_BAR);
    TB_TEST_EXPECT_UINT(tb_widget_role(tb_statusbar(tb_gui_root(fixture.gui))), ==,
                        TB_GUI_ROLE_STATUS_BAR);
    TB_TEST_EXPECT_UINT(tb_widget_role(tb_gui_root(fixture.gui)), ==, TB_GUI_ROLE_NONE);
    gui_fixture_close(&fixture);
}

/* A form, as forms are written: each field is named by the label before it
 * in its row, holds its text or its number as its value, and says what
 * state it is in. */
TB_TEST(gui_accessible, a_forms_widgets_are_named_valued_and_stated)
{
    gui_fixture fixture = {0};
    tb_accessible said = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    TB_TEST_REQUIRE(tb_grid(tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Name")), NULL));
    const tb_widget name = tb_entry(root, TB_TEMPORARY(tb_entry_desc, .text = "Ada", .width = 12));
    TB_TEST_REQUIRE(tb_grid(name, TB_TEMPORARY(tb_grid_options, .column = 1)));
    TB_TEST_REQUIRE(tb_grid(tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Password")),
                            TB_TEMPORARY(tb_grid_options, .row = 1)));
    const tb_widget secret = tb_entry(
        root, TB_TEMPORARY(tb_entry_desc, .text = "hunter2", .show = "*", .read_only = true));
    TB_TEST_REQUIRE(tb_grid(secret, TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1)));
    TB_TEST_REQUIRE(tb_grid(tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Volume")),
                            TB_TEMPORARY(tb_grid_options, .row = 2)));
    const tb_widget volume =
        tb_scale(root, TB_TEMPORARY(tb_scale_desc, .from = 0.0f, .to = 10.0f, .value = 7.5f));
    TB_TEST_REQUIRE(tb_grid(volume, TB_TEMPORARY(tb_grid_options, .row = 2, .column = 1)));
    const tb_widget remember =
        tb_checkbutton(root, TB_TEMPORARY(tb_checkbutton_desc, .text = "Remember me"));
    TB_TEST_REQUIRE(tb_grid(remember, TB_TEMPORARY(tb_grid_options, .row = 3, .column = 1)));
    const tb_widget save = tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Save"));
    TB_TEST_REQUIRE(tb_grid(save, TB_TEMPORARY(tb_grid_options, .row = 4, .column = 1)));
    (void)tb_tooltip(save, TB_TEMPORARY(tb_tooltip_desc, .text = "Write the settings to disk"));
    const tb_widget quality =
        tb_combobox(root, TB_TEMPORARY(tb_combobox_desc,
                                       .values = TB_TEMPORARY_ARRAY(const char *, "Low", "High"),
                                       .value_count = 2, .current = 1));
    TB_TEST_REQUIRE(tb_grid(quality, TB_TEMPORARY(tb_grid_options, .row = 5, .column = 1)));
    const tb_widget more =
        tb_expander(root, TB_TEMPORARY(tb_expander_desc, .text = "Advanced", .closed = true));
    TB_TEST_REQUIRE(tb_grid(more, TB_TEMPORARY(tb_grid_options, .row = 6)));
    gui_update(&fixture);

    TB_TEST_REQUIRE(tb_widget_accessible(name, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_TEXT_FIELD);
    TB_TEST_EXPECT_STRING(said.name, ==, "Name");
    TB_TEST_EXPECT_STRING(said.value, ==, "Ada");
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_FOCUSABLE) != 0);
    TB_TEST_EXPECT((said.states & (TB_ACCESSIBLE_FOCUSED | TB_ACCESSIBLE_READ_ONLY)) == 0);
    TB_TEST_EXPECT_FLOAT(said.rect.width, >, 0.0f);

    /* A field that shows marks says nothing of what it holds. */
    TB_TEST_REQUIRE(tb_widget_accessible(secret, &said));
    TB_TEST_EXPECT_STRING(said.name, ==, "Password");
    TB_TEST_EXPECT_STRING(said.value, ==, "");
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_READ_ONLY) != 0);

    TB_TEST_REQUIRE(tb_widget_accessible(volume, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_SLIDER);
    TB_TEST_EXPECT_STRING(said.name, ==, "Volume");
    TB_TEST_EXPECT_STRING(said.value, ==, "7.5");

    /* A check box is named by its own text, and says when it is on. */
    TB_TEST_REQUIRE(tb_widget_accessible(remember, &said));
    TB_TEST_EXPECT_STRING(said.name, ==, "Remember me");
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_CHECKED) == 0);
    gui_click(&fixture, gui_middle(tb_widget_rect(remember)));
    TB_TEST_REQUIRE(tb_widget_accessible(remember, &said));
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_CHECKED) != 0);
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_FOCUSED) == 0);
    TB_TEST_REQUIRE(tb_widget_focus(remember));
    TB_TEST_REQUIRE(tb_widget_accessible(remember, &said));
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_FOCUSED) != 0);

    /* A button's tooltip is its description; disabled, it says so. */
    TB_TEST_REQUIRE(tb_widget_accessible(save, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_BUTTON);
    TB_TEST_EXPECT_STRING(said.name, ==, "Save");
    TB_TEST_EXPECT_STRING(said.description, ==, "Write the settings to disk");
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_DISABLED) == 0);
    tb_widget_set_enabled(save, false);
    TB_TEST_REQUIRE(tb_widget_accessible(save, &said));
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_DISABLED) != 0);

    TB_TEST_REQUIRE(tb_widget_accessible(quality, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_COMBO_BOX);
    TB_TEST_EXPECT_STRING(said.value, ==, "High");

    TB_TEST_REQUIRE(tb_widget_accessible(more, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_DISCLOSURE);
    TB_TEST_EXPECT_STRING(said.name, ==, "Advanced");
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_COLLAPSED) != 0);
    TB_TEST_REQUIRE(tb_expander_set_open(more, true));
    TB_TEST_REQUIRE(tb_widget_accessible(more, &said));
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_EXPANDED) != 0);
    TB_TEST_EXPECT((said.states & TB_ACCESSIBLE_COLLAPSED) == 0);
    gui_fixture_close(&fixture);
}

/* A widget is given a name and a role of its own, by function and by
 * property; a name too long is cut at a character's edge; and a widget
 * that is gone is nothing. */
TB_TEST(gui_accessible, a_widget_is_given_a_name_and_a_role)
{
    gui_fixture fixture = {0};
    tb_accessible said = TB_ZERO;
    char long_name[400] = {0};
    /* An e with an acute accent, as UTF-8 writes it. */
    static const char e_acute[] = "\xC3\xA9";

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget button =
        tb_button(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_button_desc, .text = "+"));
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    TB_TEST_EXPECT(tb_widget_set_accessible_name(button, "Add an actor"));
    TB_TEST_REQUIRE(tb_widget_accessible(button, &said));
    TB_TEST_EXPECT_STRING(said.name, ==, "Add an actor");
    /* Taken away, its own text names it again. */
    TB_TEST_EXPECT(tb_widget_set_accessible_name(button, ""));
    TB_TEST_REQUIRE(tb_widget_accessible(button, &said));
    TB_TEST_EXPECT_STRING(said.name, ==, "+");

    const tb_gui_value named = tb_gui_text(TB_TEXT("Zoom in"));
    const tb_gui_value role = tb_gui_enum((int32_t)TB_GUI_ROLE_SWITCH);
    tb_gui_value read = TB_ZERO;
    TB_TEST_EXPECT(tb_widget_set(button, "accessible_name", &named));
    TB_TEST_EXPECT(tb_widget_set(button, "role", &role));
    TB_TEST_EXPECT_UINT(tb_widget_role(button), ==, TB_GUI_ROLE_SWITCH);
    TB_TEST_REQUIRE(tb_widget_get(button, "accessible_name", &read));
    TB_TEST_EXPECT(tb_text_equal(read.text, TB_TEXT("Zoom in")));
    TB_TEST_REQUIRE(tb_widget_get(button, "role", &read));
    TB_TEST_EXPECT_INT(read.integer, ==, (int32_t)TB_GUI_ROLE_SWITCH);
    /* No role of its own is its kind's again; a value that is no role is
     * refused. */
    TB_TEST_EXPECT(tb_widget_set_role(button, TB_GUI_ROLE_NONE));
    TB_TEST_EXPECT_UINT(tb_widget_role(button), ==, TB_GUI_ROLE_BUTTON);
    TB_TEST_EXPECT(!tb_widget_set_role(button, TB_GUI_ROLE_COUNT));

    /* Two bytes a character, more of them than a name holds: cut between
     * two characters, never inside one. */
    for (size_t index = 0; index + 2 < sizeof(long_name); index += 2)
    {
        memcpy(&long_name[index], e_acute, 2);
    }
    TB_TEST_EXPECT(tb_widget_set_accessible_name(button, long_name));
    TB_TEST_REQUIRE(tb_widget_accessible(button, &said));
    const size_t length = tb_str_length(said.name);
    TB_TEST_EXPECT_UINT(length, <, TB_ACCESSIBLE_TEXT_SIZE);
    TB_TEST_EXPECT_UINT(length, >=, TB_ACCESSIBLE_TEXT_SIZE - 3);
    TB_TEST_EXPECT_UINT(length % 2, ==, 0);
    /* Only its first line. */
    TB_TEST_EXPECT(tb_widget_set_accessible_name(button, "First\nSecond"));
    TB_TEST_REQUIRE(tb_widget_accessible(button, &said));
    TB_TEST_EXPECT_STRING(said.name, ==, "First");

    tb_widget_destroy(button);
    TB_TEST_EXPECT(!tb_widget_accessible(button, &said));
    TB_TEST_EXPECT_UINT(said.role, ==, TB_GUI_ROLE_NONE);
    TB_TEST_EXPECT_STRING(said.name, ==, "");
    TB_TEST_EXPECT(!tb_widget_set_accessible_name(button, "x"));
    TB_TEST_EXPECT(!tb_widget_set_role(button, TB_GUI_ROLE_BUTTON));
    TB_TEST_EXPECT_UINT(tb_widget_role(button), ==, TB_GUI_ROLE_NONE);
    gui_fixture_close(&fixture);
}

typedef struct heard
{
    tb_gui_role roles[32];
    size_t depths[32];
    char names[32][TB_ACCESSIBLE_TEXT_SIZE];
    size_t count;
} heard;

static void hear(const tb_accessible *accessible, void *user)
{
    heard *const log = (heard *)user;

    if (log->count < 32)
    {
        log->roles[log->count] = accessible->role;
        log->depths[log->count] = accessible->depth;
        memcpy(log->names[log->count], accessible->name, sizeof(log->names[0]));
        log->count++;
    }
}

/* A window is read out as it is drawn: each widget before the widgets in
 * it, those hidden left out, tooltips given as descriptions and not as
 * widgets; and with a dialog shown, the dialog alone. */
TB_TEST(gui_accessible, a_gui_is_walked_as_it_is_drawn)
{
    gui_fixture fixture = {0};
    heard log = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget bar = tb_toolbar(root);
    TB_TEST_REQUIRE(tb_grid(bar, NULL));
    const tb_widget open = tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Open"));
    TB_TEST_REQUIRE(tb_grid(open, NULL));
    (void)tb_tooltip(open, TB_TEMPORARY(tb_tooltip_desc, .text = "Open a level"));
    const tb_widget hidden = tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Hidden"));
    TB_TEST_REQUIRE(tb_grid(hidden, TB_TEMPORARY(tb_grid_options, .column = 1)));
    tb_widget_set_visible(hidden, false);
    const tb_widget title = tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Level 1"));
    TB_TEST_REQUIRE(tb_grid(title, TB_TEMPORARY(tb_grid_options, .row = 1)));
    gui_update(&fixture);

    TB_TEST_EXPECT_UINT(tb_gui_accessible_walk(fixture.gui, hear, &log), ==, 4);
    TB_TEST_REQUIRE_UINT(log.count, ==, 4);
    TB_TEST_EXPECT_UINT(log.roles[0], ==, TB_GUI_ROLE_NONE);
    TB_TEST_EXPECT_UINT(log.depths[0], ==, 0);
    TB_TEST_EXPECT_UINT(log.roles[1], ==, TB_GUI_ROLE_TOOL_BAR);
    TB_TEST_EXPECT_UINT(log.depths[1], ==, 1);
    TB_TEST_EXPECT_UINT(log.roles[2], ==, TB_GUI_ROLE_BUTTON);
    TB_TEST_EXPECT_STRING(log.names[2], ==, "Open");
    TB_TEST_EXPECT_UINT(log.depths[2], ==, 2);
    TB_TEST_EXPECT_UINT(log.roles[3], ==, TB_GUI_ROLE_LABEL);
    TB_TEST_EXPECT_STRING(log.names[3], ==, "Level 1");
    TB_TEST_EXPECT_UINT(log.depths[3], ==, 1);

    /* A dialog is the window while it is shown. */
    const tb_widget dialog = tb_frame(root, TB_TEMPORARY(tb_frame_desc, .padding = 8.0f));
    TB_TEST_REQUIRE(tb_grid(dialog, TB_TEMPORARY(tb_grid_options, .row = 2)));
    TB_TEST_REQUIRE(tb_widget_set_role(dialog, TB_GUI_ROLE_DIALOG));
    TB_TEST_REQUIRE(tb_widget_set_accessible_name(dialog, "Save changes?"));
    TB_TEST_REQUIRE(tb_grid(tb_button(dialog, TB_TEMPORARY(tb_button_desc, .text = "Yes")), NULL));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_show_modal(dialog));
    gui_update(&fixture);
    log = TB_LITERAL(heard) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_gui_accessible_walk(fixture.gui, hear, &log), ==, 2);
    TB_TEST_EXPECT_UINT(log.roles[0], ==, TB_GUI_ROLE_DIALOG);
    TB_TEST_EXPECT_STRING(log.names[0], ==, "Save changes?");
    TB_TEST_EXPECT_STRING(log.names[1], ==, "Yes");
    gui_fixture_close(&fixture);
}
