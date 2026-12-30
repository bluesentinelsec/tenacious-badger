/* The graph editor, the benchmark's node graph editor: its graph and its
 * rules without a GUI, and its window built in a GUI without a window and
 * driven by fed events. The library has no node editor; these cases show
 * that a canvas, a paint view and bindings are enough for an application
 * to make one, and that a thousand nodes cost what the window shows. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "graph_editor_ui.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static tb_gui_stats stats_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats;
}

/* A Number node holding a number. */
static uint32_t number_at(graph_model *graph, float number, float x, float y)
{
    const uint32_t id = graph_add(graph, GRAPH_NUMBER, TB_LITERAL(tb_vec2){x, y});

    graph_find(graph, id)->number = number;
    return id;
}

/* ---------------------------------------------------------------------------
 * The graph.
 * ------------------------------------------------------------------------- */

/* Nodes joined output to input come to their arithmetic; a node with an
 * input that is not joined has no value, and neither has what it feeds. */
TB_TEST(demo_graph_model, nodes_are_joined_and_worked_out)
{
    graph_model graph = {0};

    graph_init(&graph);
    const uint32_t two = number_at(&graph, 2.0f, 0.0f, 0.0f);
    const uint32_t three = number_at(&graph, 3.0f, 0.0f, 100.0f);
    const uint32_t sum = graph_add(&graph, GRAPH_ADD, TB_LITERAL(tb_vec2){300.0f, 0.0f});
    const uint32_t product = graph_add(&graph, GRAPH_MULTIPLY, TB_LITERAL(tb_vec2){600.0f, 0.0f});
    const uint32_t negated = graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){900.0f, 0.0f});
    const uint32_t result = graph_add(&graph, GRAPH_RESULT, TB_LITERAL(tb_vec2){1200.0f, 0.0f});

    TB_TEST_EXPECT(graph_connect(&graph, two, sum, 0, NULL));
    TB_TEST_EXPECT(graph_connect(&graph, three, sum, 1, NULL));
    TB_TEST_EXPECT(graph_connect(&graph, sum, product, 0, NULL));
    TB_TEST_EXPECT(graph_connect(&graph, product, negated, 0, NULL));
    TB_TEST_EXPECT(graph_connect(&graph, negated, result, 0, NULL));
    TB_TEST_EXPECT_UINT(graph_link_count(&graph), ==, 5);
    graph_evaluate(&graph);
    TB_TEST_EXPECT(graph_find(&graph, sum)->valued);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, sum)->value, 5.0, 1e-6);
    /* The product's second input is not joined. */
    TB_TEST_EXPECT(!graph_find(&graph, product)->valued);
    TB_TEST_EXPECT(!graph_find(&graph, result)->valued);
    TB_TEST_EXPECT(graph_find(&graph, two)->feeds);
    TB_TEST_EXPECT(!graph_find(&graph, result)->feeds);

    TB_TEST_EXPECT(graph_connect(&graph, three, product, 1, NULL));
    graph_evaluate(&graph);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, product)->value, 15.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, result)->value, -15.0, 1e-6);
    /* An input joined again lets go of what it was joined to. */
    TB_TEST_EXPECT(graph_connect(&graph, two, product, 1, NULL));
    TB_TEST_EXPECT_UINT(graph_link_count(&graph), ==, 6);
    graph_evaluate(&graph);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, result)->value, -10.0, 1e-6);
    TB_TEST_EXPECT_UINT(graph_disconnect(&graph, result, 0), ==, negated);
    TB_TEST_EXPECT_UINT(graph_disconnect(&graph, result, 0), ==, 0);
    TB_TEST_EXPECT_UINT(graph_disconnect(&graph, 999, 0), ==, 0);
    graph_evaluate(&graph);
    TB_TEST_EXPECT(!graph_find(&graph, result)->valued);
    TB_TEST_EXPECT_STRING(graph_kind_name(GRAPH_MULTIPLY), ==, "Multiply");
    TB_TEST_EXPECT_STRING(graph_kind_name(GRAPH_KIND_COUNT), ==, "");
    TB_TEST_EXPECT_UINT(graph_kind_inputs(GRAPH_KIND_COUNT), ==, 0);
    graph_free(&graph);
}

/* A link is refused, with its reason, when it would make a loop, leave a
 * node with no output, or enter an input a node does not have. */
