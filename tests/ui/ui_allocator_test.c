/* The allocator an interface is made with (tb_ui_options::allocator):
 * everything it allocates for itself comes from it and goes back to it, and
 * the heap gives only what the header says is not from it. */
#include "badger/memory.h"

#include "badger/test.h"
#include "counting_allocator.h"
#include "ui_fixture.h"

#include <stddef.h>

/* The heap blocks an interface takes whatever its allocator: the arena of a
 * frame's text and layouts, one chunk while a frame fits in it. */
#define UI_HEAP_BLOCKS 1u
/* Widgets of the scene, enough that the interface's arrays grow. */
#define UI_BUTTONS 200

static void busy_scene(ui_fixture *fixture)
{
    static const char *const headers[] = {"Name", "Value"};
    static const float widths[] = {80.0f, 0.0f};
    static const char *const choices[] = {"One", "Two", "Three"};
    tb_ui *const ui = fixture->ui;

    if (!tb_ui_begin_window(ui, "Busy", TB_LITERAL(tb_canvas_rect){10, 10, 420, 560}, 0))
    {
        return;
    }
    tb_ui_heading(ui, "Heading");
    tb_ui_text_wrapped(ui, "Wrapped text that is long enough to need more than a line in the "
                           "window, which is not very wide.");
    (void)tb_ui_checkbox(ui, "Enabled", &fixture->flag);
    (void)tb_ui_slider_float(ui, "Amount", &fixture->value, 0.0f, 100.0f, "%.1f");
    (void)tb_ui_combo(ui, "Choice", &fixture->selected, choices, 3);
    fixture->returned[0] = tb_ui_text_field(ui, "Name", fixture->text, sizeof(fixture->text));
    fixture->ids[0] = tb_ui_last_id(ui);
    if (tb_ui_header(ui, "Header", true))
    {
        tb_ui_progress(ui, 0.42f, NULL);
    }
    tb_ui_begin_table(ui, "Table", 2, headers, widths);
    for (int row = 0; row < 3; row++)
    {
        tb_ui_textf(ui, "Row %d", row);
        tb_ui_textf(ui, "%d", row * 10);
    }
    tb_ui_end_table(ui);
    for (int index = 0; index < UI_BUTTONS; index++)
    {
        tb_ui_push_id_int(ui, index);
        (void)tb_ui_button(ui, "Button");
        tb_ui_pop_id(ui);
    }
    tb_ui_end_window(ui);
}

/* An interface that builds frames of many widgets, takes text, and copies
 * and pastes it holds its state, its commands and its clipboard in the
 * allocator's blocks. Every one is released by tb_ui_destroy(), each with
 * the size it was given, and the heap gives the frame's arena alone. */
TB_TEST(ui_allocator, an_interface_takes_its_memory_from_its_allocator)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    ui_fixture fixture = {0};

    /* The fixture's font and theme, and an interface of the case's own. */
    ui_fixture_open(&fixture, 1.0f, 0);
    const tb_ui_theme theme = *tb_ui_get_theme(fixture.ui);
    tb_ui_destroy(fixture.ui);
    const size_t heap_before = tb_memory_allocations_made();
    fixture.ui =
        tb_ui_create(TB_TEMPORARY(tb_ui_options, .theme = &theme, .allocator = &allocator));
    fixture.scene = busy_scene;
    fixture.value = 25.0f;

    /* Two frames, so that the window has its scroll bar and the field its
     * place beside it. */
    ui_frame(&fixture);
    ui_frame(&fixture);
    ui_click(&fixture, ui_middle(ui_rect_of(&fixture, fixture.ids[0])));
    TB_TEST_REQUIRE_UINT(ui_stats(&fixture).focus, ==, fixture.ids[0]);
    ui_type(&fixture, "typed");
    ui_frame(&fixture);
    TB_TEST_EXPECT_STRING(fixture.text, ==, "typed");
    ui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    ui_frame(&fixture);
    ui_key(&fixture, TB_KEY_C, TB_MODIFIER_CONTROL);
    ui_frame(&fixture);
    TB_TEST_EXPECT(tb_text_equal(tb_ui_clipboard(fixture.ui), TB_TEXT("typed")));
    tb_ui_set_clipboard(fixture.ui, TB_TEXT(" and pasted"));
    ui_key(&fixture, TB_KEY_END, 0);
    ui_frame(&fixture);
    ui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    ui_frame(&fixture);
    TB_TEST_EXPECT_STRING(fixture.text, ==, "typed and pasted");
    for (int frame = 0; frame < 8; frame++)
    {
        ui_frame(&fixture);
    }
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_ui_destroy(fixture.ui);
    fixture.ui = NULL;
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    /* The interface, its states and their index, its focusable widgets,
     * its commands, and its clipboard's text. */
    TB_TEST_EXPECT_UINT(live_while_used, >=, 6);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    /* What the heap gave beside the allocator's own blocks is the arena. */
    TB_TEST_EXPECT_UINT(heap_moved - tb_counting_allocator_made(&counting), ==, UI_HEAP_BLOCKS);
    ui_fixture_close(&fixture);
}

/* With no allocator an interface is the heap's, as it was before it could
 * take one: the option is left zero. */
TB_TEST(ui_allocator, an_interface_given_none_uses_the_heap)
{
    ui_fixture fixture = {0};

    ui_fixture_open(&fixture, 1.0f, 0);
    const size_t blocks_before = tb_memory_allocation_count();
    fixture.scene = busy_scene;
    ui_frame(&fixture);
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), >, blocks_before);
    ui_fixture_close(&fixture);
}
