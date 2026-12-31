/* What a tool's panel of properties is made of: expanders that fold,
 * vector fields, colors as hue, saturation and value and as text, the
 * color picker and its button, and the inspector: rows built from a table
 * of fields, an object read and written through them, edits kept in a
 * history, and a widget's own properties shown the same way. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/history.h"
#include "badger/memory.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static tb_gui_stats stats_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats;
}

static void count_event(const tb_gui_event *event, void *user)
{
    int32_t *const count = (int32_t *)user;

    (void)event;
    (*count)++;
}

/* ---------------------------------------------------------------------------
 * Expanders.
 * ------------------------------------------------------------------------- */

/* An expander shows what is in its content while it is open, and takes
 * only its heading's room while it is not; the mouse on its heading and
 * the keys fold and unfold it. */
TB_TEST(gui_inspect, an_expander_shows_and_hides_what_is_under_its_heading)
{
    gui_fixture fixture = {0};
    int32_t folds = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget expander =
        tb_expander(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_expander_desc, .text = "Transform",
                                                           .command = count_event, .user = &folds));
    TB_TEST_REQUIRE(
        tb_grid(expander, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    const tb_widget content = tb_expander_content(expander);
    const tb_widget box = gui_box(content, 80.0f, 50.0f);
    TB_TEST_REQUIRE(tb_grid(box, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_expander_open(expander));
    const float open_height = tb_widget_rect(expander).height;
    const float heading = tb_widget_rect(box).y - tb_widget_rect(expander).y;
    TB_TEST_EXPECT_FLOAT(heading, >, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(open_height, heading + 50.0f, 1e-3);
    /* What is in it starts right of its edge, under the heading. */
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(box).x, >, tb_widget_rect(expander).x);

    /* A click on its heading folds it: its content takes no room. */
    gui_click(&fixture, TB_LITERAL(tb_vec2){tb_widget_rect(expander).x + 20.0f,
                                            tb_widget_rect(expander).y + heading * 0.5f});
    TB_TEST_EXPECT(!tb_expander_open(expander));
    TB_TEST_EXPECT_INT(folds, ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(expander).height, heading, 1e-3);
    TB_TEST_EXPECT(!tb_widget_visible(content));
    /* The keys, with the focus: Right unfolds, Left folds, Space turns. */
    TB_TEST_REQUIRE(tb_widget_focus(expander));
    gui_key(&fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT(tb_expander_open(expander));
    gui_key(&fixture, TB_KEY_LEFT, 0);
    TB_TEST_EXPECT(!tb_expander_open(expander));
    gui_key(&fixture, TB_KEY_SPACE, 0);
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(!tb_expander_open(expander));
    TB_TEST_EXPECT_INT(folds, ==, 5);
    /* A click below its heading, on what is in it, folds nothing. */
    gui_key(&fixture, TB_KEY_SPACE, 0);
    gui_click(&fixture, gui_middle(tb_widget_rect(box)));
    TB_TEST_EXPECT(tb_expander_open(expander));

    /* By the program, without its command; and by name. */
    TB_TEST_EXPECT(tb_expander_set_open(expander, false));
    TB_TEST_EXPECT_INT(folds, ==, 6);
    const tb_gui_value open = tb_gui_bool(true);
    TB_TEST_EXPECT(tb_widget_set(expander, "open", &open));
    TB_TEST_EXPECT(tb_expander_open(expander));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(expander), TB_TEXT("Transform")));
    /* Another kind is no expander. */
    TB_TEST_EXPECT(!tb_expander_open(box));
    TB_TEST_EXPECT(!tb_expander_set_open(box, true));
    TB_TEST_EXPECT(!tb_widget_alive(tb_expander_content(box)));
    TB_TEST_EXPECT(!tb_widget_alive(tb_expander(TB_WIDGET_NONE, NULL)));
    /* Made folded, it starts so. */
    const tb_widget folded =
        tb_expander(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_expander_desc, .closed = true));
    TB_TEST_EXPECT(!tb_expander_open(folded));
    TB_TEST_EXPECT(!tb_widget_visible(tb_expander_content(folded)));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Vector fields.
 * ------------------------------------------------------------------------- */

/* A vector field is as many numbers as it is asked for, read and set
 * together, and says when the user changes one. */
TB_TEST(gui_inspect, a_vector_field_is_numbers_edited_together)
{
    gui_fixture fixture = {0};
    int32_t changes = 0;
    float values[TB_VECTOR_MOST] = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget vector = tb_vector(
        tb_gui_root(fixture.gui),
        TB_TEMPORARY(tb_vector_desc, .values = TB_TEMPORARY_ARRAY(float, 1.0f, 2.0f, 3.0f),
                     .increment = 0.5f, .command = count_event, .user = &changes));
    TB_TEST_REQUIRE(tb_grid(vector, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(tb_vector_get(vector, values), ==, 3);
    TB_TEST_EXPECT_FLOAT(values[0], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(values[2], ==, 3.0f);
    /* Three labels and three fields. */
    TB_TEST_EXPECT_UINT(tb_widget_child_count(vector), ==, 6);

    /* Set by the program: no event. */
    TB_TEST_EXPECT(tb_vector_set(vector, TB_TEMPORARY_ARRAY(float, 4.0f, 5.0f, 6.0f, 7.0f), 4));
    TB_TEST_EXPECT_INT(tb_vector_get(vector, values), ==, 3);
    TB_TEST_EXPECT_FLOAT(values[1], ==, 5.0f);
    TB_TEST_EXPECT_INT(changes, ==, 0);

    /* Its second number stepped by the Up key, with the focus in it. */
    tb_widget field = tb_widget_first_child(vector);
    for (int32_t skip = 0; skip < 3; skip++)
    {
        field = tb_widget_next_sibling(field);
    }
    TB_TEST_REQUIRE(tb_widget_class_of(field) == tb_spinbox_class());
    TB_TEST_REQUIRE(tb_widget_focus(field));
    gui_key(&fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_INT(tb_vector_get(vector, values), ==, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(values[1], 5.5f, 1e-4);
    TB_TEST_EXPECT_INT(changes, ==, 1);

    /* Two, four, and names of its own; kept within its range. */
    const tb_widget pair = tb_vector(
        tb_gui_root(fixture.gui), TB_TEMPORARY(tb_vector_desc, .count = 2,
                                               .labels = TB_TEMPORARY_ARRAY(const char *, "W", ""),
                                               .from = 0.0f, .to = 10.0f));
    TB_TEST_EXPECT_INT(tb_vector_get(pair, values), ==, 2);
    TB_TEST_EXPECT_UINT(tb_widget_child_count(pair), ==, 3);
    TB_TEST_EXPECT(tb_vector_set(pair, TB_TEMPORARY_ARRAY(float, 50.0f, -3.0f), 2));
    TB_TEST_EXPECT_INT(tb_vector_get(pair, values), ==, 2);
    TB_TEST_EXPECT_FLOAT(values[0], ==, 10.0f);
    TB_TEST_EXPECT_FLOAT(values[1], ==, 0.0f);
    const tb_widget four =
        tb_vector(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_vector_desc, .count = 9));
    TB_TEST_EXPECT_INT(tb_vector_get(four, values), ==, 4);
    TB_TEST_EXPECT_INT(tb_vector_get(tb_gui_root(fixture.gui), values), ==, 0);
    TB_TEST_EXPECT(!tb_vector_set(tb_gui_root(fixture.gui), values, 1));
    TB_TEST_EXPECT(!tb_widget_alive(tb_vector(TB_WIDGET_NONE, NULL)));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

static void expect_color(tb_vec4 color, float red, float green, float blue, float alpha)
{
    TB_TEST_EXPECT_FLOAT_NEAR(color.x, red, 3e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(color.y, green, 3e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(color.z, blue, 3e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(color.w, alpha, 3e-3);
}

/* A color is a hue, a saturation and a value and back, and text and back. */
TB_TEST(gui_inspect, a_color_is_hue_saturation_and_value_and_text)
{
    static const struct
    {
        float hue;
        tb_vec4 color;
    } hues[] = {{0.0f, {1.0f, 0.0f, 0.0f, 1.0f}},        {1.0f / 6.0f, {1.0f, 1.0f, 0.0f, 1.0f}},
                {2.0f / 6.0f, {0.0f, 1.0f, 0.0f, 1.0f}}, {3.0f / 6.0f, {0.0f, 1.0f, 1.0f, 1.0f}},
                {4.0f / 6.0f, {0.0f, 0.0f, 1.0f, 1.0f}}, {5.0f / 6.0f, {1.0f, 0.0f, 1.0f, 1.0f}}};
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;
    char text[TB_COLOR_TEXT_SIZE] = {0};
    tb_vec4 read = {0};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(hues); index++)
    {
        TB_TEST_CONTEXT("hue %zu", index);
        const tb_vec4 made = tb_color_from_hsv(hues[index].hue, 1.0f, 1.0f, 1.0f);
        expect_color(made, hues[index].color.x, hues[index].color.y, hues[index].color.z, 1.0f);
        tb_color_to_hsv(hues[index].color, &hue, &saturation, &value);
        TB_TEST_EXPECT_FLOAT_NEAR(hue, hues[index].hue, 1e-4);
        TB_TEST_EXPECT_FLOAT_NEAR(saturation, 1.0f, 1e-4);
        TB_TEST_EXPECT_FLOAT_NEAR(value, 1.0f, 1e-4);
    }
    /* A hue of 1 is red again; gray has no saturation, and black no value. */
    expect_color(tb_color_from_hsv(1.0f, 1.0f, 1.0f, 0.5f), 1.0f, 0.0f, 0.0f, 0.5f);
    expect_color(tb_color_from_hsv(0.3f, 0.0f, 0.5f, 1.0f), 0.5f, 0.5f, 0.5f, 1.0f);
    tb_color_to_hsv(TB_LITERAL(tb_vec4){0.4f, 0.4f, 0.4f, 1.0f}, &hue, &saturation, &value);
    TB_TEST_EXPECT_FLOAT(saturation, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(value, 0.4f, 1e-5);
    tb_color_to_hsv(TB_LITERAL(tb_vec4){0}, &hue, &saturation, &value);
    TB_TEST_EXPECT_FLOAT(value, ==, 0.0f);
    /* There and back, for a color that is none of the corners. */
    tb_color_to_hsv(TB_LITERAL(tb_vec4){0.2f, 0.6f, 0.9f, 1.0f}, &hue, &saturation, &value);
    expect_color(tb_color_from_hsv(hue, saturation, value, 1.0f), 0.2f, 0.6f, 0.9f, 1.0f);

    tb_color_format(TB_LITERAL(tb_vec4){1.0f, 0.5f, 0.0f, 0.25f}, false, text);
    TB_TEST_EXPECT_STRING(text, ==, "#ff8000");
    tb_color_format(TB_LITERAL(tb_vec4){1.0f, 0.5f, 0.0f, 0.25f}, true, text);
    TB_TEST_EXPECT_STRING(text, ==, "#ff800040");
    TB_TEST_EXPECT(tb_color_parse("#ff8000", &read));
    expect_color(read, 1.0f, 0.502f, 0.0f, 1.0f);
    TB_TEST_EXPECT(tb_color_parse("FF800040", &read));
    expect_color(read, 1.0f, 0.502f, 0.0f, 0.251f);
    TB_TEST_EXPECT(tb_color_parse(" #f80 ", &read));
    expect_color(read, 1.0f, 0.533f, 0.0f, 1.0f);
    read = TB_LITERAL(tb_vec4){0.1f, 0.2f, 0.3f, 0.4f};
    TB_TEST_EXPECT(!tb_color_parse("#ff80", &read));
    TB_TEST_EXPECT(!tb_color_parse("#gg8000", &read));
    TB_TEST_EXPECT(!tb_color_parse("", &read));
    TB_TEST_EXPECT(!tb_color_parse("orange", &read));
    TB_TEST_EXPECT_FLOAT(read.y, ==, 0.2f);
}

/* A picker's square, its bars and its field each set the color, which its
 * variable holds as text; and a color set by the program sends nothing. */
TB_TEST(gui_inspect, a_color_picker_is_dragged_and_typed_in)
{
    gui_fixture fixture = {0};
    int32_t changes = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_var held = tb_var_string(fixture.gui, "#336699ff");
    const tb_widget picker = tb_colorpicker(
        tb_gui_root(fixture.gui), TB_TEMPORARY(tb_color_desc, .alpha = true, .variable = held,
                                               .command = count_event, .user = &changes));
    TB_TEST_REQUIRE(
        tb_grid(picker, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    gui_update(&fixture);
    /* It took its variable's color, and shows its text. */
    expect_color(tb_color_widget_get(picker), 0.2f, 0.4f, 0.6f, 1.0f);
    const tb_widget field = tb_widget_first_child(picker);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(field), TB_TEXT("#336699ff")));
    TB_TEST_EXPECT_INT(changes, ==, 0);

    /* The square's top right corner is the hue at its fullest. */
    const tb_canvas_rect rect = tb_widget_rect(picker);
    const tb_canvas_rect entry = tb_widget_rect(field);
    const float left = entry.x;
    const float top = rect.y + (entry.x - rect.x);
    gui_move(&fixture, left + 167.5f, top + 0.5f);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_INT(changes, ==, 1);
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;
    tb_color_to_hsv(tb_color_widget_get(picker), &hue, &saturation, &value);
    TB_TEST_EXPECT_FLOAT(saturation, >, 0.98f);
    TB_TEST_EXPECT_FLOAT(value, >, 0.98f);
    TB_TEST_EXPECT_FLOAT_NEAR(hue, 0.5833f, 0.01);
    /* Dragged to the bottom left: black, whatever the hue. */
    gui_move(&fixture, left - 30.0f, top + 400.0f);
    expect_color(tb_color_widget_get(picker), 0.0f, 0.0f, 0.0f, 1.0f);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(held), TB_TEXT("#000000ff")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(field), TB_TEXT("#000000ff")));
    /* Let go, the mouse moving on changes nothing. */
    const int32_t dragged = changes;
    gui_move(&fixture, left + 80.0f, top + 80.0f);
    TB_TEST_EXPECT_INT(changes, ==, dragged);

    /* The hue bar, beside the square: its top is red. Then the square's
     * corner again is red at its fullest. */
    gui_click(&fixture, TB_LITERAL(tb_vec2){left + 168.0f + 8.0f + 7.0f, top + 0.5f});
    gui_click(&fixture, TB_LITERAL(tb_vec2){left + 167.5f, top + 0.5f});
    TB_TEST_EXPECT_FLOAT_NEAR(tb_color_widget_get(picker).x, 1.0f, 0.01);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_color_widget_get(picker).y, 0.0f, 0.03);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_color_widget_get(picker).z, 0.0f, 0.01);
    /* The alpha bar, beside that: half way down is half see-through. */
    gui_click(&fixture,
              TB_LITERAL(tb_vec2){left + 168.0f + 8.0f + 14.0f + 8.0f + 7.0f, top + 84.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(tb_color_widget_get(picker).w, 0.5f, 0.01);

    /* Typed in its field: text that is a color is taken as it is typed. */
    const int32_t before = changes;
    TB_TEST_REQUIRE(tb_widget_focus(field));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "#");
    gui_type(&fixture, "0");
    gui_type(&fixture, "f");
    TB_TEST_EXPECT_INT(changes, ==, before);
    gui_type(&fixture, "0");
    TB_TEST_EXPECT_INT(changes, ==, before + 1);
    expect_color(tb_color_widget_get(picker), 0.0f, 1.0f, 0.0f, 1.0f);

    /* Set by the program: no event, and its field follows. */
    TB_TEST_EXPECT(tb_color_widget_set(picker, TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f}));
    TB_TEST_EXPECT_INT(changes, ==, before + 1);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(field), TB_TEXT("#ffffffff")));
    /* Its variable set elsewhere: it follows. */
    TB_TEST_REQUIRE(tb_var_set_text(held, "#ff000080"));
    expect_color(tb_color_widget_get(picker), 1.0f, 0.0f, 0.0f, 0.502f);
    /* A variable of another type is refused; another kind has no color. */
    const tb_gui_value number = tb_gui_variable(tb_var_int(fixture.gui, 3));
    TB_TEST_EXPECT(!tb_widget_set(picker, "variable", &number));
    TB_TEST_EXPECT(!tb_color_widget_set(field, TB_LITERAL(tb_vec4){0}));
    expect_color(tb_color_widget_get(field), 1.0f, 1.0f, 1.0f, 1.0f);
    gui_fixture_close(&fixture);
}

/* A color button shows its color and opens a picker below it; what is
 * picked is the button's, and the button says so. Without alpha, a color
 * is opaque. */
TB_TEST(gui_inspect, a_color_button_opens_a_picker)
{
    gui_fixture fixture = {0};
    int32_t changes = 0;
    size_t count = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget button = tb_colorbutton(
        tb_gui_root(fixture.gui), TB_TEMPORARY(tb_color_desc, .color = {0.2f, 0.4f, 0.6f, 0.5f},
                                               .command = count_event, .user = &changes));
    TB_TEST_REQUIRE(
        tb_grid(button, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    gui_update(&fixture);
    expect_color(tb_color_widget_get(button), 0.2f, 0.4f, 0.6f, 1.0f);
    /* Its swatch is drawn in its color. */
    const tb_ui_command *const commands = tb_gui_commands(fixture.gui, &count);
    bool drawn = false;
    for (size_t index = 0; index < count; index++)
    {
        drawn = drawn || (commands[index].type == TB_UI_COMMAND_RECT &&
                          fabsf(commands[index].color.z - 0.6f) < 1e-3f &&
                          fabsf(commands[index].color.x - 0.2f) < 1e-3f);
    }
    TB_TEST_EXPECT(drawn);

    gui_click(&fixture, gui_middle(tb_widget_rect(button)));
    const tb_widget picker = stats_of(&fixture).popup;
    TB_TEST_REQUIRE(tb_widget_alive(picker));
    TB_TEST_EXPECT(tb_widget_class_of(picker) == tb_colorpicker_class());
    expect_color(tb_color_widget_get(picker), 0.2f, 0.4f, 0.6f, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(picker).y, >=,
                         tb_widget_rect(button).y + tb_widget_rect(button).height - 1e-3f);
    /* Its picker's hue bar, at its top: red of the same strength. */
    const tb_canvas_rect entry = tb_widget_rect(tb_widget_first_child(picker));
    const float top = tb_widget_rect(picker).y + (entry.x - tb_widget_rect(picker).x);
    gui_click(&fixture, TB_LITERAL(tb_vec2){entry.x + 168.0f + 8.0f + 7.0f, top + 0.5f});
    TB_TEST_EXPECT_INT(changes, ==, 1);
    const tb_vec4 picked = tb_color_widget_get(button);
    TB_TEST_EXPECT_FLOAT(picked.x, >, picked.y);
    TB_TEST_EXPECT_FLOAT(picked.x, >, picked.z);
    /* Escape closes the picker; the keyboard opens it again. */
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_widget_alive(stats_of(&fixture).popup));
    TB_TEST_REQUIRE(tb_widget_focus(button));
    gui_key(&fixture, TB_KEY_SPACE, 0);
    TB_TEST_EXPECT(tb_widget_equal(stats_of(&fixture).popup, picker));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    /* By name. */
    const tb_gui_value green = tb_gui_color(TB_LITERAL(tb_vec4){0.0f, 1.0f, 0.0f, 1.0f});
    tb_gui_value read = TB_ZERO;
    TB_TEST_EXPECT(tb_widget_set(button, "color", &green));
    TB_TEST_REQUIRE(tb_widget_get(button, "color", &read));
    expect_color(read.color, 0.0f, 1.0f, 0.0f, 1.0f);
    TB_TEST_EXPECT_INT(changes, ==, 1);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * The inspector.
 * ------------------------------------------------------------------------- */

/* What the tests inspect: an actor of a level. */
typedef struct actor
{
    char name[24];
    bool visible;
    int32_t health;
    float speed;
    int32_t kind;
    float position[3];
    float size[2];
    tb_vec4 tint;
    float locked;
} actor;

static const char *const actor_kinds[] = {"Player", "Enemy", "Pickup"};

static const tb_data_member actor_fields[] = {
    {.name = "name",
     .label = "Name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What the outliner calls it.",
     .offset = offsetof(actor, name),
     .size = sizeof(((actor *)0)->name)},
    {.name = "visible",
     .label = "Visible",
     .kind = TB_DATA_KIND_BOOL,
     .offset = offsetof(actor, visible)},
    {.name = "health",
     .label = "Health",
     .kind = TB_DATA_KIND_INT,
     .group = "Gameplay",
     .minimum = 0.0,
     .maximum = 100.0,
     .offset = offsetof(actor, health)},
    {.name = "speed",
     .label = "Speed",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Gameplay",
     .step = 0.5,
     .offset = offsetof(actor, speed)},
    {.name = "kind",
     .label = "Kind",
     .kind = TB_DATA_KIND_ENUM,
     .group = "Gameplay",
     .choices = actor_kinds,
     .choice_count = 3,
     .offset = offsetof(actor, kind)},
    {.name = "position",
     .label = "Position",
     .kind = TB_DATA_KIND_VEC3,
     .group = "Transform",
     .offset = offsetof(actor, position)},
    {.name = "size",
     .label = "Size",
     .kind = TB_DATA_KIND_VEC2,
     .group = "Transform",
     .minimum = 0.0,
     .maximum = 8.0,
     .offset = offsetof(actor, size)},
    {.name = "tint",
     .label = "Tint",
     .kind = TB_DATA_KIND_COLOR,
     .group = "Look",
     .offset = offsetof(actor, tint)},
    {.name = "locked",
     .label = "Locked",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Look",
     .read_only = true,
     .offset = offsetof(actor, locked)},
};

#define ACTOR_FIELDS TB_TEST_COUNT_OF(actor_fields)

static actor an_actor(void)
{
    return TB_LITERAL(actor){.name = "Crate",
                             .visible = true,
                             .health = 40,
                             .speed = 2.5f,
                             .kind = 1,
                             .position = {1.0f, 2.0f, 3.0f},
                             .size = {1.0f, 1.0f},
                             .tint = {1.0f, 0.5f, 0.0f, 1.0f},
                             .locked = 7.0f};
}

/* A row for each field, of the kind its type asks for, under a heading
 * for each group, showing what the object holds. */
TB_TEST(gui_inspect, an_inspector_builds_a_row_for_each_field)
{
    gui_fixture fixture = {0};
    actor crate = an_actor();
    tb_gui_value value = TB_ZERO;
    float vector[TB_VECTOR_MOST] = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget inspector = tb_inspector(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(
        tb_grid(inspector, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    const tb_inspector_source source =
        tb_inspector_struct_source(actor_fields, ACTOR_FIELDS, &crate);
    TB_TEST_REQUIRE(tb_inspector_show(inspector, &source));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, ACTOR_FIELDS);

    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 0)) == tb_entry_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 1)) == tb_checkbutton_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 2)) == tb_spinbox_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 4)) == tb_combobox_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 5)) == tb_vector_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 7)) == tb_colorbutton_class());
    TB_TEST_EXPECT(!tb_widget_alive(tb_inspector_editor(inspector, ACTOR_FIELDS)));

    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_inspector_editor(inspector, 0)), TB_TEXT("Crate")));
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 1), "selected", &value));
    TB_TEST_EXPECT(value.boolean);
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 2), "value", &value));
    TB_TEST_EXPECT_FLOAT(value.number, ==, 40.0f);
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 4), "current", &value));
    TB_TEST_EXPECT_INT(value.integer, ==, 1);
    TB_TEST_EXPECT_INT(tb_vector_get(tb_inspector_editor(inspector, 5), vector), ==, 3);
    TB_TEST_EXPECT_FLOAT(vector[2], ==, 3.0f);
    TB_TEST_EXPECT_INT(tb_vector_get(tb_inspector_editor(inspector, 6), vector), ==, 2);
    expect_color(tb_color_widget_get(tb_inspector_editor(inspector, 7)), 1.0f, 0.5f, 0.0f, 1.0f);
    /* A field that is read only is shown, and not edited. */
    TB_TEST_EXPECT(!tb_widget_enabled(tb_inspector_editor(inspector, 8)));
    TB_TEST_EXPECT(tb_widget_enabled(tb_inspector_editor(inspector, 2)));

    /* Three groups, each an expander, after the two rows that have none:
     * a label and an editor each. */
    size_t expanders = 0;
    for (tb_widget child = tb_widget_first_child(inspector); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        expanders += tb_widget_class_of(child) == tb_expander_class() ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(expanders, ==, 3);
    TB_TEST_EXPECT_UINT(tb_widget_child_count(inspector), ==, 4 + 3);
    /* The editors of every group start at one column. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(tb_inspector_editor(inspector, 2)).x,
                              tb_widget_rect(tb_inspector_editor(inspector, 7)).x, 1e-3);

    /* Showing nothing empties it; a source that cannot read is refused. */
    TB_TEST_EXPECT(tb_inspector_show(inspector, NULL));
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, 0);
    TB_TEST_EXPECT_UINT(tb_widget_child_count(inspector), ==, 0);
    TB_TEST_EXPECT(!tb_inspector_show(inspector, TB_TEMPORARY(tb_inspector_source, .count = 0)));
    TB_TEST_EXPECT(!tb_inspector_show(tb_gui_root(fixture.gui), &source));
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(tb_gui_root(fixture.gui)), ==, 0);
    tb_inspector_refresh(tb_gui_root(fixture.gui));
    gui_fixture_close(&fixture);
}