TB_TEST(demo_graph_model, a_link_that_cannot_be_is_refused)
{
    graph_model graph = {0};
    const char *reason = NULL;

    graph_init(&graph);
    const uint32_t first = graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    const uint32_t second = graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){300.0f, 0.0f});
    const uint32_t third = graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){600.0f, 0.0f});
    const uint32_t result = graph_add(&graph, GRAPH_RESULT, TB_LITERAL(tb_vec2){900.0f, 0.0f});

    TB_TEST_REQUIRE(graph_connect(&graph, first, second, 0, &reason));
    TB_TEST_REQUIRE(graph_connect(&graph, second, third, 0, &reason));
    TB_TEST_EXPECT(!graph_connect(&graph, third, first, 0, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "That link would make a loop.");
    TB_TEST_EXPECT(!graph_connect(&graph, first, first, 0, &reason));
    TB_TEST_EXPECT(!graph_connect(&graph, result, first, 0, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A result has no output.");
    TB_TEST_EXPECT(!graph_connect(&graph, first, second, 1, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "That node has no such input.");
    TB_TEST_EXPECT(!graph_connect(&graph, first, 999, 0, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "That node is gone.");
    TB_TEST_EXPECT(!graph_connect(&graph, 0, first, 0, NULL));
    TB_TEST_EXPECT_UINT(graph_link_count(&graph), ==, 2);
    graph_free(&graph);
}

/* A chain of twenty thousand nodes is checked for loops and worked out
 * without a call for each: neither walks by recursion. */
TB_TEST(demo_graph_model, a_long_chain_is_walked_without_recursion)
{
    enum
    {
        LENGTH = 20000
    };
    graph_model graph = {0};

    graph_init(&graph);
    uint32_t before = number_at(&graph, 1.0f, 0.0f, 0.0f);
    const uint32_t first = before;
    for (size_t index = 0; index < LENGTH; index++)
    {
        const uint32_t next =
            graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){(float)index, 0.0f});
        graph_find(&graph, next)->inputs[0] = before;
        before = next;
    }
    graph_evaluate(&graph);
    TB_TEST_EXPECT(graph_find(&graph, before)->valued);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, before)->value, 1.0, 1e-6);
    /* The end cannot feed the node after the beginning. */
    TB_TEST_EXPECT(!graph_connect(&graph, before, first + 1, 0, NULL));
    graph_free(&graph);
}

