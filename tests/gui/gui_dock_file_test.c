/* Workspaces: a dock's arrangement written as text, the same for the same
 * arrangement, and read back; the panels a dock has arranged by a file
 * that names others too; every fault of a file refused with its place and
 * its reason, the arrangement left as it was; thousands of damaged files
 * that neither crash nor change the dock; files read through a VFS; the
 * arrangement a dock goes back to; and a workspace kept in a file between
 * runs. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Bytes of a workspace's text, in these tests. */
#define TEXT_CAPACITY 4096u
#define PATH_CAPACITY 1024u
#define WORKSPACE_PATH "editor/workspace.json"

typedef struct file_case
{
    gui_fixture fixture;
    tb_widget dock;
    int commands;
} file_case;

static void count_command(const tb_gui_event *event, void *user)
{
    file_case *const made = (file_case *)user;

    (void)event;
    made->commands++;
}

static void add_panel(file_case *made, const char *id, const char *beside, tb_dock_side side,
                      float share)
{
    const tb_widget panel = gui_box(made->dock, 20.0f, 20.0f);

    TB_TEST_REQUIRE(tb_dock_add(made->dock, panel,
                                TB_TEMPORARY(tb_dock_panel_desc, .id = id, .closable = true,
                                             .beside = beside, .side = side, .share = share)));
}

/* A dock over the whole GUI with an editor's panels: an outliner, a scene
 * over a console and its log, and an inspector. */
