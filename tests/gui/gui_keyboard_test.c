/* The keyboard alone, in the retained GUI: edits to text taken back and
 * made again; a menu's accelerators read from their text and chosen by
 * their keys through its menu bar; Alt, alone and with a title's mnemonic,
 * opening the menu bar; and the tooltip of the widget the focus rests on. */
#include "badger/test.h"
#include "gui_fixture.h"

#include <stddef.h>
#include <stdint.h>

static tb_text text_of(tb_widget widget)
{
    return tb_widget_text(widget);
}

static tb_widget entry_in(gui_fixture *fixture, const char *text)
{
    const tb_widget entry =
        tb_entry(tb_gui_root(fixture->gui), &(tb_entry_desc){.text = text, .width = 30});

    TB_TEST_REQUIRE(tb_grid(entry, NULL));
    gui_update(fixture);
    TB_TEST_REQUIRE(tb_widget_focus(entry));
    gui_update(fixture);
    gui_key(fixture, TB_KEY_END, 0);
    return entry;
}

static void type_each(gui_fixture *fixture, const char *text)
{
    char one[2] = {0};

    for (size_t index = 0; text[index] != '\0'; index++)
    {
        one[0] = text[index];
        gui_type(fixture, one);
    }
}

/* ---------------------------------------------------------------------------
 * Edits taken back.
 * ------------------------------------------------------------------------- */

/* Typing is taken back a word at a time, and made again the same way; the
 * caret goes back with the text. */
TB_TEST(gui_keyboard, typing_is_taken_back_a_word_at_a_time_and_made_again)
{
    gui_fixture fixture = {0};
    size_t caret = 0;
    size_t anchor = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget entry = entry_in(&fixture, "");
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(entry), ==, 0);
    type_each(&fixture, "hello world");
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello world")));
    /* The word, the space before it, and the first word: three steps. */
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(entry), ==, 3);

    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello ")));
    TB_TEST_REQUIRE(tb_widget_selection(entry, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 6);
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("")));
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(entry), ==, 0);
    TB_TEST_EXPECT_UINT(tb_widget_redo_count(entry), ==, 3);
    /* With nothing left, it does nothing, and is still the entry's key. */
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("")));
    TB_TEST_EXPECT(!tb_widget_undo(entry));

    /* Made again by Control+Y, and by Control+Shift+Z. */
    gui_key(&fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello ")));
    TB_TEST_EXPECT(tb_widget_redo(entry));
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello world")));
    TB_TEST_EXPECT(!tb_widget_redo(entry));
    TB_TEST_EXPECT_UINT(tb_widget_redo_count(entry), ==, 0);

    /* A new edit after taking one back leaves nothing to make again. */
    TB_TEST_EXPECT(tb_widget_undo(entry));
    type_each(&fixture, "there");
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("hello there")));
    TB_TEST_EXPECT_UINT(tb_widget_redo_count(entry), ==, 0);
    gui_fixture_close(&fixture);
}

/* A paste, a cut, a word erased and a selection typed over are each a step
 * of their own; characters erased one after another are one. */
TB_TEST(gui_keyboard, pastes_cuts_and_erasures_are_steps)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget entry = entry_in(&fixture, "");
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("one two three"));
    gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two three")));
    /* Three characters erased, one after another. */
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two th")));
    /* A word erased. */
    gui_key(&fixture, TB_KEY_BACKSPACE, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two ")));
    /* A selection cut, and one typed over. */
    TB_TEST_REQUIRE(tb_widget_select(entry, 3, 0));
    gui_key(&fixture, TB_KEY_X, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT(" two ")));
    TB_TEST_REQUIRE(tb_widget_select(entry, 4, 1));
    gui_type(&fixture, "x");
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT(" x ")));

    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT(" two ")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two ")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two th")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("one two three")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("")));
    gui_fixture_close(&fixture);
}

typedef struct refusing
{
    bool refuse;
    int32_t changes;
} refusing;

static void on_validate(const tb_gui_event *event, void *user)
{
    const refusing *const how = user;

    if (how->refuse)
    {
        tb_gui_refuse_edit(event->widget);
    }
}