/* What is at a point: the node on top, its ports, and nothing. */
TB_TEST(demo_graph_model, a_point_finds_the_node_and_the_port_under_it)
{
    graph_model graph = {0};
    uint32_t node = 0;
    size_t input = 9;

    graph_init(&graph);
    const uint32_t under = graph_add(&graph, GRAPH_ADD, TB_LITERAL(tb_vec2){100.0f, 100.0f});
    const uint32_t over = graph_add(&graph, GRAPH_RESULT, TB_LITERAL(tb_vec2){160.0f, 120.0f});
    const tb_canvas_rect rect = graph_node_rect(graph_find(&graph, under));

    TB_TEST_EXPECT_FLOAT_NEAR(rect.width, GRAPH_NODE_WIDTH, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.height,
                              GRAPH_NODE_HEADING + 2.0f * GRAPH_NODE_ROW + GRAPH_NODE_FOOT, 1e-6);
    TB_TEST_EXPECT_UINT(graph_node_at(&graph, TB_LITERAL(tb_vec2){110.0f, 110.0f}), ==, under);
    /* Where they overlap, the one added last is on top. */
    TB_TEST_EXPECT_UINT(graph_node_at(&graph, TB_LITERAL(tb_vec2){200.0f, 130.0f}), ==, over);
    TB_TEST_EXPECT_UINT(graph_node_at(&graph, TB_LITERAL(tb_vec2){0.0f, 0.0f}), ==, 0);

    const tb_vec2 second = graph_input_place(graph_find(&graph, under), 1);
    TB_TEST_EXPECT(graph_input_at(&graph, TB_LITERAL(tb_vec2){second.x + 3.0f, second.y - 3.0f},
                                  &node, &input));
    TB_TEST_EXPECT_UINT(node, ==, under);
    TB_TEST_EXPECT_UINT(input, ==, 1);
    TB_TEST_EXPECT(
        !graph_input_at(&graph, TB_LITERAL(tb_vec2){second.x - 40.0f, second.y}, &node, &input));
    const tb_vec2 output = graph_output_place(graph_find(&graph, under));
    TB_TEST_EXPECT_UINT(graph_output_at(&graph, output), ==, under);
    /* A result has no output to find. */
    TB_TEST_EXPECT_UINT(graph_output_at(&graph, graph_output_place(graph_find(&graph, over))), ==,
                        0);
    const tb_canvas_rect bounds = graph_bounds(&graph);
    TB_TEST_EXPECT_FLOAT_NEAR(bounds.x, 100.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(bounds.width, 60.0f + GRAPH_NODE_WIDTH, 1e-4);
    graph_free(&graph);
}

/* Nodes are selected one by one, by a rectangle and all at once; the
 * selected move together; and removed, they take their links with them. */
TB_TEST(demo_graph_model, the_selected_nodes_are_moved_and_removed)
{
    graph_model graph = {0};

    graph_init(&graph);
    const uint32_t a = number_at(&graph, 4.0f, 0.0f, 0.0f);
    const uint32_t b = graph_add(&graph, GRAPH_NEGATE, TB_LITERAL(tb_vec2){300.0f, 0.0f});
    const uint32_t c = graph_add(&graph, GRAPH_RESULT, TB_LITERAL(tb_vec2){600.0f, 0.0f});
    TB_TEST_REQUIRE(graph_connect(&graph, a, b, 0, NULL));
    TB_TEST_REQUIRE(graph_connect(&graph, b, c, 0, NULL));

    TB_TEST_EXPECT_UINT(graph_selected_one(&graph), ==, 0);
    graph_select_only(&graph, b);
    TB_TEST_EXPECT_UINT(graph_selected_one(&graph), ==, b);
    graph_select(&graph, c, true);
    TB_TEST_EXPECT_UINT(graph_selected_count(&graph), ==, 2);
    /* Several selected are not one. */
    TB_TEST_EXPECT_UINT(graph_selected_one(&graph), ==, 0);
    graph_move_selected(&graph, TB_LITERAL(tb_vec2){10.0f, -5.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, a)->position.x, 0.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, b)->position.x, 310.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&graph, c)->position.y, -5.0, 1e-6);

    /* A rectangle selects what it touches, in place of the selection or
     * beside it. */
    TB_TEST_EXPECT_UINT(
        graph_select_in(&graph, TB_LITERAL(tb_canvas_rect){-10.0f, -10.0f, 50.0f, 50.0f}, false),
        ==, 1);
    TB_TEST_EXPECT(graph_find(&graph, a)->selected);
    TB_TEST_EXPECT_UINT(
        graph_select_in(&graph, TB_LITERAL(tb_canvas_rect){590.0f, -10.0f, 50.0f, 50.0f}, true), ==,
        2);
    graph_select_all(&graph, true);
    TB_TEST_EXPECT_UINT(graph_selected_count(&graph), ==, 3);

    graph_select_only(&graph, b);
    TB_TEST_EXPECT_UINT(graph_remove_selected(&graph), ==, 1);
    TB_TEST_EXPECT_UINT(graph.count, ==, 2);
    TB_TEST_EXPECT_POINTER(graph_find(&graph, b), ==, NULL);
    /* The result was joined to it, and is joined to nothing now. */
    TB_TEST_EXPECT_UINT(graph_find(&graph, c)->inputs[0], ==, 0);
    TB_TEST_EXPECT_UINT(graph_link_count(&graph), ==, 0);
    TB_TEST_EXPECT_UINT(graph_remove_selected(&graph), ==, 0);
    /* An id is never given twice. */
    TB_TEST_EXPECT_UINT(graph_add(&graph, GRAPH_ADD, TB_LITERAL(tb_vec2){0.0f, 0.0f}), >, c);
    graph_free(&graph);
}

/* What is copied is pasted as new nodes, with the links among them and
 * without the links to what was left out; each paste lands further on. */
