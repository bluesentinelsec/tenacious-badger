/* Text: the font roles at their own sizes (a heading, the UI font at sizes
 * from 10 to 48, and a line of monospace), body paragraphs wrapping in
 * panels whose width changes, left, centered and right, the pixel font at
 * whole multiples of its size, and labels over the shapes. */
#include "demo_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <math.h>

#define TEXT_MARGIN 24.0f
#define TEXT_PANEL_PADDING 12.0f

static const char text_paragraph[] =
    "Tenacious Badger lays out text in lines: kerned pairs such as AV, To and "
    "Wa sit closer, and each glyph lands on a whole pixel at the display's "
    "own scale. Long words such as Llanfairpwllgwyngyllgogerychwyrndrobwll "
    "break where they must.\nA line break starts a new line.";

static const char *const text_shape_names[DEMO_KIT_SHAPE_COUNT] = {
    "cube", "plane", "sphere", "cylinder", "cone", "torus", "capsule"};

static bool text_create(demo_kit *box, void **state)
{
    return demo_kit_shapes_create(box, state);
}

/* A rounded panel around a box of the canvas, grown by the padding. */
static void text_panel(demo_kit *box, tb_canvas_rect inside)
{
    const tb_canvas_rect panel = {inside.x - TEXT_PANEL_PADDING, inside.y - TEXT_PANEL_PADDING,
                                  inside.width + TEXT_PANEL_PADDING * 2.0f,
                                  inside.height + TEXT_PANEL_PADDING * 2.0f};

    tb_canvas_fill_rounded_rect(box->renderer, panel, 8.0f, (tb_vec4){0.06f, 0.07f, 0.09f, 0.88f});
    tb_canvas_stroke_rounded_rect(box->renderer, panel, 8.0f, 1.0f,
                                  (tb_vec4){0.35f, 0.65f, 1.0f, 0.8f});
}

/* One line in a role's font at its own size, from the top left; gives the
 * top of the line after it. */
static float text_role_line(demo_kit *box, demo_kit_font font, tb_text text, float y)
{
    const float size = box->specs[font].size;

    if (box->fonts[font] == NULL)
    {
        return y;
    }
    tb_canvas_draw_text(box->renderer, box->fonts[font], text, size, (tb_vec2){TEXT_MARGIN, y},
                        (tb_vec4){0.92f, 0.94f, 0.97f, 1}, NULL);
    return y + tb_canvas_measure_text(box->renderer, box->fonts[font], text, size, NULL).y;
}

/* The UI font at a run of sizes, each line naming its own. */
static void text_sizes(demo_kit *box, float y)
{
    static const float sizes[] = {10, 12, 14, 16, 20, 24, 32, 48};
    const tb_font *const font = box->fonts[DEMO_KIT_FONT_UI];

    for (size_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index++)
    {
        char line[96] = {0};
        const tb_text text =
            tb_text_make(line, tb_fmt_buffer(line, sizeof(line),
                                             "%.0f: The quick brown fox jumps over the lazy dog",
                                             (double)sizes[index]));
        tb_canvas_draw_text(box->renderer, font, text, sizes[index], (tb_vec2){TEXT_MARGIN, y},
                            (tb_vec4){0.92f, 0.94f, 0.97f, 1}, NULL);
        y += tb_canvas_measure_text(box->renderer, font, text, sizes[index], NULL).y;
    }
}

/* The paragraph in the body font, in three panels, left, centered and
 * right, as wide as the time says, their bottoms at `bottom`. */
static void text_paragraphs(demo_kit *box, float bottom, float t)
{
    static const tb_font_align aligns[] = {TB_FONT_ALIGN_LEFT, TB_FONT_ALIGN_CENTER,
                                           TB_FONT_ALIGN_RIGHT};
    const tb_font *const font = box->fonts[DEMO_KIT_FONT_BODY];
    const float size = box->specs[DEMO_KIT_FONT_BODY].size;
    const float width = 210.0f + 100.0f * sinf(t * 0.7f - 1.2f);
    const tb_text text = TB_TEXT(text_paragraph);
    tb_font_layout_options options[3] = {0};
    float tallest = 0.0f;

    if (font == NULL)
    {
        return;
    }
    for (size_t index = 0; index < 3; index++)
    {
        options[index] = (tb_font_layout_options){.wrap_width = width, .align = aligns[index]};
        tallest = fmaxf(tallest,
                        tb_canvas_measure_text(box->renderer, font, text, size, &options[index]).y);
    }
    for (size_t index = 0; index < 3; index++)
    {
        const tb_vec2 at = {TEXT_MARGIN + TEXT_PANEL_PADDING +
                                (float)index * (340.0f + TEXT_PANEL_PADDING * 3.0f),
                            bottom - TEXT_PANEL_PADDING - tallest};
        text_panel(box, (tb_canvas_rect){at.x, at.y, width, tallest});
        tb_canvas_set_layer(box->renderer, 1);
        tb_canvas_draw_text(box->renderer, font, text, size, at, (tb_vec4){0.85f, 0.88f, 0.92f, 1},
                            &options[index]);
        tb_canvas_set_layer(box->renderer, 0);
    }
}