static void open_editor(file_case *made)
{
    *made = TB_LITERAL(file_case) TB_ZERO;
    gui_fixture_open(&made->fixture, 1.0f);
    const tb_widget root = tb_gui_root(made->fixture.gui);
    TB_TEST_REQUIRE(tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    TB_TEST_REQUIRE(tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    made->dock = tb_dock(root, TB_TEMPORARY(tb_dock_desc, .command = count_command, .user = made));
    TB_TEST_REQUIRE(tb_grid(made->dock, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW)));
    add_panel(made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    add_panel(made, "outliner", NULL, TB_DOCK_LEFT, 0.25f);
    add_panel(made, "inspector", NULL, TB_DOCK_RIGHT, 0.25f);
    add_panel(made, "console", "scene", TB_DOCK_BOTTOM, 0.3f);
    add_panel(made, "log", "console", TB_DOCK_TAB, 0.0f);
    gui_update(&made->fixture);
}

static void close_editor(file_case *made)
{
    gui_fixture_close(&made->fixture);
}

/* A dock's workspace as text, terminated. */
static void save_text(tb_widget dock, char *text, size_t capacity)
{
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_dock_save(dock, &sink, NULL), ==, TB_GUI_FILE_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE(length < capacity);
    memcpy(text, bytes, length);
    text[length] = '\0';
    (void)tb_stream_close(&sink);
}

static bool contains(const char *text, const char *part)
{
    return tb_str_find(text, 0, TB_STR_END, part) != TB_STR_NOT_FOUND;
}

static tb_gui_file_result load_text(tb_widget dock, const char *text, tb_gui_file_error *error)
{
    return tb_dock_load(dock, text, tb_str_length(text), "workspace.json", error);
}

static tb_dock_panel_info info_of(file_case *made, const char *id)
{
    tb_dock_panel_info info = {0};

    gui_update(&made->fixture);
    TB_TEST_REQUIRE(tb_dock_panel_find(made->dock, id, &info));
    return info;
}

/* ---------------------------------------------------------------------------
 * Written and read back.
 * ------------------------------------------------------------------------- */

/* The format, pinned: a file an older engine wrote is read by this one. */
static const char small_workspace[] = "{\n"
                                      "  \"format\": \"badger-workspace\",\n"
                                      "  \"version\": 1,\n"
                                      "  \"root\": {\n"
                                      "    \"split\": \"across\",\n"
                                      "    \"ratio\": 0.75,\n"
                                      "    \"first\": {\n"
                                      "      \"tabs\": [\n"
                                      "        \"scene\",\n"
                                      "        \"game\"\n"
                                      "      ],\n"
                                      "      \"selected\": \"game\"\n"
                                      "    },\n"
                                      "    \"second\": {\n"
                                      "      \"tabs\": [\n"
                                      "        \"inspector\"\n"
                                      "      ],\n"
                                      "      \"selected\": \"inspector\"\n"
                                      "    }\n"
                                      "  },\n"
                                      "  \"floating\": [\n"
                                      "    {\n"
                                      "      \"rect\": [\n"
                                      "        40,\n"
                                      "        60.5,\n"
                                      "        300,\n"
                                      "        200\n"
                                      "      ],\n"
                                      "      \"tabs\": [\n"
                                      "        \"palette\"\n"
                                      "      ],\n"
                                      "      \"selected\": \"palette\"\n"
                                      "    }\n"
                                      "  ],\n"
                                      "  \"closed\": [\n"
                                      "    \"console\"\n"
                                      "  ]\n"
                                      "}\n";

TB_TEST(gui_dock_file, a_workspace_is_written_as_the_format_says)
{
    file_case made = TB_ZERO;
    char text[TEXT_CAPACITY] = {0};

    gui_fixture_open(&made.fixture, 1.0f);
    made.dock = tb_dock(tb_gui_root(made.fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(made.dock, NULL));
    /* An empty dock has no tree. */
    save_text(made.dock, text, sizeof(text));
    TB_TEST_EXPECT(contains(text, "\"root\": null"));
    add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    add_panel(&made, "game", "scene", TB_DOCK_TAB, 0.0f);
    add_panel(&made, "inspector", NULL, TB_DOCK_RIGHT, 0.25f);
    add_panel(&made, "palette", NULL, TB_DOCK_FLOAT, 0.0f);
    add_panel(&made, "console", NULL, TB_DOCK_BOTTOM, 0.0f);
    TB_TEST_REQUIRE(tb_dock_float(made.dock, "palette",
                                  TB_LITERAL(tb_canvas_rect){40.0f, 60.5f, 300.0f, 200.0f}));
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "console"));
    save_text(made.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, small_workspace);
    /* The text arranges a dock as it was, and is written the same again. */
    TB_TEST_REQUIRE(tb_dock_place(made.dock, "game", NULL, TB_DOCK_LEFT, 0.5f));
    TB_TEST_REQUIRE(tb_dock_show(made.dock, "console"));
    TB_TEST_REQUIRE_UINT(load_text(made.dock, small_workspace, NULL), ==, TB_GUI_FILE_OK);
    save_text(made.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, small_workspace);
    close_editor(&made);
}

/* An arrangement saved, changed every way, and loaded is the arrangement
 * saved: the text of it is the same, and so is where each panel is. */
TB_TEST(gui_dock_file, a_workspace_saved_is_loaded_back_the_same)
{
    file_case made = TB_ZERO;
    char saved[TEXT_CAPACITY] = {0};
    char again[TEXT_CAPACITY] = {0};

    open_editor(&made);
    add_panel(&made, "palette", NULL, TB_DOCK_FLOAT, 0.0f);
    add_panel(&made, "notes", "palette", TB_DOCK_TAB, 0.0f);
    add_panel(&made, "help", NULL, TB_DOCK_FLOAT, 0.0f);
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "help"));
    TB_TEST_REQUIRE(tb_dock_select(made.dock, "console"));
    const tb_canvas_rect scene = info_of(&made, "scene").rect;
    const tb_canvas_rect palette = info_of(&made, "palette").rect;
    save_text(made.dock, saved, sizeof(saved));

    /* Everything somewhere else. */
    TB_TEST_REQUIRE(tb_dock_place(made.dock, "scene", NULL, TB_DOCK_FLOAT, 0.0f));
    TB_TEST_REQUIRE(tb_dock_place(made.dock, "inspector", "outliner", TB_DOCK_TAB, 0.0f));
    TB_TEST_REQUIRE(tb_dock_place(made.dock, "notes", NULL, TB_DOCK_TOP, 0.2f));
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "console"));
    TB_TEST_REQUIRE(tb_dock_show(made.dock, "help"));
    save_text(made.dock, again, sizeof(again));
    TB_TEST_EXPECT(!tb_str_equal(saved, again));

    const uint64_t revision = tb_dock_revision(made.dock);
    TB_TEST_REQUIRE_UINT(load_text(made.dock, saved, NULL), ==, TB_GUI_FILE_OK);
    TB_TEST_EXPECT(tb_dock_revision(made.dock) > revision);
    save_text(made.dock, again, sizeof(again));
    TB_TEST_EXPECT_STRING(again, ==, saved);
    TB_TEST_EXPECT_FLOAT_NEAR(info_of(&made, "scene").rect.x, scene.x, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(info_of(&made, "scene").rect.height, scene.height, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(info_of(&made, "palette").rect.x, palette.x, 1e-3);
    TB_TEST_EXPECT_UINT(info_of(&made, "notes").group, ==, info_of(&made, "palette").group);
    TB_TEST_EXPECT(info_of(&made, "notes").selected);
    TB_TEST_EXPECT(info_of(&made, "console").selected);
    TB_TEST_EXPECT(!info_of(&made, "log").selected);
    TB_TEST_EXPECT_UINT(info_of(&made, "help").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT(!tb_widget_visible(info_of(&made, "help").widget));
    TB_TEST_EXPECT(tb_widget_visible(info_of(&made, "console").widget));
    /* Loading is the program's doing, not its user's. */
    TB_TEST_EXPECT_INT(made.commands, ==, 0);
    close_editor(&made);
}

/* A file arranges the panels the dock has: those it names that the dock
 * lacks are passed over, with the groups and splits they leave empty, and a
 * panel it does not name joins the group with the most room. */
TB_TEST(gui_dock_file, a_workspace_arranges_the_panels_the_dock_has)
{
    static const char text[] =
        "{\"format\": \"badger-workspace\", \"version\": 1,"
        " \"root\": {\"split\": \"down\", \"ratio\": 0.6,"
        "   \"first\": {\"split\": \"across\", \"ratio\": 0.3,"
        "     \"first\": {\"tabs\": [\"gone\", \"also gone\"], \"selected\": \"gone\"},"
        "     \"second\": {\"tabs\": [\"scene\", \"missing\", \"inspector\"],"
        "                  \"selected\": \"inspector\"}},"
        "   \"second\": {\"tabs\": [\"console\"], \"selected\": \"nobody\"}},"
        " \"floating\": [{\"rect\": [10, 20, 300, 200], \"tabs\": [\"absent\"]},"
        "               {\"rect\": [50, 60, 320, 240], \"tabs\": [\"outliner\"]}],"
        " \"closed\": [\"log\", \"unknown\"]}";
    file_case made = TB_ZERO;

    open_editor(&made);
    add_panel(&made, "new", NULL, TB_DOCK_FLOAT, 0.0f);
    TB_TEST_REQUIRE_UINT(load_text(made.dock, text, NULL), ==, TB_GUI_FILE_OK);
    const tb_dock_panel_info scene = info_of(&made, "scene");
    const tb_dock_panel_info inspector = info_of(&made, "inspector");
    const tb_dock_panel_info console = info_of(&made, "console");
    const tb_dock_panel_info outliner = info_of(&made, "outliner");

    /* The group of panels that are gone is left out: the scene's group has
     * the whole upper part. */
    TB_TEST_EXPECT_FLOAT_NEAR(scene.rect.x, 0.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(scene.rect.width, GUI_WIDTH, 1e-3);
    TB_TEST_EXPECT_UINT(scene.group, ==, inspector.group);
    TB_TEST_EXPECT_UINT(inspector.tab, ==, 1);
    TB_TEST_EXPECT(console.rect.y > scene.rect.y);
    TB_TEST_EXPECT_FLOAT_NEAR(console.rect.width, GUI_WIDTH, 1e-3);
    /* A chosen tab the group has not: its first is shown. */
    TB_TEST_EXPECT(console.selected);
    TB_TEST_EXPECT_UINT(outliner.state, ==, TB_DOCK_PANEL_FLOATING);
    TB_TEST_EXPECT_FLOAT_NEAR(outliner.rect.x, 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(outliner.rect.width, 320.0f, 1e-3);
    TB_TEST_EXPECT_UINT(info_of(&made, "log").state, ==, TB_DOCK_PANEL_CLOSED);
    /* The panel the file does not know is shown, with the scene. */
    const tb_dock_panel_info added = info_of(&made, "new");
    TB_TEST_EXPECT_UINT(added.state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_EXPECT_UINT(added.group, ==, scene.group);
    TB_TEST_EXPECT(added.selected);

    /* A file with no tree, and a dock none of whose panels it names: they
     * are shown all the same, in a group of their own. */
    TB_TEST_REQUIRE_UINT(
        load_text(made.dock, "{\"format\": \"badger-workspace\", \"version\": 1}", NULL), ==,
        TB_GUI_FILE_OK);
    TB_TEST_EXPECT_UINT(info_of(&made, "scene").group, ==, info_of(&made, "log").group);
    TB_TEST_EXPECT_FLOAT_NEAR(info_of(&made, "scene").rect.width, GUI_WIDTH, 1e-3);
    TB_TEST_EXPECT_UINT(info_of(&made, "new").state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_REQUIRE_UINT(load_text(made.dock,
                                   "{\"format\": \"badger-workspace\", \"version\": 1,"
                                   " \"root\": null, \"floating\": [], \"closed\": []}",
                                   NULL),
                         ==, TB_GUI_FILE_OK);
    close_editor(&made);
}

/* ---------------------------------------------------------------------------
 * Refused.
 * ------------------------------------------------------------------------- */

typedef struct refusal
{
    const char *text;
    tb_gui_file_result result;
    const char *path;   /* of the value at fault */
    const char *reason; /* a part of it */
} refusal;

#define HEAD "{\"format\": \"badger-workspace\", \"version\": 1, "
#define GROUP "{\"tabs\": [\"scene\"]}"

static const refusal refusals[] = {
    {"", TB_GUI_FILE_MALFORMED, "", ""},
    {"{\"format\": ", TB_GUI_FILE_MALFORMED, "", ""},
    {"[1, 2]", TB_GUI_FILE_INVALID, "$", "not a workspace"},
    {"{\"version\": 1}", TB_GUI_FILE_INVALID, "$", "not a workspace"},
    {"{\"format\": \"badger-gui\", \"version\": 1}", TB_GUI_FILE_INVALID, "$", "not a workspace"},
    {"{\"format\": 7, \"version\": 1}", TB_GUI_FILE_INVALID, "$", "not a workspace"},
    {"{\"format\": \"badger-workspace\"}", TB_GUI_FILE_INVALID, "$", "version"},
    {"{\"format\": \"badger-workspace\", \"version\": 0}", TB_GUI_FILE_INVALID, "$", "version"},
    {"{\"format\": \"badger-workspace\", \"version\": 1.5}", TB_GUI_FILE_INVALID, "$", "version"},
    {"{\"format\": \"badger-workspace\", \"version\": 2}", TB_GUI_FILE_INVALID, "$", "newer"},
    {HEAD "\"panels\": []}", TB_GUI_FILE_INVALID, "$", "unknown key"},
    {HEAD "\"root\": 5}", TB_GUI_FILE_INVALID, "$.root", "a split or a group"},
    {HEAD "\"root\": {}}", TB_GUI_FILE_INVALID, "$.root", "no tabs"},
    {HEAD "\"root\": {\"tabs\": \"scene\"}}", TB_GUI_FILE_INVALID, "$.root.tabs", "list"},
    {HEAD "\"root\": {\"tabs\": [5]}}", TB_GUI_FILE_INVALID, "$.root.tabs[0]", "id"},
    {HEAD "\"root\": {\"tabs\": [\"\"]}}", TB_GUI_FILE_INVALID, "$.root.tabs[0]", "id"},
    {HEAD "\"root\": {\"tabs\": [\"a\", \"b\", \"a\"]}}", TB_GUI_FILE_INVALID, "$.root.tabs[2]",
     "twice"},
    {HEAD "\"root\": {\"tabs\": [\"a\"], \"selected\": 1}}", TB_GUI_FILE_INVALID, "$.root.selected",
     "id"},
    {HEAD "\"root\": {\"tabs\": [\"a\"], \"shown\": \"a\"}}", TB_GUI_FILE_INVALID, "$.root",
     "unknown key"},
    {HEAD "\"root\": {\"split\": \"sideways\", \"ratio\": 0.5, \"first\": " GROUP
          ", \"second\": " GROUP "}}",
     TB_GUI_FILE_INVALID, "$.root.split", "across"},
    {HEAD "\"root\": {\"split\": 1, \"ratio\": 0.5, \"first\": " GROUP ", \"second\": " GROUP "}}",
     TB_GUI_FILE_INVALID, "$.root.split", "across"},
    {HEAD "\"root\": {\"split\": \"across\", \"first\": " GROUP ", \"second\": " GROUP "}}",
     TB_GUI_FILE_INVALID, "$.root.ratio", "ratio"},
    {HEAD "\"root\": {\"split\": \"across\", \"ratio\": 0, \"first\": " GROUP ", \"second\": "
          "{\"tabs\": []}}}",
     TB_GUI_FILE_INVALID, "$.root.ratio", "ratio"},
    {HEAD "\"root\": {\"split\": \"across\", \"ratio\": 1, \"first\": " GROUP ", \"second\": "
          "{\"tabs\": []}}}",
     TB_GUI_FILE_INVALID, "$.root.ratio", "ratio"},
    {HEAD "\"root\": {\"split\": \"across\", \"ratio\": \"half\", \"first\": " GROUP
          ", \"second\": {\"tabs\": []}}}",
     TB_GUI_FILE_INVALID, "$.root.ratio", "ratio"},
    {HEAD "\"root\": {\"split\": \"down\", \"ratio\": 0.5, \"first\": " GROUP "}}",
     TB_GUI_FILE_INVALID, "$.root.second", "two nodes"},
    {HEAD "\"root\": {\"split\": \"down\", \"ratio\": 0.5, \"first\": " GROUP ", \"second\": [1]}}",
     TB_GUI_FILE_INVALID, "$.root.second", "a split or a group"},
    {HEAD "\"root\": {\"split\": \"down\", \"ratio\": 0.5, \"first\": " GROUP ", \"second\": "
          "{\"tabs\": [\"scene\"]}}}",
     TB_GUI_FILE_INVALID, "$.root.second.tabs[0]", "twice"},
    {HEAD "\"root\": {\"split\": \"down\", \"ratio\": 0.5, \"first\": " GROUP
          ", \"second\": {\"tabs\": []}, \"tabs\": []}}",
     TB_GUI_FILE_INVALID, "$.root", "unknown key"},
    {HEAD "\"floating\": {}}", TB_GUI_FILE_INVALID, "$.floating", "floating"},
    {HEAD "\"floating\": [5]}", TB_GUI_FILE_INVALID, "$.floating[0]", "floating"},
    {HEAD "\"floating\": [{\"tabs\": [\"a\"]}]}", TB_GUI_FILE_INVALID, "$.floating[0]", "rect"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, 3], \"tabs\": [\"a\"]}]}", TB_GUI_FILE_INVALID,
     "$.floating[0]", "rect"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, 0, 4], \"tabs\": [\"a\"]}]}", TB_GUI_FILE_INVALID,
     "$.floating[0]", "rect"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, \"x\", 4], \"tabs\": [\"a\"]}]}", TB_GUI_FILE_INVALID,
     "$.floating[0]", "rect"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, 3e30, 4], \"tabs\": [\"a\"]}]}", TB_GUI_FILE_INVALID,
     "$.floating[0]", "rect"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, 3, 4]}]}", TB_GUI_FILE_INVALID, "$.floating[0]",
     "no tabs"},
    {HEAD "\"floating\": [{\"rect\": [1, 2, 3, 4], \"tabs\": [\"a\"], \"z\": 1}]}",
     TB_GUI_FILE_INVALID, "$.floating[0]", "unknown key"},
    {HEAD "\"closed\": \"scene\"}", TB_GUI_FILE_INVALID, "$.closed", "list"},
    {HEAD "\"closed\": [null]}", TB_GUI_FILE_INVALID, "$.closed[0]", "id"},
    {HEAD "\"root\": " GROUP ", \"closed\": [\"scene\"]}", TB_GUI_FILE_INVALID, "$.closed[0]",
     "twice"},
};