TB_TEST(demo_graph_model, nodes_are_copied_and_pasted_with_their_links)
{
    graph_model graph = {0};

    graph_init(&graph);
    TB_TEST_EXPECT_UINT(graph_copy(&graph), ==, 0);
    TB_TEST_EXPECT_UINT(graph_paste(&graph, TB_LITERAL(tb_vec2){0.0f, 0.0f}), ==, 0);
    const uint32_t outside = number_at(&graph, 7.0f, 0.0f, 0.0f);
    const uint32_t inside = number_at(&graph, 2.0f, 0.0f, 100.0f);
    const uint32_t sum = graph_add(&graph, GRAPH_ADD, TB_LITERAL(tb_vec2){300.0f, 50.0f});
    TB_TEST_REQUIRE(graph_connect(&graph, outside, sum, 0, NULL));
    TB_TEST_REQUIRE(graph_connect(&graph, inside, sum, 1, NULL));
    graph_select(&graph, inside, true);
    graph_select(&graph, sum, true);
    TB_TEST_EXPECT_UINT(graph_copy(&graph), ==, 2);

    const tb_vec2 place = graph_paste_place(&graph);
    TB_TEST_EXPECT_FLOAT_NEAR(place.x, 24.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(place.y, 74.0, 1e-6);
    TB_TEST_EXPECT_UINT(graph_paste(&graph, place), ==, 2);
    TB_TEST_EXPECT_UINT(graph.count, ==, 5);
    /* The pasted are the selection. */
    TB_TEST_EXPECT_UINT(graph_selected_count(&graph), ==, 2);
    TB_TEST_EXPECT(!graph_find(&graph, sum)->selected);
    const graph_node *const pasted_number = &graph.nodes[3];
    const graph_node *const pasted_sum = &graph.nodes[4];
    TB_TEST_EXPECT(pasted_number->selected && pasted_sum->selected);
    TB_TEST_EXPECT_FLOAT_NEAR(pasted_number->number, 2.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(pasted_number->position.x, 24.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(pasted_sum->position.x, 324.0, 1e-6);
    TB_TEST_EXPECT_UINT(pasted_sum->inputs[0], ==, 0);
    TB_TEST_EXPECT_UINT(pasted_sum->inputs[1], ==, pasted_number->id);
    TB_TEST_EXPECT_UINT(graph_link_count(&graph), ==, 3);
    /* Again, further along. */
    TB_TEST_EXPECT_FLOAT_NEAR(graph_paste_place(&graph).x, 48.0, 1e-6);
    TB_TEST_EXPECT_UINT(graph_paste(&graph, graph_paste_place(&graph)), ==, 2);
    TB_TEST_EXPECT_UINT(graph.count, ==, 7);
    graph_free(&graph);
}

/* A group frames its nodes wherever they go, is found by its heading, and
 * is gone when no node is left in it. */
TB_TEST(demo_graph_model, a_group_frames_its_nodes)
{
    graph_model graph = {0};
    tb_canvas_rect rect = {0};

    graph_init(&graph);
    TB_TEST_EXPECT_UINT(graph_group_selected(&graph, "Empty"), ==, 0);
    const uint32_t a = number_at(&graph, 1.0f, 100.0f, 100.0f);
    const uint32_t b = number_at(&graph, 2.0f, 400.0f, 200.0f);
    const uint32_t c = number_at(&graph, 3.0f, 900.0f, 900.0f);
    graph_select(&graph, a, true);
    graph_select(&graph, b, true);
    const uint32_t group = graph_group_selected(&graph, "Inputs");
    TB_TEST_REQUIRE_UINT(group, !=, 0);
    TB_TEST_EXPECT_UINT(graph.group_count, ==, 1);
    TB_TEST_EXPECT_STRING(graph.groups[0].title, ==, "Inputs");
    TB_TEST_REQUIRE(graph_group_rect(&graph, group, &rect));
    TB_TEST_EXPECT_FLOAT_NEAR(rect.x, 100.0f - GRAPH_GROUP_MARGIN, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.y, 100.0f - GRAPH_GROUP_MARGIN - GRAPH_GROUP_HEADING, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.width, 300.0f + GRAPH_NODE_WIDTH + GRAPH_GROUP_MARGIN * 2.0f,
                              1e-3);
    TB_TEST_EXPECT_UINT(graph_group_at(&graph, TB_LITERAL(tb_vec2){rect.x + 20.0f, rect.y + 10.0f}),
                        ==, group);
    TB_TEST_EXPECT_UINT(graph_group_at(&graph, TB_LITERAL(tb_vec2){rect.x + 20.0f, rect.y + 60.0f}),
                        ==, 0);

    /* Its heading selects its nodes, which move as one; its frame follows. */
    graph_select_all(&graph, false);
    TB_TEST_EXPECT_UINT(graph_select_group(&graph, group, false), ==, 2);
    TB_TEST_EXPECT(!graph_find(&graph, c)->selected);
    graph_move_selected(&graph, TB_LITERAL(tb_vec2){50.0f, 0.0f});
    TB_TEST_REQUIRE(graph_group_rect(&graph, group, &rect));
    TB_TEST_EXPECT_FLOAT_NEAR(rect.x, 150.0f - GRAPH_GROUP_MARGIN, 1e-4);

    /* A node grouped again leaves its group; the last to leave ends it. */
    graph_select_only(&graph, a);
    const uint32_t other = graph_group_selected(&graph, "Alone");
    TB_TEST_EXPECT_UINT(graph.group_count, ==, 2);
    TB_TEST_EXPECT_UINT(graph_find(&graph, a)->group, ==, other);
    graph_select_only(&graph, b);
    TB_TEST_EXPECT_UINT(graph_ungroup_selected(&graph), ==, 1);
    TB_TEST_EXPECT_UINT(graph.group_count, ==, 1);
    TB_TEST_EXPECT(!graph_group_rect(&graph, group, &rect));
    TB_TEST_EXPECT_UINT(graph_ungroup_selected(&graph), ==, 0);
    graph_select_only(&graph, a);
    TB_TEST_EXPECT_UINT(graph_remove_selected(&graph), ==, 1);
    TB_TEST_EXPECT_UINT(graph.group_count, ==, 0);
    graph_free(&graph);
}

/* A generated graph has the nodes asked for, the same for a seed, in
 * chains whose results all have values. */
TB_TEST(demo_graph_model, a_generated_graph_is_whole_and_the_same_for_a_seed)
{
    graph_model first = {0};
    graph_model second = {0};
    size_t results = 0;

    graph_init(&first);
    graph_init(&second);
    graph_generate(&first, 1000, 5);
    graph_generate(&second, 1000, 5);
    TB_TEST_REQUIRE_UINT(first.count, ==, 1000);
    graph_evaluate(&first);
    for (size_t index = 0; index < first.count; index++)
    {
        const graph_node *const node = &first.nodes[index];

        TB_TEST_EXPECT_INT(node->kind, ==, second.nodes[index].kind);
        TB_TEST_EXPECT_FLOAT_NEAR(node->number, second.nodes[index].number, 1e-6);
        if (node->kind == GRAPH_RESULT)
        {
            results++;
            TB_TEST_EXPECT(node->valued);
        }
    }
    TB_TEST_EXPECT_UINT(results, >, 50);
    TB_TEST_EXPECT_UINT(graph_link_count(&first), >, 800);
    graph_free(&first);
    graph_free(&second);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

/* The window the cases open: wide enough for the canvas beside the panel. */
#define WINDOW_WIDTH 1400
#define WINDOW_HEIGHT 800

/* A graph of nodes the cases place themselves. */
static void open_empty(gui_fixture *fixture, graph_editor *editor)
{
    gui_fixture_open(fixture, 1.0f);
    gui_resize(fixture, WINDOW_WIDTH, WINDOW_HEIGHT, 1.0f);
    graph_editor_open(editor, fixture->gui, 0);
    gui_update(fixture);
}

/* Press the left button at a point of the graph, and let it go at another. */
static void drag(gui_fixture *fixture, const graph_editor *editor, tb_vec2 from, tb_vec2 to)
{
    const tb_vec2 begin = graph_editor_place(editor, from);
    const tb_vec2 middle = graph_editor_place(
        editor, TB_LITERAL(tb_vec2){(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f});
    const tb_vec2 end = graph_editor_place(editor, to);

    gui_move(fixture, begin.x, begin.y);
    gui_press(fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(fixture, middle.x, middle.y);
    gui_move(fixture, end.x, end.y);
    gui_release(fixture, TB_MOUSE_BUTTON_LEFT);
}

/* Of a thousand nodes, those in view are painted and the rest are not:
 * the commands a frame builds follow the window, not the graph. Framed
 * whole, every node is painted, as its shape alone. At rest the window
 * allocates nothing. */
TB_TEST(demo_graph_editor, a_thousand_nodes_are_painted_only_where_seen)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, WINDOW_WIDTH, WINDOW_HEIGHT, 1.0f);
    graph_editor_open(&editor, fixture.gui, 1000);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 1000);
    TB_TEST_EXPECT_UINT(editor.painted_nodes, >, 0);
    TB_TEST_EXPECT_UINT(editor.painted_nodes, <, 80);
    TB_TEST_EXPECT_UINT(editor.painted_links, <, 120);
    const size_t near_commands = stats_of(&fixture).commands;
    TB_TEST_EXPECT_UINT(near_commands, <, 1500);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, <, 60);

    const size_t made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 10; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);

    graph_editor_frame_all(&editor);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(editor.view.zoom, <, 0.35f);
    TB_TEST_EXPECT_UINT(editor.painted_nodes, ==, 1000);
    TB_TEST_EXPECT(tb_str_find(tb_widget_text(editor.status).bytes, 0, TB_STR_END, "1000 nodes") !=
                   TB_STR_NOT_FOUND);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* A node pressed is selected, shown in the inspector, and follows the
 * mouse by what the mouse moved in the graph, whatever the zoom. */
TB_TEST(demo_graph_editor, a_node_is_selected_and_dragged)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    const uint32_t first =
        graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){40.0f, 40.0f});
    const uint32_t second =
        graph_editor_add(&editor, GRAPH_NEGATE, TB_LITERAL(tb_vec2){40.0f, 200.0f});
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(graph_selected_one(&editor.graph), ==, second);

    drag(&fixture, &editor, TB_LITERAL(tb_vec2){60.0f, 50.0f}, TB_LITERAL(tb_vec2){160.0f, 80.0f});
    TB_TEST_EXPECT_UINT(graph_selected_one(&editor.graph), ==, first);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, first)->position.x, 140.0, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, first)->position.y, 70.0, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, second)->position.x, 40.0, 0.01);
    TB_TEST_EXPECT_UINT(editor.shown, ==, first);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(editor.inspector), ==, 4);
    TB_TEST_EXPECT_INT(editor.drag, ==, GRAPH_DRAG_NONE);

    /* Zoomed out by the wheel, the same drag in the graph moves it as far. */
    const tb_vec2 over = graph_editor_place(&editor, TB_LITERAL(tb_vec2){150.0f, 80.0f});
    gui_move(&fixture, over.x, over.y);
    gui_wheel(&fixture, -3.0f);
    TB_TEST_EXPECT_FLOAT(editor.view.zoom, <, 0.7f);
    drag(&fixture, &editor, TB_LITERAL(tb_vec2){150.0f, 80.0f},
         TB_LITERAL(tb_vec2){350.0f, 180.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, first)->position.x, 340.0, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, first)->position.y, 170.0, 0.05);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* A link dragged from an output to an input joins them, and the graph is
 * worked out again; dragged off an input, it lets go; a link that would
 * make a loop is refused, and the window says why. */