/* What the object changes is shown at the next refresh; what the user
 * changes is written to the object, kept within its field's range, and
 * said; and a value the object refuses is put back. */
TB_TEST(gui_inspect, an_inspector_reads_and_writes_its_object)
{
    gui_fixture fixture = {0};
    actor crate = an_actor();
    int32_t changes = 0;
    tb_gui_value value = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget inspector =
        tb_inspector(tb_gui_root(fixture.gui),
                     TB_TEMPORARY(tb_inspector_desc, .command = count_event, .user = &changes));
    TB_TEST_REQUIRE(
        tb_grid(inspector, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    const tb_inspector_source source =
        tb_inspector_struct_source(actor_fields, ACTOR_FIELDS, &crate);
    TB_TEST_REQUIRE(tb_inspector_show(inspector, &source));
    gui_update(&fixture);

    /* The game moves the actor: the inspector follows. */
    crate.position[0] = 9.0f;
    crate.health = 75;
    crate.visible = false;
    tb_inspector_refresh(inspector);
    float vector[TB_VECTOR_MOST] = {0};
    (void)tb_vector_get(tb_inspector_editor(inspector, 5), vector);
    TB_TEST_EXPECT_FLOAT(vector[0], ==, 9.0f);
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 2), "value", &value));
    TB_TEST_EXPECT_FLOAT(value.number, ==, 75.0f);
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 1), "selected", &value));
    TB_TEST_EXPECT(!value.boolean);
    TB_TEST_EXPECT_INT(changes, ==, 0);

    /* The user ticks Visible, steps Health and Speed, and picks a kind. */
    gui_click(&fixture, gui_middle(tb_widget_rect(tb_inspector_editor(inspector, 1))));
    TB_TEST_EXPECT(crate.visible);
    TB_TEST_EXPECT_INT(changes, ==, 1);
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 2)));
    gui_key(&fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_INT(crate.health, ==, 76);
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 3)));
    gui_key(&fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(crate.speed, 2.0f, 1e-5);
    TB_TEST_EXPECT_INT(changes, ==, 3);
    /* Past its range, a number stops at its end. */
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 2)));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "500");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(crate.health, ==, 100);

    /* Typed in its name: taken as it is typed. */
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 0)));
    gui_key(&fixture, TB_KEY_END, 0);
    gui_type(&fixture, "s");
    TB_TEST_EXPECT_STRING(crate.name, ==, "Crates");
    /* A name too long for its buffer is refused, and the row shows the
     * name the actor has. */
    gui_type(&fixture, " that are far too long to fit");
    TB_TEST_EXPECT_STRING(crate.name, ==, "Crates");
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_inspector_editor(inspector, 0)), TB_TEXT("Crates")));
    /* Its size, a pair kept within 0 to 8. */
    TB_TEST_EXPECT(
        tb_vector_set(tb_inspector_editor(inspector, 6), TB_TEMPORARY_ARRAY(float, 1.0f, 1.0f), 2));
    const tb_widget width =
        tb_widget_next_sibling(tb_widget_first_child(tb_inspector_editor(inspector, 6)));
    TB_TEST_REQUIRE(tb_widget_focus(width));
    gui_key(&fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(crate.size[0], 1.1f, 1e-4);
    TB_TEST_EXPECT_FLOAT(crate.size[1], ==, 1.0f);
    gui_fixture_close(&fixture);
}