static tb_stream_result refusing_write(void *state, const void *bytes, size_t length,
                                       size_t *transferred)
{
    (void)state;
    (void)bytes;
    (void)length;
    *transferred = 0;
    return TB_STREAM_NO_SPACE;
}

static tb_stream_result nothing_to_release(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions refusing_functions = {.write_bytes = refusing_write,
                                                       .release = nothing_to_release};

/* Every fault is refused with where it is and why, and the arrangement is
 * as it was. */
TB_TEST(gui_dock_file, a_faulty_workspace_is_refused_and_changes_nothing)
{
    file_case made = TB_ZERO;
    char before[TEXT_CAPACITY] = {0};
    char after[TEXT_CAPACITY] = {0};

    open_editor(&made);
    save_text(made.dock, before, sizeof(before));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(refusals); index++)
    {
        const refusal *const fault = &refusals[index];
        tb_gui_file_error error = TB_ZERO;

        TB_TEST_CONTEXT("%s", fault->text);
        TB_TEST_EXPECT_UINT(load_text(made.dock, fault->text, &error), ==, fault->result);
        TB_TEST_EXPECT_UINT(error.result, ==, fault->result);
        TB_TEST_EXPECT_STRING(error.path, ==, fault->path);
        TB_TEST_EXPECT(contains(error.reason, fault->reason));
        TB_TEST_EXPECT(tb_str_starts_with(error.message, "workspace.json:"));
        TB_TEST_EXPECT(error.line >= 1);
        save_text(made.dock, after, sizeof(after));
        TB_TEST_EXPECT_STRING(after, ==, before);
    }
    /* Without a name or an error to fill, it is refused as quietly. */
    TB_TEST_EXPECT_UINT(tb_dock_load(made.dock, "[", 1, NULL, NULL), ==, TB_GUI_FILE_MALFORMED);
    TB_TEST_EXPECT_UINT(tb_dock_load(made.dock, NULL, 0, NULL, NULL), ==, TB_GUI_FILE_MALFORMED);
    /* Another kind of widget is no dock, and neither is a stale handle. */
    tb_gui_file_error error = TB_ZERO;
    tb_stream sink = {0};
    const tb_widget scene = info_of(&made, "scene").widget;
    TB_TEST_EXPECT_UINT(load_text(scene, before, &error), ==, TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT_STRING(error.reason, ==, "not a dock");
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_dock_save(scene, &sink, &error), ==, TB_GUI_FILE_INVALID);
    (void)tb_stream_close(&sink);
    TB_TEST_EXPECT(!tb_dock_set_default(scene));
    TB_TEST_EXPECT(!tb_dock_reset(scene));
    TB_TEST_EXPECT(!tb_dock_keep(scene, "nowhere.json", NULL));
    /* A stream that takes nothing. */
    tb_stream refusing = {&refusing_functions, NULL};
    TB_TEST_EXPECT_UINT(tb_dock_save(made.dock, &refusing, &error), ==, TB_GUI_FILE_OUTPUT_FAILED);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_GUI_FILE_OUTPUT_FAILED);
    TB_TEST_EXPECT(error.message[0] != '\0');
    close_editor(&made);
}