TB_TEST(demo_graph_editor, ports_are_joined_by_dragging_between_them)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    const uint32_t number =
        graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    const uint32_t negate =
        graph_editor_add(&editor, GRAPH_NEGATE, TB_LITERAL(tb_vec2){240.0f, 0.0f});
    const uint32_t result =
        graph_editor_add(&editor, GRAPH_RESULT, TB_LITERAL(tb_vec2){480.0f, 0.0f});
    graph_find(&editor.graph, number)->number = 6.0f;
    editor.graph.stale = true;
    gui_update(&fixture);

    drag(&fixture, &editor, graph_output_place(graph_find(&editor.graph, number)),
         graph_input_place(graph_find(&editor.graph, negate), 0));
    TB_TEST_EXPECT_UINT(graph_find(&editor.graph, negate)->inputs[0], ==, number);
    /* Let go over a node's body, the link takes its first free input. */
    const tb_canvas_rect body = graph_node_rect(graph_find(&editor.graph, result));
    drag(&fixture, &editor, graph_output_place(graph_find(&editor.graph, negate)),
         TB_LITERAL(tb_vec2){body.x + body.width * 0.5f, body.y + body.height - 6.0f});
    TB_TEST_EXPECT_UINT(graph_find(&editor.graph, result)->inputs[0], ==, negate);
    TB_TEST_EXPECT(graph_find(&editor.graph, result)->valued);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, result)->value, -6.0, 1e-6);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(editor.message), TB_TEXT("Joined.")));

    /* Back to the number: a loop. */
    const uint32_t again =
        graph_editor_add(&editor, GRAPH_NEGATE, TB_LITERAL(tb_vec2){240.0f, 160.0f});
    TB_TEST_REQUIRE(graph_connect(&editor.graph, negate, again, 0, NULL));
    drag(&fixture, &editor, graph_output_place(graph_find(&editor.graph, again)),
         graph_input_place(graph_find(&editor.graph, negate), 0));
    TB_TEST_EXPECT_UINT(graph_find(&editor.graph, negate)->inputs[0], ==, number);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(editor.message), TB_TEXT("That link would make a loop.")));

    /* Dragged off the result's input and let go over nothing, the link is
     * gone; while it is dragged, it is drawn from where it came. */
    const tb_vec2 input =
        graph_editor_place(&editor, graph_input_place(graph_find(&editor.graph, result), 0));
    gui_move(&fixture, input.x, input.y);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_INT(editor.drag, ==, GRAPH_DRAG_LINK);
    TB_TEST_EXPECT_UINT(editor.link_from, ==, negate);
    gui_move(&fixture, input.x + 30.0f, input.y + 200.0f);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(graph_find(&editor.graph, result)->inputs[0], ==, 0);
    TB_TEST_EXPECT(!graph_find(&editor.graph, result)->valued);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* A band dragged over nothing selects what it touches; the keys copy,
 * paste, group and delete the selection. */