/* With a history, each edit is a step that sets the field back; the edits
 * of one gesture are one step; and the inspector shows what was taken
 * back at its next refresh. */
TB_TEST(gui_inspect, an_inspectors_edits_are_taken_back_through_a_history)
{
    gui_fixture fixture = {0};
    actor crate = an_actor();
    tb_history *const history = tb_history_create(NULL);
    tb_gui_value value = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget inspector =
        tb_inspector(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_inspector_desc, .history = history));
    TB_TEST_REQUIRE(
        tb_grid(inspector, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    const tb_inspector_source source =
        tb_inspector_struct_source(actor_fields, ACTOR_FIELDS, &crate);
    TB_TEST_REQUIRE(tb_inspector_show(inspector, &source));
    gui_update(&fixture);

    gui_click(&fixture, gui_middle(tb_widget_rect(tb_inspector_editor(inspector, 1))));
    TB_TEST_EXPECT(!crate.visible);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Visible");

    /* Health stepped three times with the focus in it: one gesture. */
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 2)));
    gui_key(&fixture, TB_KEY_UP, 0);
    gui_key(&fixture, TB_KEY_UP, 0);
    gui_key(&fixture, TB_KEY_UP, 0);
    tb_inspector_refresh(inspector);
    TB_TEST_EXPECT_INT(crate.health, ==, 43);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 2);
    /* The focus leaves it: the gesture ends, and the next is another step. */
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 3)));
    tb_inspector_refresh(inspector);
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, 2)));
    gui_key(&fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 3);

    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(crate.health, ==, 43);
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(crate.health, ==, 40);
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(crate.visible);
    /* The inspector shows it at its next refresh, and that is no edit. */
    tb_inspector_refresh(inspector);
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 2), "value", &value));
    TB_TEST_EXPECT_FLOAT(value.number, ==, 40.0f);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_redo_count(history), ==, 3);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT(!crate.visible);

    /* The history outlives the inspector: its steps still set the actor. */
    tb_widget_destroy(inspector);
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT_INT(crate.health, ==, 43);
    gui_fixture_close(&fixture);
    tb_history_destroy(history);
}