static void on_changed(const tb_gui_event *event, void *user)
{
    refusing *const how = user;

    (void)event;
    how->changes++;
}

/* Text put back is an edit like any other: its variable is set, its change
 * is sent, and its validation may refuse it, which leaves the text as it
 * was. Text the program sets starts the edits over, and a field that is
 * read only takes none back. */
TB_TEST(gui_keyboard, text_put_back_is_validated_set_in_its_variable_and_sent)
{
    gui_fixture fixture = {0};
    refusing how = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_var name = tb_var_string(fixture.gui, "");
    const tb_widget entry = tb_entry(
        tb_gui_root(fixture.gui),
        &(tb_entry_desc){.variable = name, .width = 20, .validate = on_validate, .user = &how});
    TB_TEST_REQUIRE(tb_grid(entry, NULL));
    (void)tb_bind(entry, TB_GUI_EVENT_CHANGED, on_changed, &how);
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_focus(entry));
    type_each(&fixture, "abc");
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(name), TB_TEXT("abc")));
    const int32_t before = how.changes;

    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(name), TB_TEXT("")));
    TB_TEST_EXPECT_INT(how.changes, ==, before + 1);
    /* Refused, the text made again stays away. */
    how.refuse = true;
    gui_key(&fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(name), TB_TEXT("")));
    how.refuse = false;

    /* Set by the program, a text has no edits to take back. */
    type_each(&fixture, "xyz");
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(entry), >, 0);
    TB_TEST_REQUIRE(tb_widget_set_text(entry, "fresh"));
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(entry), ==, 0);
    TB_TEST_EXPECT(!tb_widget_undo(entry));
    /* Nor has one its variable brought. */
    gui_key(&fixture, TB_KEY_END, 0);
    type_each(&fixture, "!");
    TB_TEST_REQUIRE(tb_var_set_text(name, "from the variable"));
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_undo(entry));
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("from the variable")));

    /* Read only, it keeps what it has. */
    gui_key(&fixture, TB_KEY_END, 0);
    type_each(&fixture, "?");
    const tb_gui_value read_only = tb_gui_bool(true);
    TB_TEST_REQUIRE(tb_widget_set(entry, "read_only", &read_only));
    TB_TEST_EXPECT(!tb_widget_undo(entry));
    TB_TEST_EXPECT(tb_text_equal(text_of(entry), TB_TEXT("from the variable?")));
    /* A widget that edits no text has nothing to take back. */
    TB_TEST_EXPECT(!tb_widget_undo(tb_gui_root(fixture.gui)));
    TB_TEST_EXPECT(!tb_widget_redo(tb_gui_root(fixture.gui)));
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(TB_WIDGET_NONE), ==, 0);
    TB_TEST_EXPECT_UINT(tb_widget_redo_count(tb_gui_root(fixture.gui)), ==, 0);
    gui_fixture_close(&fixture);
}

/* A field keeps a hundred and twenty-eight steps, the newest: more edits
 * drop the oldest. A text box takes its lines back too. */
TB_TEST(gui_keyboard, a_field_keeps_its_newest_steps)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box =
        tb_text_box(tb_gui_root(fixture.gui), &(tb_text_box_desc){.width = 30, .height = 4});
    TB_TEST_REQUIRE(tb_grid(box, NULL));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_focus(box));
    gui_type(&fixture, "a");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    gui_type(&fixture, "b");
    TB_TEST_EXPECT(tb_text_equal(text_of(box), TB_TEXT("a\nb")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(box), TB_TEXT("a")));

    /* Each paste is a step. */
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("x"));
    for (int32_t index = 0; index < 200; index++)
    {
        gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    }
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 128);
    for (int32_t index = 0; index < 200; index++)
    {
        gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    }
    /* 201 characters, less the 128 pastes it kept. */
    TB_TEST_EXPECT_UINT(text_of(box).length, ==, 73);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Accelerators.
 * ------------------------------------------------------------------------- */

/* An accelerator's text is a key and its modifiers, however a menu writes
 * it; text that names no key, or two, is none. */