TB_TEST(demo_graph_editor, a_band_selects_and_the_keys_edit_the_selection)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    (void)graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    (void)graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){0.0f, 100.0f});
    const uint32_t apart =
        graph_editor_add(&editor, GRAPH_RESULT, TB_LITERAL(tb_vec2){400.0f, 300.0f});
    gui_update(&fixture);

    drag(&fixture, &editor, TB_LITERAL(tb_vec2){-30.0f, -30.0f},
         TB_LITERAL(tb_vec2){100.0f, 130.0f});
    TB_TEST_EXPECT_UINT(graph_selected_count(&editor.graph), ==, 2);
    TB_TEST_EXPECT(!graph_find(&editor.graph, apart)->selected);
    /* Several are selected: the inspector shows none. */
    TB_TEST_EXPECT_UINT(editor.shown, ==, 0);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(editor.inspector), ==, 0);

    gui_key(&fixture, TB_KEY_G, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(editor.graph.group_count, ==, 1);
    gui_key(&fixture, TB_KEY_C, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 5);
    TB_TEST_EXPECT_UINT(graph_selected_count(&editor.graph), ==, 2);
    gui_key(&fixture, TB_KEY_D, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 7);
    gui_key(&fixture, TB_KEY_DELETE, 0);
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 5);
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(graph_selected_count(&editor.graph), ==, 5);
    gui_key(&fixture, TB_KEY_G, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT_UINT(editor.graph.group_count, ==, 0);

    /* A group's heading drags its nodes. */
    tb_canvas_rect frame = {0};
    graph_select_only(&editor.graph, apart);
    const uint32_t group = graph_editor_group(&editor);
    TB_TEST_REQUIRE(graph_group_rect(&editor.graph, group, &frame));
    graph_select_all(&editor.graph, false);
    gui_update(&fixture);
    drag(&fixture, &editor, TB_LITERAL(tb_vec2){frame.x + 30.0f, frame.y + 10.0f},
         TB_LITERAL(tb_vec2){frame.x + 10.0f, frame.y - 40.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, apart)->position.x, 380.0, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, apart)->position.y, 250.0, 0.01);
    /* A press on nothing selects nothing. */
    drag(&fixture, &editor, TB_LITERAL(tb_vec2){20.0f, 520.0f}, TB_LITERAL(tb_vec2){30.0f, 530.0f});
    TB_TEST_EXPECT_UINT(graph_selected_count(&editor.graph), ==, 0);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* The wheel zooms about the mouse, so that what is under it stays under
 * it; the middle button drags the view. */
