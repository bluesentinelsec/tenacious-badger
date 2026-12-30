/* The benchmark's tools at the benchmark's resolutions: the data browser,
 * the graph editor and the file browser are each laid out in six sizes of
 * window, and at the scales of a display of 150% and 200%, and in every
 * one their widgets are inside the window, the view fills what the bars
 * leave, and everything a user works has a name for a screen reader. None
 * of them was written for a size: the grid does it. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "data_browser_ui.h"
#include "file_browser_ui.h"
#include "graph_editor_ui.h"
#include "settings_ui.h"

#include <stddef.h>
#include <stdint.h>

/* A window's size in pixels, and its display's scale. */
typedef struct window_size
{
    uint32_t width;
    uint32_t height;
    float scale;
} window_size;

static const window_size sizes[] = {
    {1280, 720, 1.0f},  {1280, 800, 1.0f},  {1920, 1080, 1.0f}, {2560, 1440, 1.0f},
    {3440, 1440, 1.0f}, {3840, 2160, 1.0f}, {1920, 1080, 1.5f}, {3840, 2160, 2.0f},
};

#define SIZE_COUNT (sizeof(sizes) / sizeof(sizes[0]))

/* What a walk of the window found. */
typedef struct layout_check
{
    float width; /* the window's, in units */
    float height;
    size_t outside; /* widgets not wholly in the window */
    size_t unnamed; /* buttons and fields without a name */
    size_t seen;
} layout_check;

static void check_widget(const tb_accessible *accessible, void *user)
{
    layout_check *const check = (layout_check *)user;
    const tb_canvas_rect rect = accessible->rect;
    /* A pixel of slack at the largest scale. */
    const float slack = 0.51f;
    const bool worked =
        accessible->role == TB_GUI_ROLE_BUTTON || accessible->role == TB_GUI_ROLE_TEXT_FIELD;

    check->seen++;
    if (rect.x < -slack || rect.y < -slack || rect.x + rect.width > check->width + slack ||
        rect.y + rect.height > check->height + slack)
    {
        check->outside++;
    }
    if (worked && accessible->name[0] == '\0')
    {
        check->unnamed++;
    }
}

/* Lay the window out in a size, and check it: `view` fills the width but
 * for `beside` units, and the bars are above and below it. */
static void check_size(gui_fixture *fixture, const window_size *size, tb_widget view, float beside)
{
    layout_check check = {.width = (float)size->width / size->scale,
                          .height = (float)size->height / size->scale};

    gui_resize(fixture, size->width, size->height, size->scale);
    gui_update(fixture);
    gui_update(fixture);
    (void)tb_gui_accessible_walk(fixture->gui, check_widget, &check);
    TB_TEST_EXPECT_UINT(check.seen, >, 8);
    TB_TEST_EXPECT_UINT(check.outside, ==, 0);
    TB_TEST_EXPECT_UINT(check.unnamed, ==, 0);
    const tb_canvas_rect rect = tb_widget_rect(view);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.x, 0.0, 0.51);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.width, check.width - beside, 1.01);
    /* A bar above it, a bar below it, and nothing else. */
    TB_TEST_EXPECT_FLOAT(rect.y, >, 20.0f);
    TB_TEST_EXPECT_FLOAT(rect.y, <, 70.0f);
    TB_TEST_EXPECT_FLOAT(check.height - (rect.y + rect.height), >, 15.0f);
    TB_TEST_EXPECT_FLOAT(check.height - (rect.y + rect.height), <, 50.0f);
}

/* The data browser's table takes the room every window gives it. */
TB_TEST(demo_tools_layout, the_data_browser_fills_every_size_of_window)
{
    gui_fixture fixture = {0};
    data_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    data_browser_open(&browser, fixture.gui, 1000);
    for (size_t index = 0; index < SIZE_COUNT; index++)
    {
        check_size(&fixture, &sizes[index], browser.table, 0.0f);
    }
    data_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* The graph editor's canvas takes what its panel leaves, and the panel
 * stays as wide. */
TB_TEST(demo_tools_layout, the_graph_editor_fills_every_size_of_window)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, sizes[0].width, sizes[0].height, sizes[0].scale);
    graph_editor_open(&editor, fixture.gui, 200);
    gui_update(&fixture);
    const float panel = (float)sizes[0].width - tb_widget_rect(editor.canvas).width;
    TB_TEST_EXPECT_FLOAT(panel, >, 200.0f);
    TB_TEST_EXPECT_FLOAT(panel, <, 400.0f);
    for (size_t index = 0; index < SIZE_COUNT; index++)
    {
        check_size(&fixture, &sizes[index], editor.canvas, panel);
        /* Framed, the whole graph is in whatever canvas there is. */
        graph_editor_frame_all(&editor);
        gui_update(&fixture);
        TB_TEST_EXPECT_UINT(editor.painted_nodes, ==, 200);
    }
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* The file browser's list and its grid take the same room, and the grid
 * has more columns in a wider window. */
TB_TEST(demo_tools_layout, the_file_browser_fills_every_size_of_window)
{
    gui_fixture fixture = {0};
    file_browser browser = TB_ZERO;
    size_t narrow = 0;
    size_t wide = 0;

    gui_fixture_open(&fixture, 1.0f);
    file_browser_open(&browser, fixture.gui, 1000);
    for (size_t index = 0; index < SIZE_COUNT; index++)
    {
        file_browser_set_view(&browser, FILE_VIEW_LIST);
        check_size(&fixture, &sizes[index], browser.table, 0.0f);
        file_browser_set_view(&browser, FILE_VIEW_GRID);
        check_size(&fixture, &sizes[index], browser.grid, 0.0f);
        if (index == 0)
        {
            narrow = tb_iconview_columns(browser.grid);
        }
        if (index == 5)
        {
            wide = tb_iconview_columns(browser.grid);
        }
    }
    TB_TEST_EXPECT_UINT(narrow, >, 5);
    TB_TEST_EXPECT_UINT(wide, >, narrow * 2);
    file_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* The settings window keeps every page's fields in the window and named,
 * its buttons at the bottom right, in every size. */
TB_TEST(demo_tools_layout, the_settings_window_holds_every_size_of_window)
{
    gui_fixture fixture = {0};
    settings_app app = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&app, fixture.gui, NULL);
    for (size_t index = 0; index < SIZE_COUNT; index++)
    {
        const float width = (float)sizes[index].width / sizes[index].scale;
        const float height = (float)sizes[index].height / sizes[index].scale;

        gui_resize(&fixture, sizes[index].width, sizes[index].height, sizes[index].scale);
        for (int32_t page = 0; page < PREFS_CATEGORY_COUNT; page++)
        {
            layout_check check = {.width = width, .height = height};

            settings_app_show_page(&app, (prefs_category)page);
            gui_update(&fixture);
            gui_update(&fixture);
            (void)tb_gui_accessible_walk(fixture.gui, check_widget, &check);
            TB_TEST_EXPECT_UINT(check.seen, >, 12);
            TB_TEST_EXPECT_UINT(check.outside, ==, 0);
            TB_TEST_EXPECT_UINT(check.unnamed, ==, 0);
        }
        const tb_canvas_rect apply = tb_widget_rect(app.apply);
        TB_TEST_EXPECT_FLOAT(width - (apply.x + apply.width), <, 24.0f);
        TB_TEST_EXPECT_FLOAT(height - (apply.y + apply.height), <, 24.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_rect(app.cancel).x, <, apply.x);
    }
    settings_app_close(&app);
    gui_fixture_close(&fixture);
}