/* One line of the pixel font, its right edge at `right`. */
static float text_pixel_line(demo_kit *box, tb_text text, float size, tb_vec2 top_right,
                             tb_vec4 color)
{
    const tb_font *const font = box->fonts[DEMO_KIT_FONT_PIXEL];
    const tb_font_layout_options options = {.pixel_size = box->pixel_size};
    tb_vec2 measured = {0};

    if (font == NULL)
    {
        return top_right.y;
    }
    measured = tb_canvas_measure_text(box->renderer, font, text, size, &options);

    tb_canvas_draw_text(box->renderer, font, text, size,
                        (tb_vec2){top_right.x - measured.x, top_right.y}, color, &options);
    return top_right.y + measured.y;
}

/* The pixel font at its role's size and twice it, on whole pixels at whole
 * multiples of its design size, against the right edge. */
static void text_pixel_fonts(demo_kit *box, float right, float y)
{
    const float size = box->specs[DEMO_KIT_FONT_PIXEL].size;

    y = text_pixel_line(box, TB_TEXT("Px437 IBM VGA 8x16: C:\\> DIR /W"), size, (tb_vec2){right, y},
                        (tb_vec4){0.65f, 1.0f, 0.65f, 1});
    (void)text_pixel_line(box, TB_TEXT("A whole multiple larger"), size * 2.0f, (tb_vec2){right, y},
                          (tb_vec4){1.0f, 0.75f, 0.35f, 1});
}

static void text_draw(demo_kit *box, void *state, const demo_kit_frame *frame)
{
    const tb_canvas_view view = tb_canvas_view_logical(box->renderer);
    uint32_t width = 0;
    uint32_t height = 0;
    float y = TEXT_MARGIN;

    demo_kit_shapes_draw(box, state, frame);
    for (int shape = 0; shape < DEMO_KIT_SHAPE_COUNT; shape++)
    {
        const float x = ((float)shape - (float)(DEMO_KIT_SHAPE_COUNT - 1) * 0.5f) * 1.6f;
        tb_debug_text(box->renderer, (tb_vec3){x, 1.55f, 0.0f},
                      tb_text_from_cstr(text_shape_names[shape]), (tb_vec4){1.0f, 0.9f, 0.5f, 1});
    }
    if (box->fonts[DEMO_KIT_FONT_UI] == NULL)
    {
        return;
    }
    tb_renderer_size(box->renderer, &width, &height);
    tb_canvas_set_view(box->renderer, &view);
    y = text_role_line(box, DEMO_KIT_FONT_HEADING, TB_TEXT("A heading, in the heading role"), y);
    y = text_role_line(box, DEMO_KIT_FONT_MONOSPACE, TB_TEXT("monospace: 0O 1lI {} => tb_text"), y);
    text_sizes(box, y + TEXT_PANEL_PADDING);
    /* Room under the panels for the frame time. */
    text_paragraphs(box, (float)height / view.scale - 64.0f, (float)frame->seconds);
    text_pixel_fonts(box, (float)width / view.scale - TEXT_MARGIN, TEXT_MARGIN);
}

static void text_destroy(demo_kit *box, void *state)
{
    demo_kit_shapes_destroy(box, state);
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene text_kit = {.create = text_create,
                                        .draw = text_draw,
                                        .destroy = text_destroy,
                                        .clear = {0.10f, 0.11f, 0.13f, 1}};

static bool text_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &text_kit, state);
}

const demo_scene demo_scene_text = {.create = text_demo_create,
                                    .enter = demo_kit_enter,
                                    .update = demo_kit_update,
                                    .draw = demo_kit_draw,
                                    .event = demo_kit_event,
                                    .pause = demo_kit_pause,
                                    .settings_changed = demo_kit_settings_changed,
                                    .destroy = demo_kit_destroy};