TB_TEST(gui_keyboard, an_accelerators_text_is_a_key_and_its_modifiers)
{
    static const struct
    {
        const char *text;
        tb_key key;
        uint32_t modifiers;
    } read[] = {
        {"Ctrl+S", TB_KEY_S, TB_MODIFIER_CONTROL},
        {"ctrl+shift+z", TB_KEY_Z, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT},
        {"Control-Alt-Del", TB_KEY_DELETE, TB_MODIFIER_CONTROL | TB_MODIFIER_ALT},
        {"Cmd+Q", TB_KEY_Q, TB_MODIFIER_SUPER},
        {"Alt + Enter", TB_KEY_ENTER, TB_MODIFIER_ALT},
        {"Option+Return", TB_KEY_ENTER, TB_MODIFIER_ALT},
        {"F5", TB_KEY_F5, 0},
        {"Shift+F12", TB_KEY_F12, TB_MODIFIER_SHIFT},
        {"F1", TB_KEY_F1, 0},
        {"Del", TB_KEY_DELETE, 0},
        {"Delete", TB_KEY_DELETE, 0},
        {"Ins", TB_KEY_INSERT, 0},
        {"Esc", TB_KEY_ESCAPE, 0},
        {"Space", TB_KEY_SPACE, 0},
        {"Tab", TB_KEY_TAB, 0},
        {"Backspace", TB_KEY_BACKSPACE, 0},
        {"Ctrl+Home", TB_KEY_HOME, TB_MODIFIER_CONTROL},
        {"End", TB_KEY_END, 0},
        {"PgUp", TB_KEY_PAGE_UP, 0},
        {"PageDown", TB_KEY_PAGE_DOWN, 0},
        {"Ctrl+Left", TB_KEY_LEFT, TB_MODIFIER_CONTROL},
        {"Up", TB_KEY_UP, 0},
        {"Ctrl+0", TB_KEY_0, TB_MODIFIER_CONTROL},
        {"9", TB_KEY_9, 0},
        {"Ctrl+`", TB_KEY_GRAVE, TB_MODIFIER_CONTROL},
        {"Win+E", TB_KEY_E, TB_MODIFIER_SUPER},
    };
    static const char *const none[] = {"",
                                       "Ctrl",
                                       "Ctrl+",
                                       "+S",
                                       "Ctrl+S+T",
                                       "F13",
                                       "F0",
                                       "Fx",
                                       "Hyper+S",
                                       "Ctrl++",
                                       "word",
                                       "Ctrl+Shift",
                                       "aVeryLongWordThatIsNoKey"};
    tb_key key = TB_KEY_UNKNOWN;
    uint32_t modifiers = 0;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(read); index++)
    {
        TB_TEST_CONTEXT("%s", read[index].text);
        TB_TEST_EXPECT(tb_gui_parse_accelerator(read[index].text, &key, &modifiers));
        TB_TEST_EXPECT_UINT(key, ==, read[index].key);
        TB_TEST_EXPECT_UINT(modifiers, ==, read[index].modifiers);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(none); index++)
    {
        TB_TEST_CONTEXT("%s", none[index]);
        key = TB_KEY_A;
        modifiers = 7;
        TB_TEST_EXPECT(!tb_gui_parse_accelerator(none[index], &key, &modifiers));
        TB_TEST_EXPECT_UINT(key, ==, TB_KEY_UNKNOWN);
        TB_TEST_EXPECT_UINT(modifiers, ==, 0);
    }
}

typedef struct menus
{
    tb_widget bar;
    tb_widget file;
    tb_widget edit;
    tb_widget recent;
    tb_widget entry;
    int32_t saved;
    int32_t deleted;
    int32_t reopened;
    int32_t refreshed;
    int32_t copied;
    int32_t closed;
} menus;

static void on_item(const tb_gui_event *event, void *user)
{
    int32_t *const count = user;

    (void)event;
    (*count)++;
}

/* A menu bar of File (Save, a grid check, Open recent with one item, and a
 * disabled Close) and Edit (Delete, Refresh, Copy), over an entry. */