TB_TEST(demo_graph_editor, the_view_is_zoomed_about_the_mouse_and_panned)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    (void)graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    const tb_canvas_rect canvas = tb_widget_rect(editor.canvas);
    const tb_vec2 mouse = {canvas.x + 300.0f, canvas.y + 200.0f};
    gui_move(&fixture, mouse.x, mouse.y);
    const tb_vec2 under = tb_paint_view_point(&editor.view, canvas, mouse);

    gui_wheel(&fixture, 2.0f);
    TB_TEST_EXPECT_FLOAT(editor.view.zoom, >, 1.2f);
    const tb_vec2 still = tb_paint_view_point(&editor.view, canvas, mouse);
    TB_TEST_EXPECT_FLOAT_NEAR(still.x, under.x, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(still.y, under.y, 0.01);
    /* It stops at its most and its least. */
    gui_wheel(&fixture, 60.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.view.zoom, 3.0, 1e-4);
    gui_wheel(&fixture, -200.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.view.zoom, 0.05, 1e-4);

    const tb_vec2 origin = editor.view.origin;
    const float zoom = editor.view.zoom;
    gui_press(&fixture, TB_MOUSE_BUTTON_MIDDLE);
    TB_TEST_EXPECT_INT(editor.drag, ==, GRAPH_DRAG_PAN);
    gui_move(&fixture, mouse.x + 40.0f, mouse.y - 20.0f);
    gui_release(&fixture, TB_MOUSE_BUTTON_MIDDLE);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.view.origin.x, origin.x - 40.0f / zoom, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.view.origin.y, origin.y + 20.0f / zoom, 0.01);
    TB_TEST_EXPECT_INT(editor.drag, ==, GRAPH_DRAG_NONE);

    /* F frames the graph: its one node is in the middle, at no more than
     * its own size. */
    TB_TEST_REQUIRE(tb_widget_focus(editor.canvas));
    gui_key(&fixture, TB_KEY_F, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.view.zoom, 1.0, 1e-4);
    const tb_vec2 middle = graph_editor_place(
        &editor, TB_LITERAL(tb_vec2){GRAPH_NODE_WIDTH * 0.5f,
                                     graph_node_rect(&editor.graph.nodes[0]).height * 0.5f});
    TB_TEST_EXPECT_FLOAT_NEAR(middle.x, canvas.x + canvas.width * 0.5f, 0.5);
    TB_TEST_EXPECT_FLOAT_NEAR(middle.y, canvas.y + canvas.height * 0.5f, 0.5);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* A right click opens the menu, whose items add a node where it was
 * clicked and act on the node under it. */