/* A file that names more panels than a workspace holds, or nests deeper
 * than one is split, is refused. */
TB_TEST(gui_dock_file, a_workspace_past_its_limits_is_refused)
{
    file_case made = TB_ZERO;
    const size_t capacity = 96u * 1024u;
    char *const text = (char *)tb_malloc(capacity);
    size_t used = 0;
    tb_gui_file_error error = TB_ZERO;

    open_editor(&made);
    used = tb_fmt_buffer(text, capacity, "%s\"closed\": [", HEAD);
    for (size_t index = 0; index < 4100; index++)
    {
        used +=
            tb_fmt_buffer(text + used, capacity - used, "%s\"p%zu\"", index > 0 ? "," : "", index);
    }
    used += tb_fmt_buffer(text + used, capacity - used, "]}");
    TB_TEST_EXPECT_UINT(tb_dock_load(made.dock, text, used, NULL, &error), ==, TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT(contains(error.reason, "more panels"));

    used = tb_fmt_buffer(text, capacity, "%s\"root\": ", HEAD);
    for (size_t depth = 0; depth < 80; depth++)
    {
        used += tb_fmt_buffer(text + used, capacity - used,
                              "{\"split\": \"down\", \"ratio\": 0.5, \"first\": "
                              "{\"tabs\": []}, \"second\": ");
    }
    TB_TEST_EXPECT_UINT(tb_dock_load(made.dock, text, used, NULL, &error), ==,
                        TB_GUI_FILE_MALFORMED);
    tb_free(text);
    close_editor(&made);
}

/* Thousands of damaged files: one cut short at every length, and one with
 * a byte changed at every place. None crashes, and one that is refused
 * leaves the dock as it was. */
TB_TEST(gui_dock_file, damaged_workspaces_neither_crash_nor_change_the_dock)
{
    static const char bytes[] = {'{', '}', '[', ']', '"', ',', ':', '0', 'x', ' ', '\0', '\n'};
    file_case made = TB_ZERO;
    char valid[TEXT_CAPACITY] = {0};
    char damaged[TEXT_CAPACITY] = {0};
    char after[TEXT_CAPACITY] = {0};
    size_t refused = 0;
    size_t taken = 0;

    open_editor(&made);
    add_panel(&made, "palette", NULL, TB_DOCK_FLOAT, 0.0f);
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "log"));
    save_text(made.dock, valid, sizeof(valid));
    const size_t length = tb_str_length(valid);
    for (size_t cut = 0; cut + 2 < length; cut++)
    {
        TB_TEST_CONTEXT("cut at %zu", cut);
        TB_TEST_EXPECT_UINT(tb_dock_load(made.dock, valid, cut, NULL, NULL), !=, TB_GUI_FILE_OK);
    }
    save_text(made.dock, after, sizeof(after));
    TB_TEST_EXPECT_STRING(after, ==, valid);
    for (size_t place = 0; place < length; place++)
    {
        for (size_t which = 0; which < sizeof(bytes); which++)
        {
            memcpy(damaged, valid, length + 1);
            damaged[place] = bytes[which];
            if (tb_dock_load(made.dock, damaged, length, NULL, NULL) == TB_GUI_FILE_OK)
            {
                /* A byte changed made another workspace: the dock follows
                 * it, and is put back. */
                taken++;
                TB_TEST_REQUIRE_UINT(tb_dock_load(made.dock, valid, length, NULL, NULL), ==,
                                     TB_GUI_FILE_OK);
                continue;
            }
            refused++;
            save_text(made.dock, after, sizeof(after));
            if (!tb_str_equal(after, valid))
            {
                TB_TEST_CONTEXT("byte %zu changed to %d", place, (int)bytes[which]);
                TB_TEST_EXPECT_STRING(after, ==, valid);
            }
        }
    }
    TB_TEST_EXPECT_UINT(refused, >, 3000);
    TB_TEST_EXPECT_UINT(refused + taken, ==, length * sizeof(bytes));
    gui_update(&made.fixture);
    close_editor(&made);
}