static void menus_open(gui_fixture *fixture, menus *made)
{
    const tb_widget root = tb_gui_root(fixture->gui);

    made->bar = tb_menubar(root);
    made->file = tb_menu(made->bar);
    made->edit = tb_menu(made->bar);
    made->recent = tb_menu(made->file);
    (void)tb_menu_add(made->file, &(tb_menu_item_desc){.label = "&Save",
                                                       .accelerator = "Ctrl+S",
                                                       .command = on_item,
                                                       .user = &made->saved});
    (void)tb_menu_add(made->file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_CHECK,
                                                       .label = "Show &grid",
                                                       .accelerator = "Ctrl+G"});
    (void)tb_menu_add(made->recent, &(tb_menu_item_desc){.label = "level.json",
                                                         .accelerator = "Ctrl+Shift+T",
                                                         .command = on_item,
                                                         .user = &made->reopened});
    (void)tb_menu_add(made->file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_CASCADE,
                                                       .label = "Open &recent",
                                                       .submenu = made->recent});
    (void)tb_menu_add(made->file, &(tb_menu_item_desc){.label = "&Close",
                                                       .accelerator = "Ctrl+W",
                                                       .command = on_item,
                                                       .user = &made->closed,
                                                       .disabled = true});
    (void)tb_menu_add(made->edit, &(tb_menu_item_desc){.label = "&Delete",
                                                       .accelerator = "Del",
                                                       .command = on_item,
                                                       .user = &made->deleted});
    (void)tb_menu_add(made->edit, &(tb_menu_item_desc){.label = "&Refresh",
                                                       .accelerator = "F5",
                                                       .command = on_item,
                                                       .user = &made->refreshed});
    (void)tb_menu_add(made->edit, &(tb_menu_item_desc){.label = "&Copy",
                                                       .accelerator = "Ctrl+C",
                                                       .command = on_item,
                                                       .user = &made->copied});
    (void)tb_menubar_add(made->bar, "&File", made->file);
    (void)tb_menubar_add(made->bar, "&Edit", made->edit);
    TB_TEST_REQUIRE(tb_grid(made->bar, &(tb_grid_options){.sticky = TB_STICKY_EW}));
    made->entry = tb_entry(root, &(tb_entry_desc){.text = "level", .width = 20});
    TB_TEST_REQUIRE(tb_grid(made->entry, &(tb_grid_options){.row = 1}));
    gui_update(fixture);
}

/* A key that nothing with the focus used chooses the menu item whose
 * accelerator it is: in a menu, in a menu it cascades to, a check item as
 * well as a command; never a disabled one. */
TB_TEST(gui_keyboard, a_menu_bars_accelerators_choose_their_items)
{
    gui_fixture fixture = {0};
    menus made = {0};

    gui_fixture_open(&fixture, 1.0f);
    menus_open(&fixture, &made);
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.saved, ==, 1);
    /* Command is Control, as a Mac has it. */
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_SUPER);
    TB_TEST_EXPECT_INT(made.saved, ==, 2);
    /* More, or fewer, modifiers than it names is another key. */
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    gui_key(&fixture, TB_KEY_S, 0);
    TB_TEST_EXPECT_INT(made.saved, ==, 2);

    gui_key(&fixture, TB_KEY_G, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_menu_item_checked(made.file, 1));
    gui_key(&fixture, TB_KEY_G, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(!tb_menu_item_checked(made.file, 1));
    gui_key(&fixture, TB_KEY_T, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT_INT(made.reopened, ==, 1);
    gui_key(&fixture, TB_KEY_W, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.closed, ==, 0);
    gui_key(&fixture, TB_KEY_DELETE, 0);
    gui_key(&fixture, TB_KEY_F5, 0);
    TB_TEST_EXPECT_INT(made.deleted, ==, 1);
    TB_TEST_EXPECT_INT(made.refreshed, ==, 1);

    /* The primitive, for an application that routes keys itself. */
    TB_TEST_EXPECT(tb_gui_invoke_accelerator(fixture.gui, TB_KEY_S, TB_MODIFIER_CONTROL));
    TB_TEST_EXPECT(!tb_gui_invoke_accelerator(fixture.gui, TB_KEY_Q, TB_MODIFIER_CONTROL));
    TB_TEST_EXPECT_INT(made.saved, ==, 3);

    /* A menu bar told not to leaves its keys alone. */
    const tb_gui_value off = tb_gui_bool(false);
    TB_TEST_REQUIRE(tb_widget_set(made.bar, "accelerators", &off));
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.saved, ==, 3);
    /* Nor does one that is hidden. */
    const tb_gui_value on = tb_gui_bool(true);
    TB_TEST_REQUIRE(tb_widget_set(made.bar, "accelerators", &on));
    tb_widget_set_visible(made.bar, false);
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.saved, ==, 3);
    gui_fixture_close(&fixture);
}