TB_TEST(demo_graph_editor, the_context_menu_adds_a_node_where_it_was_asked_for)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    const tb_vec2 asked = {220.0f, 140.0f};
    const tb_vec2 at = graph_editor_place(&editor, asked);
    gui_move(&fixture, at.x, at.y);
    gui_press(&fixture, TB_MOUSE_BUTTON_RIGHT);
    gui_release(&fixture, TB_MOUSE_BUTTON_RIGHT);
    TB_TEST_EXPECT(tb_widget_equal(stats_of(&fixture).popup, editor.menu));
    /* Its second item: Add Add. */
    TB_TEST_REQUIRE(tb_menu_invoke(editor.menu, GRAPH_ADD));
    gui_update(&fixture);
    TB_TEST_REQUIRE_UINT(editor.graph.count, ==, 1);
    TB_TEST_EXPECT_INT(editor.graph.nodes[0].kind, ==, GRAPH_ADD);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.graph.nodes[0].position.x, asked.x, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(editor.graph.nodes[0].position.y, asked.y, 0.01);

    /* On a node that is not selected, it selects it, and Delete removes it. */
    graph_select_all(&editor.graph, false);
    const tb_vec2 on =
        graph_editor_place(&editor, TB_LITERAL(tb_vec2){asked.x + 20.0f, asked.y + 10.0f});
    gui_move(&fixture, on.x, on.y);
    gui_press(&fixture, TB_MOUSE_BUTTON_RIGHT);
    gui_release(&fixture, TB_MOUSE_BUTTON_RIGHT);
    TB_TEST_EXPECT_UINT(graph_selected_count(&editor.graph), ==, 1);
    /* After the five kinds and a separator: Copy, Paste here, Delete. */
    TB_TEST_REQUIRE(tb_menu_invoke(editor.menu, GRAPH_KIND_COUNT + 1));
    TB_TEST_REQUIRE(tb_menu_invoke(editor.menu, GRAPH_KIND_COUNT + 3));
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 0);
    TB_TEST_REQUIRE(tb_menu_invoke(editor.menu, GRAPH_KIND_COUNT + 2));
    TB_TEST_EXPECT_UINT(editor.graph.count, ==, 1);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}

/* The inspector edits the one node selected: a number typed in it changes
 * what the graph comes to, and a title is renamed. */
TB_TEST(demo_graph_editor, the_inspector_edits_the_selected_node)
{
    gui_fixture fixture = {0};
    graph_editor editor = TB_ZERO;

    open_empty(&fixture, &editor);
    const uint32_t number =
        graph_editor_add(&editor, GRAPH_NUMBER, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    const uint32_t result =
        graph_editor_add(&editor, GRAPH_RESULT, TB_LITERAL(tb_vec2){240.0f, 0.0f});
    TB_TEST_REQUIRE(graph_connect(&editor.graph, number, result, 0, NULL));
    graph_select_only(&editor.graph, number);
    gui_update(&fixture);
    drag(&fixture, &editor, TB_LITERAL(tb_vec2){20.0f, 10.0f}, TB_LITERAL(tb_vec2){20.0f, 10.0f});
    TB_TEST_REQUIRE_UINT(editor.shown, ==, number);
    TB_TEST_REQUIRE_UINT(tb_inspector_row_count(editor.inspector), ==, 4);

    /* Its third row is the number. */
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(editor.inspector, 2)));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "42");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, number)->number, 42.0, 1e-6);
    TB_TEST_EXPECT(graph_find(&editor.graph, result)->valued);
    TB_TEST_EXPECT_FLOAT_NEAR(graph_find(&editor.graph, result)->value, 42.0, 1e-6);

    /* Its first is the title. */
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(editor.inspector, 0)));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "Answer");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(graph_find(&editor.graph, number)->title, ==, "Answer");

    /* The node deleted, the inspector shows nothing. */
    TB_TEST_REQUIRE(tb_widget_focus(editor.canvas));
    gui_key(&fixture, TB_KEY_DELETE, 0);
    TB_TEST_EXPECT_UINT(editor.shown, ==, 0);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(editor.inspector), ==, 0);
    graph_editor_close(&editor);
    gui_fixture_close(&fixture);
}