/* ---------------------------------------------------------------------------
 * Files through a VFS.
 * ------------------------------------------------------------------------- */

typedef struct memory_file
{
    const char *bytes;
    size_t length;
    bool missing;
    bool failing;
} memory_file;

static bool memory_is_workspace(const char *name, size_t length)
{
    return length == tb_str_length(WORKSPACE_PATH) && memcmp(name, WORKSPACE_PATH, length) == 0;
}

static tb_vfs_result memory_open(void *state, const char *name, size_t length,
                                 const tb_allocator *allocator, tb_stream *stream)
{
    memory_file *const file = (memory_file *)state;

    if (file->missing || !memory_is_workspace(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    if (file->failing)
    {
        return TB_VFS_INPUT_FAILED;
    }
    tb_stream_open_memory(file->bytes, file->length, allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result memory_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const memory_file *const file = (const memory_file *)state;

    if (file->missing || !memory_is_workspace(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = file->length};
    return TB_VFS_OK;
}

static tb_vfs_result memory_list(void *state, const char *directory, size_t length,
                                 tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void memory_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions memory_functions = {memory_open, memory_query, memory_list,
                                                         memory_release};

/* A workspace is read through a VFS; one missing, or that fails, says so. */
TB_TEST(gui_dock_file, a_workspace_loads_through_a_vfs)
{
    file_case made = TB_ZERO;
    memory_file file = {.bytes = small_workspace, .length = sizeof(small_workspace) - 1};
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_gui_file_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0, TB_LITERAL(tb_vfs_source){&memory_functions, &file}, 0), ==,
        TB_VFS_OK);
    open_editor(&made);
    TB_TEST_EXPECT_UINT(tb_dock_load_file(made.dock, vfs, WORKSPACE_PATH, &error), ==,
                        TB_GUI_FILE_OK);
    /* The scene and the inspector as the file has them; the console closed. */
    TB_TEST_EXPECT(info_of(&made, "inspector").rect.x > info_of(&made, "scene").rect.x);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").state, ==, TB_DOCK_PANEL_CLOSED);
    file.missing = true;
    TB_TEST_EXPECT_UINT(tb_dock_load_file(made.dock, vfs, WORKSPACE_PATH, &error), ==,
                        TB_GUI_FILE_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, WORKSPACE_PATH));
    file.missing = false;
    file.failing = true;
    TB_TEST_EXPECT_UINT(tb_dock_load_file(made.dock, vfs, WORKSPACE_PATH, NULL), ==,
                        TB_GUI_FILE_INPUT_FAILED);
    file.failing = false;
    file.bytes = "{\"format\": \"badger-workspace\", \"version\": 9}";
    file.length = tb_str_length(file.bytes);
    TB_TEST_EXPECT_UINT(tb_dock_load_file(made.dock, vfs, WORKSPACE_PATH, &error), ==,
                        TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, WORKSPACE_PATH ":1:"));
    close_editor(&made);
    tb_vfs_destroy(vfs);
}

/* ---------------------------------------------------------------------------
 * The default, and a workspace kept in a file.
 * ------------------------------------------------------------------------- */

/* A dock goes back to the arrangement it was told to remember. */
TB_TEST(gui_dock_file, a_dock_goes_back_to_its_default)
{
    file_case made = TB_ZERO;
    char remembered[TEXT_CAPACITY] = {0};
    char now[TEXT_CAPACITY] = {0};

    open_editor(&made);
    TB_TEST_EXPECT(!tb_dock_reset(made.dock));
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "log"));
    TB_TEST_EXPECT(tb_dock_set_default(made.dock));
    save_text(made.dock, remembered, sizeof(remembered));
    TB_TEST_REQUIRE(tb_dock_place(made.dock, "outliner", NULL, TB_DOCK_FLOAT, 0.0f));
    TB_TEST_REQUIRE(tb_dock_show(made.dock, "log"));
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "scene"));
    TB_TEST_EXPECT(tb_dock_reset(made.dock));
    save_text(made.dock, now, sizeof(now));
    TB_TEST_EXPECT_STRING(now, ==, remembered);
    TB_TEST_EXPECT_UINT(info_of(&made, "log").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT_UINT(info_of(&made, "scene").state, ==, TB_DOCK_PANEL_DOCKED);
    /* Remembered again, it is the newer one that is gone back to. */
    TB_TEST_REQUIRE(tb_dock_show(made.dock, "log"));
    TB_TEST_EXPECT(tb_dock_set_default(made.dock));
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "log"));
    TB_TEST_EXPECT(tb_dock_reset(made.dock));
    TB_TEST_EXPECT_UINT(info_of(&made, "log").state, ==, TB_DOCK_PANEL_DOCKED);
    close_editor(&made);
}