/* While a name is typed, a key that is text or an edit is the field's and
 * no menu's; a chord the field does not use, and a function key, are the
 * menu's all the same. */
TB_TEST(gui_keyboard, a_field_being_typed_in_keeps_the_keys_of_typing)
{
    gui_fixture fixture = {0};
    menus made = {0};

    gui_fixture_open(&fixture, 1.0f);
    menus_open(&fixture, &made);
    TB_TEST_REQUIRE(tb_widget_focus(made.entry));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_HOME, 0);
    /* Delete erases a character of the name, and deletes nothing else. */
    gui_key(&fixture, TB_KEY_DELETE, 0);
    TB_TEST_EXPECT(tb_text_equal(text_of(made.entry), TB_TEXT("evel")));
    TB_TEST_EXPECT_INT(made.deleted, ==, 0);
    /* Control+C is the field's copy. */
    TB_TEST_REQUIRE(tb_widget_select(made.entry, 4, 0));
    gui_key(&fixture, TB_KEY_C, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.copied, ==, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("evel")));
    /* Control+S and F5 are no key of typing. */
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_F5, 0);
    TB_TEST_EXPECT_INT(made.saved, ==, 1);
    TB_TEST_EXPECT_INT(made.refreshed, ==, 1);
    gui_fixture_close(&fixture);
}

/* With a dialog shown, the keys are the dialog's: a menu bar behind it is
 * not asked. */
TB_TEST(gui_keyboard, a_modal_widget_keeps_keys_from_the_menu_bar_behind_it)
{
    gui_fixture fixture = {0};
    menus made = {0};

    gui_fixture_open(&fixture, 1.0f);
    menus_open(&fixture, &made);
    const tb_widget dialog = tb_frame(tb_gui_root(fixture.gui), &(tb_frame_desc){.padding = 8.0f});
    TB_TEST_REQUIRE(tb_grid(dialog, &(tb_grid_options){.row = 2}));
    TB_TEST_REQUIRE(tb_grid(tb_button(dialog, &(tb_button_desc){.text = "OK"}), NULL));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_show_modal(dialog));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_LEFT_ALT, TB_MODIFIER_ALT);
    TB_TEST_EXPECT_INT(made.saved, ==, 0);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    tb_widget_end_modal(dialog);
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(made.saved, ==, 1);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Alt.
 * ------------------------------------------------------------------------- */

/* Alt pressed and let go opens the menu bar's first menu, walked by the
 * arrows from there; Alt with a title's mnemonic opens that title's; and
 * Alt held for a chord, or with the mouse, opens nothing. */
