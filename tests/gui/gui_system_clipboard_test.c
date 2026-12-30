/* A GUI, and an immediate interface, given a window system's clipboard: the
 * productivity layer over tb_clipboard_read() and tb_clipboard_write(). The
 * window system is the test's own, with a clipboard that keeps what it is
 * given, so no window is opened and no clipboard of the machine's is
 * touched: what is checked is what the interface makes of each answer. */
#include "platform/shared/clipboard_transfer.h"
#include "platform/shared/window.h"
#include "ui/ui_clipboard.h"

#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

typedef struct fake_clipboard
{
    tb_clipboard_store store;
    tb_clipboard_result failing; /* What every call answers, when not OK. */
} fake_clipboard;

static tb_clipboard_result fake_query(tb_window_system *system, tb_clipboard_id id,
                                      const char *format)
{
    const fake_clipboard *const fake = (const fake_clipboard *)system->native;

    (void)id;
    return fake->failing != TB_CLIPBOARD_OK ? fake->failing
                                            : tb_clipboard_store_query(&fake->store, format);
}

static tb_clipboard_result fake_read(tb_window_system *system, tb_clipboard_id id,
                                     const char *format, void **bytes, size_t *length)
{
    const fake_clipboard *const fake = (const fake_clipboard *)system->native;

    (void)id;
    return fake->failing != TB_CLIPBOARD_OK
               ? fake->failing
               : tb_clipboard_store_read(&fake->store, format, bytes, length);
}

static tb_clipboard_result fake_write(tb_window_system *system, tb_clipboard_id id,
                                      const tb_clipboard_item *items, size_t count)
{
    fake_clipboard *const fake = (fake_clipboard *)system->native;

    (void)id;
    if (fake->failing != TB_CLIPBOARD_OK)
    {
        return fake->failing;
    }
    tb_clipboard_store_set(&fake->store, items, count);
    return TB_CLIPBOARD_OK;
}

static uint64_t fake_change_count(tb_window_system *system, tb_clipboard_id id)
{
    (void)system;
    (void)id;
    return 0;
}

static const tb_clipboard_ops fake_ops = {
    .query = fake_query, .read = fake_read, .write = fake_write, .change_count = fake_change_count};

/* Another program copies: text, or bytes in another format. */
static void other_program_copies(fake_clipboard *fake, const char *format, const char *bytes)
{
    const tb_clipboard_item item = {format, bytes, tb_str_length(bytes)};

    tb_clipboard_store_set(&fake->store, &item, 1);
}

static const char *fake_text(const fake_clipboard *fake)
{
    const tb_clipboard_stored *const text =
        tb_clipboard_store_find(&fake->store, TB_CLIPBOARD_TEXT);

    return (const char *)(text != NULL ? text->bytes : "(none)");
}

TB_TEST(gui_system_clipboard, line_endings_become_unix_ones)
{
    char windows[] = "one\r\ntwo\r\n\r\nthree";
    char old_mac[] = "one\rtwo\r";
    char mixed[] = "\r\n\n\r\r\nx";
    char plain[] = "no change\n";
    char empty[] = "";

    TB_TEST_EXPECT_UINT(tb_ui_clipboard_unix_lines(windows, sizeof(windows) - 1), ==, 14);
    TB_TEST_EXPECT_STRING(windows, ==, "one\ntwo\n\nthree");
    TB_TEST_EXPECT_UINT(tb_ui_clipboard_unix_lines(old_mac, sizeof(old_mac) - 1), ==, 8);
    TB_TEST_EXPECT_STRING(old_mac, ==, "one\ntwo\n");
    TB_TEST_EXPECT_UINT(tb_ui_clipboard_unix_lines(mixed, sizeof(mixed) - 1), ==, 5);
    TB_TEST_EXPECT_STRING(mixed, ==, "\n\n\n\nx");
    TB_TEST_EXPECT_UINT(tb_ui_clipboard_unix_lines(plain, sizeof(plain) - 1), ==, 10);
    TB_TEST_EXPECT_STRING(plain, ==, "no change\n");
    TB_TEST_EXPECT_UINT(tb_ui_clipboard_unix_lines(empty, 0), ==, 0);
}

/* What the GUI copies is on the system's clipboard; what another program
 * copied is what the GUI pastes, with its line endings made the GUI's. */
TB_TEST(gui_system_clipboard, a_gui_copies_to_and_pastes_from_the_systems)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    tb_gui *const gui = tb_gui_create(NULL);

    tb_gui_use_system_clipboard(gui, &system);
    tb_gui_set_clipboard(gui, TB_TEXT("from the GUI"));
    TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "from the GUI");
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(gui));

    other_program_copies(&fake, TB_CLIPBOARD_TEXT, "from\r\nNotepad\r\n");
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("from\nNotepad\n")));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(gui));

    /* An image on the clipboard is not the GUI's stale text: Paste pastes
     * nothing. So does an empty clipboard. */
    other_program_copies(&fake, TB_CLIPBOARD_PNG, "not really a PNG");
    TB_TEST_EXPECT_UINT(tb_gui_clipboard(gui).length, ==, 0);
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(gui));
    tb_clipboard_store_clear(&fake.store);
    TB_TEST_EXPECT_UINT(tb_gui_clipboard(gui).length, ==, 0);

    /* Taken back, the GUI has its own alone, and the system's is left be. */
    tb_gui_use_system_clipboard(gui, NULL);
    tb_gui_set_clipboard(gui, TB_TEXT("private"));
    TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "(none)");
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("private")));
    tb_gui_destroy(gui);
    tb_clipboard_store_clear(&fake.store);
}