static tb_path_view view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* The bytes of a file, terminated; false when there is none. */
static bool read_file(const char *path, char *text, size_t capacity)
{
    tb_fs_buffer buffer = {0};

    if (tb_fs_read_file(view_of(path), NULL, capacity - 1, &buffer) != TB_FS_OK)
    {
        return false;
    }
    memcpy(text, buffer.data, buffer.length);
    text[buffer.length] = '\0';
    tb_fs_buffer_free(&buffer);
    return true;
}

/* A workspace's file in a directory of its own, which the dock makes. */
static void workspace_in(const char *directory, char *folder, char *path, size_t capacity)
{
    const tb_path_style style = tb_fs_native_style();
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(
        tb_path_join(style, view_of(directory), view_of("workspaces"), folder, capacity, &required),
        ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(
        tb_path_join(style, view_of(folder), view_of("editor.json"), path, capacity, &required), ==,
        TB_PATH_OK);
}

/* A workspace kept in a file: nothing is written until the user changes
 * the arrangement; then the file is the arrangement, and a dock that keeps
 * the same file in a later run is arranged by it. */
TB_TEST(gui_dock_file, a_workspace_is_kept_in_a_file_between_runs)
{
    char directory[PATH_CAPACITY] = {0};
    char folder[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    char written[TEXT_CAPACITY] = {0};
    char text[TEXT_CAPACITY] = {0};
    char original[TEXT_CAPACITY] = {0};
    tb_gui_file_error error = TB_ZERO;
    file_case first = TB_ZERO;
    file_case second = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    workspace_in(directory, folder, path, sizeof(path));

    open_editor(&first);
    save_text(first.dock, original, sizeof(original));
    TB_TEST_EXPECT(tb_dock_keep(first.dock, path, &error));
    TB_TEST_EXPECT_UINT(error.result, ==, TB_GUI_FILE_OK);
    TB_TEST_EXPECT(!read_file(path, written, sizeof(written)));
    /* A change of the program's is not written until the user's is. */
    TB_TEST_REQUIRE(tb_dock_place(first.dock, "inspector", "outliner", TB_DOCK_BOTTOM, 0.4f));
    gui_update(&first.fixture);
    TB_TEST_EXPECT(!read_file(path, written, sizeof(written)));
    gui_click(&first.fixture,
              TB_LITERAL(tb_vec2){info_of(&first, "console").tab_rect.x + 6.0f,
                                  gui_middle(info_of(&first, "console").tab_rect).y});
    TB_TEST_EXPECT(info_of(&first, "console").selected);
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    save_text(first.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(written, ==, text);
    /* Changed by the program and destroyed, it is written a last time. */
    TB_TEST_REQUIRE(tb_dock_close(first.dock, "log"));
    save_text(first.dock, text, sizeof(text));
    close_editor(&first);
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    TB_TEST_EXPECT_STRING(written, ==, text);

    /* The next run: the same panels, arranged as the program does, then
     * as the file says. Its default is the program's. */
    open_editor(&second);
    TB_TEST_EXPECT(tb_dock_keep(second.dock, path, &error));
    TB_TEST_EXPECT_UINT(error.result, ==, TB_GUI_FILE_OK);
    save_text(second.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, written);
    TB_TEST_EXPECT_UINT(info_of(&second, "log").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT(tb_dock_reset(second.dock));
    save_text(second.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, original);
    /* No longer kept: it is written as it is, and then left alone. */
    TB_TEST_EXPECT(tb_dock_keep(second.dock, NULL, NULL));
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    TB_TEST_EXPECT_STRING(written, ==, original);
    TB_TEST_REQUIRE(tb_dock_close(second.dock, "scene"));
    close_editor(&second);
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    TB_TEST_EXPECT_STRING(written, ==, original);

    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(folder)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(directory)), ==, TB_FS_OK);
}

/* A file that is no workspace leaves the program's arrangement, is said
 * to be at fault, and is written over at the user's next change. */
TB_TEST(gui_dock_file, a_kept_file_at_fault_is_reported_and_written_over)
{
    static const char broken[] = "{\"format\": \"badger-workspace\", \"version\": 1, \"root\": 3}";
    char directory[PATH_CAPACITY] = {0};
    char folder[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    char written[TEXT_CAPACITY] = {0};
    char text[TEXT_CAPACITY] = {0};
    char original[TEXT_CAPACITY] = {0};
    tb_gui_file_error error = TB_ZERO;
    file_case made = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    workspace_in(directory, folder, path, sizeof(path));
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(view_of(folder)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view_of(path), broken, sizeof(broken) - 1), ==, TB_FS_OK);

    open_editor(&made);
    save_text(made.dock, original, sizeof(original));
    TB_TEST_EXPECT(tb_dock_keep(made.dock, path, &error));
    TB_TEST_EXPECT_UINT(error.result, ==, TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT_STRING(error.path, ==, "$.root");
    save_text(made.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, original);
    /* The file is as it was until the user changes something. */
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    TB_TEST_EXPECT_STRING(written, ==, broken);
    gui_click(&made.fixture, gui_middle(info_of(&made, "log").close_rect));
    TB_TEST_EXPECT_UINT(info_of(&made, "log").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_REQUIRE(read_file(path, written, sizeof(written)));
    save_text(made.dock, text, sizeof(text));
    TB_TEST_EXPECT_STRING(written, ==, text);
    /* A directory where the file should be cannot be read as one: said,
     * and the dock keeps its arrangement. Nor can it be written over: the
     * user's next change is kept in the dock all the same. */
    TB_TEST_EXPECT(tb_dock_keep(made.dock, folder, &error));
    TB_TEST_EXPECT_UINT(error.result, ==, TB_GUI_FILE_INPUT_FAILED);
    gui_click(&made.fixture, gui_middle(info_of(&made, "console").close_rect));
    TB_TEST_EXPECT_UINT(info_of(&made, "console").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT(tb_dock_keep(made.dock, NULL, NULL));
    close_editor(&made);

    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(folder)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(directory)), ==, TB_FS_OK);
}

/* A program's workspaces are in its own directory of its user's
 * configuration, each a file of its name. */
TB_TEST(gui_dock_file, a_workspaces_path_is_in_the_users_configuration)
{
    const tb_path_style style = tb_fs_native_style();
    char expected[PATH_CAPACITY] = {0};
    char base[PATH_CAPACITY] = {0};
    size_t required = 0;
    char *path = NULL;

    TB_TEST_REQUIRE_UINT(tb_fs_get_location(TB_FS_USER_CONFIG, base, sizeof(base), &required), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(style, view_of(base), view_of("badger"), expected,
                                      sizeof(expected), &required),
                         ==, TB_PATH_OK);
    memcpy(base, expected, sizeof(base));
    TB_TEST_REQUIRE_UINT(tb_path_join(style, view_of(base), view_of("workspaces"), expected,
                                      sizeof(expected), &required),
                         ==, TB_PATH_OK);
    memcpy(base, expected, sizeof(base));
    TB_TEST_REQUIRE_UINT(tb_path_join(style, view_of(base), view_of("level_designer.json"),
                                      expected, sizeof(expected), &required),
                         ==, TB_PATH_OK);
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("badger", "level_designer", NULL, &path), ==,
                        TB_FS_OK);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    TB_TEST_EXPECT_STRING(path, ==, expected);
    tb_str_free(NULL, path);
    /* A name that would leave the directory is refused. */
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("badger", "../settings", NULL, &path), ==,
                        TB_FS_INVALID);
    TB_TEST_EXPECT_POINTER(path, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("a/b", "editor", NULL, &path), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("badger", "", NULL, &path), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("..", "editor", NULL, &path), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_dock_workspace_path("badger", "a:b", NULL, &path), ==, TB_FS_INVALID);
}