TB_TEST(gui_keyboard, alt_opens_the_menu_bar)
{
    gui_fixture fixture = {0};
    menus made = {0};

    gui_fixture_open(&fixture, 1.0f);
    menus_open(&fixture, &made);
    gui_key(&fixture, TB_KEY_LEFT_ALT, TB_MODIFIER_ALT);
    TB_TEST_EXPECT(tb_widget_is_popup(made.file));
    TB_TEST_EXPECT_UINT(tb_menu_active(made.file), ==, 0);
    gui_key(&fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT(tb_widget_is_popup(made.edit));
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    /* Enter chooses the item it is on. */
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(made.deleted, ==, 1);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.edit));

    /* Alt with E: Edit's. Then its item by its own mnemonic. */
    gui_key(&fixture, TB_KEY_E, TB_MODIFIER_ALT);
    TB_TEST_EXPECT(tb_widget_is_popup(made.edit));
    gui_key(&fixture, TB_KEY_R, 0);
    TB_TEST_EXPECT_INT(made.refreshed, ==, 1);
    gui_key(&fixture, TB_KEY_F, TB_MODIFIER_ALT);
    TB_TEST_EXPECT(tb_widget_is_popup(made.file));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    /* A letter that is no title's opens nothing. */
    gui_key(&fixture, TB_KEY_Q, TB_MODIFIER_ALT);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    TB_TEST_EXPECT(!tb_widget_is_popup(made.edit));

    /* Alt held while another key goes down is a chord, not Alt alone. */
    const tb_window_event alt_down = {
        .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_LEFT_ALT, .modifiers = TB_MODIFIER_ALT};
    const tb_window_event alt_up = {.type = TB_WINDOW_EVENT_KEY_UP, .key = TB_KEY_LEFT_ALT};
    const tb_window_event other = {
        .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_Q, .modifiers = TB_MODIFIER_ALT};
    tb_gui_feed_event(fixture.gui, &alt_down);
    tb_gui_feed_event(fixture.gui, &other);
    tb_gui_feed_event(fixture.gui, &alt_up);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    /* So is Alt held for a click. */
    tb_gui_feed_event(fixture.gui, &alt_down);
    gui_update(&fixture);
    gui_click(&fixture, (tb_vec2){300.0f, 300.0f});
    tb_gui_feed_event(fixture.gui, &alt_up);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));

    /* A bar that keeps no keys is not opened by Alt either. */
    const tb_gui_value off = tb_gui_bool(false);
    TB_TEST_REQUIRE(tb_widget_set(made.bar, "accelerators", &off));
    gui_key(&fixture, TB_KEY_LEFT_ALT, TB_MODIFIER_ALT);
    gui_key(&fixture, TB_KEY_F, TB_MODIFIER_ALT);
    TB_TEST_EXPECT(!tb_widget_is_popup(made.file));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Tooltips without a mouse.
 * ------------------------------------------------------------------------- */

/* The widget the keyboard moved the focus to shows its tooltip once the
 * focus has rested on it, below it; a key hides it, and the focus moving
 * on shows the next widget's. A focus the mouse gave shows none. */
TB_TEST(gui_keyboard, the_focus_shows_a_widgets_tooltip_without_a_mouse)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget save = tb_button(root, &(tb_button_desc){.text = "Save"});
    const tb_widget load = tb_button(root, &(tb_button_desc){.text = "Load"});
    TB_TEST_REQUIRE(tb_grid(save, NULL));
    TB_TEST_REQUIRE(tb_grid(load, &(tb_grid_options){.column = 1}));
    const tb_widget save_tip =
        tb_tooltip(save, &(tb_tooltip_desc){.text = "Save the level", .delay = 0.5f});
    const tb_widget load_tip =
        tb_tooltip(load, &(tb_tooltip_desc){.text = "Load a level", .delay = 0.5f});
    gui_update(&fixture);

    gui_key(&fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(!tb_widget_is_popup(save_tip));
    tb_gui_update(fixture.gui, 0.6);
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_widget_is_popup(save_tip));
    /* Below the button it is of. */
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(save_tip).y, >=,
                         tb_widget_rect(save).y + tb_widget_rect(save).height - 1e-3f);

    /* The focus moves on: this one hides, and the next shows in its turn. */
    gui_key(&fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(!tb_widget_is_popup(save_tip));
    TB_TEST_EXPECT(!tb_widget_is_popup(load_tip));
    tb_gui_update(fixture.gui, 0.6);
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_widget_is_popup(load_tip));
    /* A key that moves nothing hides it until the focus moves again. */
    gui_key(&fixture, TB_KEY_F5, 0);
    TB_TEST_EXPECT(!tb_widget_is_popup(load_tip));
    tb_gui_update(fixture.gui, 2.0);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_is_popup(load_tip));

    /* A focus that is not shown, the mouse's, brings no tooltip. */
    tb_gui_set_focus_visible(fixture.gui, false);
    TB_TEST_REQUIRE(tb_widget_focus(save));
    tb_gui_update(fixture.gui, 2.0);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_is_popup(save_tip));
    gui_fixture_close(&fixture);
}