/* A widget's own properties are an object like any other: an inspector
 * shows them, and edits the widget. */
TB_TEST(gui_inspect, an_inspector_shows_a_widgets_own_properties)
{
    gui_fixture fixture = {0};
    tb_history *const history = tb_history_create(NULL);
    size_t text_row = SIZE_MAX;
    size_t visible_row = SIZE_MAX;
    size_t common = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget button = tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Play"));
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    const tb_widget inspector =
        tb_inspector(root, TB_TEMPORARY(tb_inspector_desc, .history = history));
    TB_TEST_REQUIRE(tb_grid(inspector, TB_TEMPORARY(tb_grid_options, .row = 1)));
    TB_TEST_REQUIRE(tb_inspector_show_widget(inspector, button));
    gui_update(&fixture);
    (void)tb_gui_common_properties(&common);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), >, 10);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), <, tb_widget_property_count(button));

    /* Find the rows of its text and of whether it is shown. */
    for (size_t row = 0; row < tb_inspector_row_count(inspector); row++)
    {
        const tb_widget editor = tb_inspector_editor(inspector, row);
        if (tb_widget_class_of(editor) == tb_entry_class() &&
            tb_text_equal(tb_widget_text(editor), TB_TEXT("Play")))
        {
            text_row = row;
        }
    }
    TB_TEST_REQUIRE_UINT(text_row, !=, SIZE_MAX);
    TB_TEST_REQUIRE(tb_widget_focus(tb_inspector_editor(inspector, text_row)));
    gui_key(&fixture, TB_KEY_END, 0);
    gui_type(&fixture, "!");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(button), TB_TEXT("Play!")));
    /* Its edits are not kept: the history would outlive what they point to. */
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 0);

    /* The widget changed by the program is followed. */
    TB_TEST_REQUIRE(tb_widget_set_text(button, "Stop"));
    tb_inspector_refresh(inspector);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_inspector_editor(inspector, text_row)), TB_TEXT("Stop")));
    /* The second row is `style`, the third `visible`: a check button. */
    for (size_t row = 0; row < tb_inspector_row_count(inspector) && visible_row == SIZE_MAX; row++)
    {
        if (tb_widget_class_of(tb_inspector_editor(inspector, row)) == tb_checkbutton_class())
        {
            visible_row = row;
        }
    }
    TB_TEST_REQUIRE_UINT(visible_row, !=, SIZE_MAX);
    gui_click(&fixture, gui_middle(tb_widget_rect(tb_inspector_editor(inspector, visible_row))));
    TB_TEST_EXPECT(!tb_widget_visible(button));

    /* Another object in its place, then nothing; a stale widget is refused. */
    actor crate = an_actor();
    const tb_inspector_source source =
        tb_inspector_struct_source(actor_fields, ACTOR_FIELDS, &crate);
    TB_TEST_EXPECT(tb_inspector_show(inspector, &source));
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, ACTOR_FIELDS);
    TB_TEST_EXPECT(tb_inspector_show_widget(inspector, button));
    TB_TEST_EXPECT(!tb_inspector_show_widget(inspector, TB_WIDGET_NONE));
    TB_TEST_EXPECT(!tb_inspector_show_widget(button, button));
    gui_fixture_close(&fixture);
    tb_history_destroy(history);
}

/* An inspector that is shown and refreshed every frame allocates nothing
 * while its object stays as it is. */
TB_TEST(gui_inspect, an_inspector_at_rest_allocates_nothing)
{
    gui_fixture fixture = {0};
    actor crate = an_actor();

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget inspector = tb_inspector(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(inspector, NULL));
    const tb_inspector_source source =
        tb_inspector_struct_source(actor_fields, ACTOR_FIELDS, &crate);
    TB_TEST_REQUIRE(tb_inspector_show(inspector, &source));
    gui_update(&fixture);
    gui_update(&fixture);
    const size_t made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 20; frame++)
    {
        tb_inspector_refresh(inspector);
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
    gui_fixture_close(&fixture);
}

/* A color picker is as tall as its square, its field and the space about
 * them: its square is counted once. */
TB_TEST(gui_inspect, a_color_picker_is_as_tall_as_what_it_draws)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget picker = tb_colorpicker(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(picker, NULL));
    gui_update(&fixture);
    const tb_vec2 size = tb_widget_natural_size(picker);
    TB_TEST_EXPECT_FLOAT(size.y, >, 168.0f);
    TB_TEST_EXPECT_FLOAT(size.y, <, 260.0f);
    gui_fixture_close(&fixture);
}