/* A system clipboard that cannot be used, for each reason there is, leaves
 * the GUI on its own, and the GUI says so. */
TB_TEST(gui_system_clipboard, a_clipboard_that_cannot_be_used_falls_back_to_the_guis)
{
    static const tb_clipboard_result reasons[] = {TB_CLIPBOARD_UNAVAILABLE, TB_CLIPBOARD_BUSY,
                                                  TB_CLIPBOARD_TIMED_OUT, TB_CLIPBOARD_OS_ERROR,
                                                  TB_CLIPBOARD_TOO_LARGE};
    /* A window system whose backend has no clipboard at all. */
    tb_window_system bare = TB_ZERO;
    tb_gui *gui = tb_gui_create(NULL);

    tb_gui_use_system_clipboard(gui, &bare);
    tb_gui_set_clipboard(gui, TB_TEXT("kept"));
    TB_TEST_EXPECT(tb_gui_clipboard_fell_back(gui));
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("kept")));
    TB_TEST_EXPECT(tb_gui_clipboard_fell_back(gui));
    tb_gui_destroy(gui);

    for (size_t index = 0; index < TB_TEST_COUNT_OF(reasons); index++)
    {
        fake_clipboard fake = TB_ZERO;
        tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
        TB_TEST_CONTEXT("%s", tb_clipboard_result_name(reasons[index]));
        gui = tb_gui_create(NULL);
        tb_gui_use_system_clipboard(gui, &system);

        /* The copy gets through; the paste cannot be read. */
        tb_gui_set_clipboard(gui, TB_TEXT("copied"));
        fake.failing = reasons[index];
        TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("copied")));
        TB_TEST_EXPECT(tb_gui_clipboard_fell_back(gui));

        /* The copy does not get through: it is pasted all the same, even
         * once the clipboard answers again with what it held before. */
        tb_gui_set_clipboard(gui, TB_TEXT("newer"));
        TB_TEST_EXPECT(tb_gui_clipboard_fell_back(gui));
        fake.failing = TB_CLIPBOARD_OK;
        TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "copied");
        TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(gui), TB_TEXT("newer")));

        /* The next copy reaches the system's, and the fallback is over. */
        tb_gui_set_clipboard(gui, TB_TEXT("newest"));
        TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "newest");
        TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(gui));
        tb_gui_destroy(gui);
        tb_clipboard_store_clear(&fake.store);
    }
}

/* Text that the system's clipboard would not carry whole stays the GUI's:
 * it is not UTF-8, as a widget's text never is, but a program's may be. */
TB_TEST(gui_system_clipboard, text_the_system_refuses_is_still_pasted)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    tb_gui *const gui = tb_gui_create(NULL);

    tb_gui_use_system_clipboard(gui, &system);
    tb_gui_set_clipboard(gui, tb_text_make("a\0b", 3));
    TB_TEST_EXPECT(tb_gui_clipboard_fell_back(gui));
    TB_TEST_EXPECT_UINT(tb_gui_clipboard(gui).length, ==, 3);
    TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "(none)");
    tb_gui_destroy(gui);
}

/* The immediate interface has the same clipboard, by the same functions. */
TB_TEST(gui_system_clipboard, an_immediate_interface_uses_the_systems_too)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    tb_ui *const ui = tb_ui_create(NULL);
    char *const long_text = (char *)tb_malloc(20000);

    /* Its own clipboard holds text of any length. */
    memset(long_text, 'x', 20000);
    tb_ui_set_clipboard(ui, tb_text_make(long_text, 20000));
    TB_TEST_EXPECT_UINT(tb_ui_clipboard(ui).length, ==, 20000);
    TB_TEST_EXPECT(!tb_ui_clipboard_fell_back(ui));

    tb_ui_use_system_clipboard(ui, &system);
    tb_ui_set_clipboard(ui, TB_TEXT("from the interface"));
    TB_TEST_EXPECT_STRING(fake_text(&fake), ==, "from the interface");
    other_program_copies(&fake, TB_CLIPBOARD_TEXT, "a\r\nb");
    TB_TEST_EXPECT(tb_text_equal(tb_ui_clipboard(ui), TB_TEXT("a\nb")));
    fake.failing = TB_CLIPBOARD_BUSY;
    TB_TEST_EXPECT(tb_text_equal(tb_ui_clipboard(ui), TB_TEXT("a\nb")));
    TB_TEST_EXPECT(tb_ui_clipboard_fell_back(ui));
    tb_ui_use_system_clipboard(ui, NULL);
    TB_TEST_EXPECT(!tb_ui_clipboard_fell_back(ui));
    TB_TEST_EXPECT(tb_text_equal(tb_ui_clipboard(ui), TB_TEXT("a\nb")));
    tb_ui_set_clipboard_functions(ui, NULL);
    tb_free(long_text);
    tb_ui_destroy(ui);
    tb_clipboard_store_clear(&fake.store);
}
