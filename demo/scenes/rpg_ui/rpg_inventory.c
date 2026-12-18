/* The RPG interface's tiles and its inventory: the kind every slot of the
 * bag, of what is worn, and of the HUD's bar is; the icons, drawn with the
 * paint's primitives; and the bag's screen, with its item card, its menu,
 * its filter and its sorting. An item is dragged with the mouse, or picked
 * up and put down with Accept; either way the game moves it, and the tiles
 * draw what the game holds. */
#include "rpg_screens_internal.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* The supplies the HUD's two quick slots use. */
static const int32_t rpg_quick_items[2] = {RPG_ITEM_TONIC, RPG_ITEM_FLATBREAD};

/* How long a slot that said no shows it, in seconds. */
#define RPG_REFUSAL_SECONDS 0.6

static const tb_vec4 rpg_red = {0.95f, 0.33f, 0.31f, 1.0f};

/* ---------------------------------------------------------------------------
 * Icons.
 * ------------------------------------------------------------------------- */

/* A point of an icon's unit square in its rectangle. */
static tb_vec2 rpg_at(tb_canvas_rect rect, float x, float y)
{
    return (tb_vec2){rect.x + rect.width * x, rect.y + rect.height * y};
}

static tb_vec4 rpg_faded(tb_vec4 color, float alpha)
{
    return (tb_vec4){color.x, color.y, color.z, color.w * alpha};
}

tb_vec4 rpg_rarity_color(rpg_rarity rarity)
{
    static const tb_vec4 colors[RPG_RARITY_COUNT] = {{0.74f, 0.77f, 0.81f, 1.0f},
                                                     {0.47f, 0.82f, 0.55f, 1.0f},
                                                     {0.40f, 0.66f, 1.00f, 1.0f},
                                                     {0.97f, 0.74f, 0.32f, 1.0f}};

    return rarity < RPG_RARITY_COUNT ? colors[rarity] : colors[RPG_COMMON];
}

/* What a kind of item looks like, in one color. */
static void rpg_draw_kind(tb_gui_paint *paint, tb_canvas_rect rect, rpg_item_kind kind,
                          tb_vec4 color)
{
    const float thick = fmaxf(rect.width * 0.07f, 1.5f);
    const float reach = rect.width * 0.5f;

    switch (kind)
    {
    case RPG_KIND_WEAPON:
        tb_gui_paint_line(paint, rpg_at(rect, 0.22f, 0.78f), rpg_at(rect, 0.82f, 0.18f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.24f, 0.56f), rpg_at(rect, 0.44f, 0.76f), thick,
                          color);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.17f, 0.83f), thick, color);
        break;
    case RPG_KIND_SHIELD:
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.5f), reach * 0.74f, 0.0f, 1.0f, thick, color);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.5f, 0.5f), reach * 0.24f, color);
        break;
    case RPG_KIND_HELM:
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.62f), reach * 0.66f, -0.25f, 0.25f, thick,
                         color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.10f, 0.64f), rpg_at(rect, 0.90f, 0.64f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.5f, 0.36f), rpg_at(rect, 0.5f, 0.62f), thick,
                          color);
        break;
    case RPG_KIND_ARMOR: {
        const tb_vec2 points[] = {rpg_at(rect, 0.20f, 0.22f), rpg_at(rect, 0.38f, 0.14f),
                                  rpg_at(rect, 0.50f, 0.26f), rpg_at(rect, 0.62f, 0.14f),
                                  rpg_at(rect, 0.80f, 0.22f), rpg_at(rect, 0.72f, 0.86f),
                                  rpg_at(rect, 0.28f, 0.86f), rpg_at(rect, 0.20f, 0.22f)};
        tb_gui_paint_polyline(paint, points, RPG_COUNT_OF(points), thick, color);
        break;
    }
    case RPG_KIND_BOOTS: {
        const tb_vec2 points[] = {rpg_at(rect, 0.34f, 0.14f), rpg_at(rect, 0.34f, 0.84f),
                                  rpg_at(rect, 0.84f, 0.84f), rpg_at(rect, 0.84f, 0.66f),
                                  rpg_at(rect, 0.58f, 0.56f), rpg_at(rect, 0.58f, 0.14f),
                                  rpg_at(rect, 0.34f, 0.14f)};
        tb_gui_paint_polyline(paint, points, RPG_COUNT_OF(points), thick, color);
        break;
    }
    case RPG_KIND_RING:
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.60f), reach * 0.50f, 0.0f, 1.0f, thick, color);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.5f, 0.24f), reach * 0.20f, color);
        break;
    case RPG_KIND_POTION:
        tb_gui_paint_circle(paint, rpg_at(rect, 0.5f, 0.64f), reach * 0.52f, color);
        tb_gui_paint_fill(paint,
                          (tb_canvas_rect){rect.x + rect.width * 0.40f, rect.y + rect.height * 0.14f,
                                           rect.width * 0.20f, rect.height * 0.30f},
                          2.0f, color);
        break;
    case RPG_KIND_FOOD:
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.70f), reach * 0.70f, -0.25f, 0.25f, thick,
                         color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.14f, 0.72f), rpg_at(rect, 0.86f, 0.72f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.40f, 0.48f), rpg_at(rect, 0.46f, 0.60f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.56f, 0.46f), rpg_at(rect, 0.62f, 0.58f), thick,
                          color);
        break;
    case RPG_KIND_MATERIAL:
        tb_gui_paint_line(paint, rpg_at(rect, 0.30f, 0.86f), rpg_at(rect, 0.22f, 0.20f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.50f, 0.86f), rpg_at(rect, 0.52f, 0.12f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.70f, 0.86f), rpg_at(rect, 0.80f, 0.26f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.16f, 0.62f), rpg_at(rect, 0.84f, 0.62f), thick,
                          color);
        break;
    case RPG_KIND_COUNT:
        break;
    }
}

void rpg_draw_item(tb_gui_paint *paint, tb_canvas_rect rect, int32_t type, float alpha)
{
    static const tb_vec4 supplies[3] = {{0.36f, 0.78f, 0.86f, 1.0f},  /* potions */
                                        {0.90f, 0.72f, 0.46f, 1.0f},  /* food */
                                        {0.62f, 0.76f, 0.44f, 1.0f}}; /* materials */
    const rpg_item_type *const item = rpg_item(type);

    if (item == NULL)
    {
        return;
    }
    tb_vec4 color = rpg_rarity_color(item->rarity);
    if (item->kind >= RPG_KIND_POTION && item->kind <= RPG_KIND_MATERIAL)
    {
        color = supplies[item->kind - RPG_KIND_POTION];
    }
    if (item->kind == RPG_KIND_POTION && item->rarity > RPG_COMMON)
    {
        /* A finer draught is a deeper blue. */
        color = (tb_vec4){0.42f, 0.58f, 1.0f, 1.0f};
    }
    color = rpg_faded(color, alpha);
    const float thick = fmaxf(rect.width * 0.07f, 1.5f);
    switch (type)
    {
    case RPG_ITEM_SPEAR:
        /* A long shaft, and a leaf of a head. */
        tb_gui_paint_line(paint, rpg_at(rect, 0.14f, 0.86f), rpg_at(rect, 0.70f, 0.30f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.70f, 0.30f), rpg_at(rect, 0.66f, 0.12f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.66f, 0.12f), rpg_at(rect, 0.88f, 0.12f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.88f, 0.12f), rpg_at(rect, 0.88f, 0.34f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.88f, 0.34f), rpg_at(rect, 0.70f, 0.30f), thick,
                          color);
        return;
    case RPG_ITEM_EEL:
        /* A fish that is mostly tail. */
        tb_gui_paint_curve(paint, rpg_at(rect, 0.10f, 0.60f), rpg_at(rect, 0.34f, 0.10f),
                           rpg_at(rect, 0.60f, 1.00f), rpg_at(rect, 0.88f, 0.40f), thick * 1.6f,
                           color);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.88f, 0.40f), thick * 1.3f, color);
        return;
    case RPG_ITEM_IRON: {
        /* Lumps, dug from the peat. */
        const tb_vec4 rust = rpg_faded((tb_vec4){0.84f, 0.46f, 0.34f, 1.0f}, alpha);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.34f, 0.62f), rect.width * 0.20f, rust);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.66f, 0.66f), rect.width * 0.16f, rust);
        tb_gui_paint_circle(paint, rpg_at(rect, 0.52f, 0.36f), rect.width * 0.14f, rust);
        return;
    }
    case RPG_ITEM_FEATHER: {
        /* A quill, and its barbs. */
        const tb_vec4 grey = rpg_faded((tb_vec4){0.80f, 0.84f, 0.90f, 1.0f}, alpha);
        tb_gui_paint_line(paint, rpg_at(rect, 0.20f, 0.88f), rpg_at(rect, 0.80f, 0.14f), thick,
                          grey);
        tb_gui_paint_line(paint, rpg_at(rect, 0.44f, 0.58f), rpg_at(rect, 0.30f, 0.36f), thick,
                          grey);
        tb_gui_paint_line(paint, rpg_at(rect, 0.58f, 0.42f), rpg_at(rect, 0.44f, 0.20f), thick,
                          grey);
        tb_gui_paint_line(paint, rpg_at(rect, 0.44f, 0.58f), rpg_at(rect, 0.70f, 0.66f), thick,
                          grey);
        tb_gui_paint_line(paint, rpg_at(rect, 0.58f, 0.42f), rpg_at(rect, 0.84f, 0.48f), thick,
                          grey);
        return;
    }
    default:
        break;
    }
    rpg_draw_kind(paint, rect, item->kind, color);
}

void rpg_draw_ability(tb_gui_paint *paint, tb_canvas_rect rect, size_t ability, float alpha)
{
    static const tb_vec4 colors[RPG_ABILITIES] = {{0.98f, 0.58f, 0.36f, 1.0f},
                                                  {0.46f, 0.72f, 1.00f, 1.0f},
                                                  {0.60f, 0.88f, 0.66f, 1.0f},
                                                  {1.00f, 0.84f, 0.42f, 1.0f}};
    const float thick = fmaxf(rect.width * 0.08f, 1.5f);
    const float reach = rect.width * 0.5f;

    if (ability >= RPG_ABILITIES)
    {
        return;
    }
    const tb_vec4 color = rpg_faded(colors[ability], alpha);
    switch (ability)
    {
    case 0: /* Lunge: a thrust. */
        tb_gui_paint_line(paint, rpg_at(rect, 0.16f, 0.84f), rpg_at(rect, 0.80f, 0.20f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.80f, 0.20f), rpg_at(rect, 0.50f, 0.24f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.80f, 0.20f), rpg_at(rect, 0.76f, 0.50f), thick,
                          color);
        break;
    case 1: /* Ward: a shield raised. */
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.5f), reach * 0.70f, -0.30f, 0.30f, thick,
                         color);
        tb_gui_paint_arc(paint, rpg_at(rect, 0.5f, 0.5f), reach * 0.36f, -0.30f, 0.30f, thick,
                         color);
        break;
    case 2: /* Heron Step: two strides. */
        tb_gui_paint_line(paint, rpg_at(rect, 0.18f, 0.24f), rpg_at(rect, 0.46f, 0.50f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.46f, 0.50f), rpg_at(rect, 0.18f, 0.76f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.50f, 0.24f), rpg_at(rect, 0.78f, 0.50f), thick,
                          color);
        tb_gui_paint_line(paint, rpg_at(rect, 0.78f, 0.50f), rpg_at(rect, 0.50f, 0.76f), thick,
                          color);
        break;
    default: /* Lantern Flare: a light and its rays. */
        tb_gui_paint_circle(paint, rpg_at(rect, 0.5f, 0.5f), reach * 0.26f, color);
        for (int ray = 0; ray < 8; ray++)
        {
            const float turn = (float)ray * 0.785398f;
            const tb_vec2 from = {rect.x + reach + cosf(turn) * reach * 0.46f,
                                  rect.y + reach + sinf(turn) * reach * 0.46f};
            const tb_vec2 to = {rect.x + reach + cosf(turn) * reach * 0.78f,
                                rect.y + reach + sinf(turn) * reach * 0.78f};
            tb_gui_paint_line(paint, from, to, thick, color);
        }
        break;
    }
}

/* ---------------------------------------------------------------------------
 * The tile kind.
 * ------------------------------------------------------------------------- */

typedef struct rpg_tile_data
{
    rpg_ui *ui;
    rpg_tile_role role;
    int32_t index;
    bool over; /* something dragged is over it */
    bool fits; /* and would be taken */
} rpg_tile_data;

static const tb_widget_style_desc rpg_tile_style = {.name = "Tile",
                                                    .states = TB_WIDGET_HOVERED | TB_WIDGET_PRESSED |
                                                              TB_WIDGET_FOCUS_VISIBLE |
                                                              TB_WIDGET_DISABLED};

static const tb_widget_class *rpg_tile_class(void);

static rpg_tile_data *rpg_tile_of(tb_widget widget)
{
    return tb_widget_class_of(widget) == rpg_tile_class() ? tb_widget_data(widget) : NULL;
}

/* What a tile of the bag, of what is worn, or a quick slot holds: for a
 * quick slot, every one of its supply the bag has. */
static rpg_stack rpg_tile_stack(const rpg_tile_data *tile)
{
    const rpg_state *const state = tile->ui->state;
    rpg_stack all = {RPG_NO_ITEM, 0};

    switch (tile->role)
    {
    case RPG_TILE_BAG:
        return state->bag[tile->index];
    case RPG_TILE_WORN:
        return state->worn[tile->index];
    case RPG_TILE_QUICK:
        all.type = rpg_quick_items[tile->index];
        for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
        {
            all.count += state->bag[slot].type == all.type ? state->bag[slot].count : 0;
        }
        return all;
    case RPG_TILE_ABILITY:
        break;
    }
    return all;
}

static rpg_place rpg_tile_place(const rpg_tile_data *tile)
{
    return (rpg_place){.worn = tile->role == RPG_TILE_WORN, .index = tile->index};
}

static bool rpg_tile_holds_items(const rpg_tile_data *tile)
{
    return tile->role == RPG_TILE_BAG || tile->role == RPG_TILE_WORN;
}

/* Whether what is at one place may be put at another. */
static bool rpg_place_fits(const rpg_state *state, rpg_place from, rpg_place to)
{
    const rpg_stack moved = from.worn ? state->worn[from.index] : state->bag[from.index];
    const rpg_item_type *const item = rpg_item(moved.type);

    if (item == NULL)
    {
        return false;
    }
    if (to.worn)
    {
        return (from.worn && from.index == to.index) ||
               (!from.worn && rpg_equip_slot_of(item->kind) == (rpg_equip_slot)to.index);
    }
    if (from.worn)
    {
        const rpg_item_type *const there = rpg_item(state->bag[to.index].type);
        return there == NULL || rpg_equip_slot_of(there->kind) == (rpg_equip_slot)from.index;
    }
    return true;
}

/* Move what is at one place to another, as the game allows. */
static rpg_move rpg_place_move(rpg_state *state, rpg_place from, rpg_place to)
{
    if (from.worn && to.worn)
    {
        return from.index == to.index ? RPG_MOVE_NOTHING : RPG_MOVE_REFUSED;
    }
    if (to.worn)
    {
        return rpg_equip(state, (size_t)from.index, (rpg_equip_slot)to.index);
    }
    if (from.worn)
    {
        return rpg_unequip(state, (rpg_equip_slot)from.index, (size_t)to.index);
    }
    return rpg_bag_move(state, (size_t)from.index, (size_t)to.index);
}

static tb_vec2 rpg_tile_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return (tb_vec2){RPG_TILE, RPG_TILE};
}

/* A small number in a corner of a tile. */
static void rpg_tile_number(tb_gui_paint *paint, tb_canvas_rect rect, int32_t number,
                            tb_gui_anchor anchor, tb_vec4 color)
{
    char text[8] = {0};
    const tb_canvas_rect inner = {rect.x + 5.0f, rect.y + 3.0f, rect.width - 10.0f,
                                  rect.height - 6.0f};

    (void)tb_fmt_buffer(text, sizeof(text), "%d", (int)number);
    tb_gui_paint_text(paint,
                      &(tb_gui_text_block){.text = tb_text_from_cstr(text),
                                           .font = {.role = TB_FONT_ROLE_UI,
                                                    .weight = TB_FONT_WEIGHT_MEDIUM,
                                                    .size = 11.0f},
                                           .anchor = anchor},
                      inner, color);
}

static void rpg_tile_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const rpg_tile_data *const tile = data;
    const rpg_ui *const ui = tile->ui;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float inset = rect.width * 0.2f;
    const tb_canvas_rect icon = {rect.x + inset, rect.y + inset, rect.width - 2.0f * inset,
                                 rect.height - 2.0f * inset};
    const tb_vec4 text = style->text_color;
    const tb_vec4 dim = {text.x, text.y, text.z, text.w * 0.55f};
    const rpg_stack held = rpg_tile_stack(tile);
    const tb_gui_drag *const drag = tb_gui_dragging(ui->gui);
    float alpha = 1.0f;

    tb_gui_paint_box(paint, rect, style);
    switch (tile->role)
    {
    case RPG_TILE_BAG:
    case RPG_TILE_WORN:
        if (rpg_item(held.type) == NULL)
        {
            /* An empty slot of what is worn shows what goes there. */
            if (tile->role == RPG_TILE_WORN)
            {
                static const rpg_item_kind kinds[RPG_EQUIP_COUNT] = {
                    RPG_KIND_WEAPON, RPG_KIND_SHIELD, RPG_KIND_HELM,
                    RPG_KIND_ARMOR,  RPG_KIND_BOOTS,  RPG_KIND_RING};
                rpg_draw_kind(paint, icon, kinds[tile->index], rpg_faded(text, 0.16f));
            }
            break;
        }
        if (tile->role == RPG_TILE_BAG && !rpg_filter_takes(ui->filter, held.type))
        {
            alpha = 0.2f;
        }
        if (drag != NULL && tb_widget_equal(drag->source, widget))
        {
            /* It is in the hand: its slot shows where it came from. */
            alpha = 0.25f;
        }
        rpg_draw_item(paint, icon, held.type, alpha);
        if (held.count > 1)
        {
            rpg_tile_number(paint, rect, held.count, TB_GUI_ANCHOR_SE, rpg_faded(text, alpha));
        }
        break;
    case RPG_TILE_ABILITY: {
        const rpg_ability *const ability = &ui->state->abilities[tile->index];
        const bool ready =
            ability->remaining <= 0.0f && ui->state->stamina >= ability->stamina;
        rpg_draw_ability(paint, icon, (size_t)tile->index, ready ? 1.0f : 0.3f);
        rpg_tile_number(paint, rect, tile->index + 1, TB_GUI_ANCHOR_NW, dim);
        break;
    }
    case RPG_TILE_QUICK:
        rpg_draw_item(paint, icon, held.type, held.count > 0 ? 1.0f : 0.25f);
        rpg_tile_number(paint, rect, tile->index + 1 + RPG_ABILITIES, TB_GUI_ANCHOR_NW, dim);
        rpg_tile_number(paint, rect, held.count, TB_GUI_ANCHOR_SE, held.count > 0 ? text : dim);
        break;
    }
    if (tile->over)
    {
        /* What is dragged over it would be taken, or would not. */
        tb_gui_paint_outline(paint, rect, style->radius, 2.0f,
                             tile->fits ? tb_gui_theme(ui->gui)->colors[TB_UI_COLOR_ACCENT]
                                        : rpg_red);
    }
    if (tb_widget_equal(ui->refused, widget) && ui->seconds < ui->refused_until)
    {
        const float left = (float)((ui->refused_until - ui->seconds) / RPG_REFUSAL_SECONDS);
        tb_gui_paint_fill(paint, rect, style->radius, rpg_faded(rpg_red, 0.28f * left));
        tb_gui_paint_outline(paint, rect, style->radius, 2.0f, rpg_faded(rpg_red, left));
    }
}

/* A slot says no, where the player sees it: it flashes, and is nudged. */
static void rpg_tile_refuse(rpg_ui *ui, tb_widget widget, const char *why)
{
    ui->refused = widget;
    ui->refused_until = ui->seconds + RPG_REFUSAL_SECONDS;
    (void)tb_widget_slide_in(widget, (tb_vec2){7.0f, 0.0f}, 0.3);
    rpg_ui_notify(ui, why);
}

/* The picture of an item in the hand. */
static void rpg_drag_picture(tb_gui_paint *paint, tb_canvas_rect rect, const tb_gui_drag *drag,
                             void *user)
{
    const rpg_ui *const ui = user;
    rpg_place from = {0};

    if (drag->size != sizeof(from))
    {
        return;
    }
    memcpy(&from, drag->data, sizeof(from));
    const rpg_stack held = from.worn ? ui->state->worn[from.index] : ui->state->bag[from.index];
    tb_gui_paint_fill(paint, rect, 10.0f, (tb_vec4){0.10f, 0.12f, 0.15f, 0.92f});
    tb_gui_paint_outline(paint, rect, 10.0f, 2.0f, tb_gui_theme(ui->gui)->colors[TB_UI_COLOR_ACCENT]);
    rpg_draw_item(paint,
                  (tb_canvas_rect){rect.x + 9.0f, rect.y + 9.0f, rect.width - 18.0f,
                                   rect.height - 18.0f},
                  held.type, 1.0f);
}

/* What a drag of a tile's item carries. */
static tb_gui_drag_desc rpg_tile_drag(const rpg_tile_data *tile, const rpg_place *place)
{
    const rpg_item_type *const item = rpg_item(rpg_tile_stack(tile).type);

    return (tb_gui_drag_desc){.type = "item",
                              .data = place,
                              .size = sizeof(*place),
                              .text = item != NULL ? item->name : "",
                              .picture = rpg_drag_picture,
                              .picture_size = {46.0f, 46.0f},
                              .user = tile->ui};
}

void rpg_ui_use(rpg_ui *ui, size_t slot)
{
    const rpg_item_type *const item = rpg_item(ui->state->bag[slot].type);
    char text[96] = {0};

    if (item == NULL)
    {
        return;
    }
    const int32_t gave = rpg_bag_use(ui->state, slot);
    if (gave <= 0)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%s is not to be eaten.", item->name);
    }
    else
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%s: +%d health", item->name, (int)gave);
    }
    rpg_ui_notify(ui, text);
}

/* A tile is acted on: an ability is used, a supply taken, an item of the
 * bag worn or used, and what is worn taken off. */
static void rpg_tile_act(tb_widget widget, rpg_tile_data *tile)
{
    rpg_ui *const ui = tile->ui;
    rpg_state *const state = ui->state;
    char text[96] = {0};

    switch (tile->role)
    {
    case RPG_TILE_ABILITY:
        if (!rpg_ability_use(state, (size_t)tile->index))
        {
            (void)tb_fmt_buffer(text, sizeof(text),
                                state->abilities[tile->index].remaining > 0.0f
                                    ? "%s is not ready."
                                    : "Not enough stamina for %s.",
                                state->abilities[tile->index].name);
            rpg_tile_refuse(ui, widget, text);
        }
        break;
    case RPG_TILE_QUICK:
        for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
        {
            if (state->bag[slot].type == rpg_quick_items[tile->index])
            {
                rpg_ui_use(ui, slot);
                return;
            }
        }
        (void)tb_fmt_buffer(text, sizeof(text), "No %s left.",
                            rpg_item(rpg_quick_items[tile->index])->name);
        rpg_tile_refuse(ui, widget, text);
        break;
    case RPG_TILE_BAG: {
        const rpg_item_type *const item = rpg_item(state->bag[tile->index].type);
        if (item == NULL)
        {
            break;
        }
        const rpg_equip_slot slot = rpg_equip_slot_of(item->kind);
        if (slot != RPG_EQUIP_COUNT)
        {
            (void)rpg_equip(state, (size_t)tile->index, slot);
        }
        else if (item->heals > 0)
        {
            rpg_ui_use(ui, (size_t)tile->index);
        }
        break;
    }
    case RPG_TILE_WORN:
        for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
        {
            if (rpg_unequip(state, (rpg_equip_slot)tile->index, slot) == RPG_MOVE_MOVED)
            {
                return;
            }
        }
        break;
    }
}

/* Something dragged is let go on a tile. */
static bool rpg_tile_drop(tb_widget widget, rpg_tile_data *tile, const tb_gui_event *event)
{
    rpg_ui *const ui = tile->ui;
    rpg_place from = {0};
    char text[96] = {0};

    if (!rpg_tile_holds_items(tile) || event->drag == NULL || event->drag->size != sizeof(from) ||
        tb_str_compare(event->drag->type, "item") != 0)
    {
        return false;
    }
    memcpy(&from, event->drag->data, sizeof(from));
    const rpg_stack moved = from.worn ? ui->state->worn[from.index] : ui->state->bag[from.index];
    const rpg_item_type *const item = rpg_item(moved.type);
    const rpg_move result = rpg_place_move(ui->state, from, rpg_tile_place(tile));
    if (result != RPG_MOVE_REFUSED)
    {
        return true;
    }
    if (item != NULL && tile->role == RPG_TILE_WORN)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%s is no %s.", item->name,
                            rpg_equip_name((rpg_equip_slot)tile->index));
    }
    else
    {
        (void)tb_fmt_buffer(text, sizeof(text), "That does not go there.");
    }
    rpg_tile_refuse(ui, widget, text);
    /* Not taken: the drag's source is told so. */
    return false;
}

static bool rpg_tile_menu(rpg_ui *ui, tb_widget widget, tb_vec2 position);

static bool rpg_tile_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    rpg_tile_data *const tile = data;
    rpg_ui *const ui = tile->ui;
    const bool items = rpg_tile_holds_items(tile);
    const bool holds = rpg_item(rpg_tile_stack(tile).type) != NULL;
    const rpg_place place = rpg_tile_place(tile);

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        ui->pressed_at = event->position;
        return true;
    case TB_GUI_EVENT_MOTION: {
        const float moved = fabsf(event->position.x - ui->pressed_at.x) +
                            fabsf(event->position.y - ui->pressed_at.y);
        if (items && holds && (tb_widget_state(widget) & TB_WIDGET_PRESSED) != 0 &&
            moved > TB_GUI_DRAG_DISTANCE && tb_gui_dragging(ui->gui) == NULL)
        {
            const tb_gui_drag_desc drag = rpg_tile_drag(tile, &place);
            (void)tb_widget_drag(widget, &drag);
        }
        return true;
    }
    case TB_GUI_EVENT_CLICK:
        if (event->button == TB_MOUSE_BUTTON_RIGHT && items)
        {
            (void)rpg_tile_menu(ui, widget, event->position);
        }
        else if (event->button == TB_MOUSE_BUTTON_LEFT && !items)
        {
            (void)tb_widget_invoke(widget);
        }
        return true;
    case TB_GUI_EVENT_DOUBLE_CLICK:
        if (event->button == TB_MOUSE_BUTTON_LEFT && items)
        {
            (void)tb_widget_invoke(widget);
        }
        return true;
    case TB_GUI_EVENT_KEY:
        if ((event->key != TB_KEY_ENTER && event->key != TB_KEY_SPACE) || event->repeat)
        {
            return false;
        }
        if (items && holds)
        {
            /* Picked up: the directions carry it, and Accept puts it down. */
            const tb_gui_drag_desc drag = rpg_tile_drag(tile, &place);
            (void)tb_widget_carry(widget, &drag);
        }
        else if (!items)
        {
            (void)tb_widget_invoke(widget);
        }
        return true;
    case TB_GUI_EVENT_COMMAND:
        rpg_tile_act(widget, tile);
        return true;
    case TB_GUI_EVENT_DRAG_ENTER: {
        rpg_place from = {0};
        if (items && event->drag != NULL && event->drag->size == sizeof(from))
        {
            memcpy(&from, event->drag->data, sizeof(from));
            tile->over = true;
            tile->fits = rpg_place_fits(ui->state, from, place);
        }
        return true;
    }
    case TB_GUI_EVENT_DRAG_LEAVE:
        tile->over = false;
        return true;
    case TB_GUI_EVENT_DROP:
        return rpg_tile_drop(widget, tile, event);
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

static const tb_widget_class rpg_tile_kind = {.name = "rpg_tile",
                                              .data_size = sizeof(rpg_tile_data),
                                              .flags = TB_WIDGET_CLASS_FOCUSABLE |
                                                       TB_WIDGET_CLASS_FOCUS_ON_CLICK,
                                              .measure = rpg_tile_measure,
                                              .draw = rpg_tile_draw,
                                              .event = rpg_tile_event,
                                              .style = &rpg_tile_style};

static const tb_widget_class *rpg_tile_class(void)
{
    return &rpg_tile_kind;
}

void rpg_register_tile(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &rpg_tile_kind);
}

tb_widget rpg_tile(rpg_ui *ui, tb_widget parent, rpg_tile_role role, int32_t index)
{
    const tb_widget widget = tb_widget_create(parent, &rpg_tile_kind);
    rpg_tile_data *const tile = tb_widget_data(widget);

    if (tile != NULL)
    {
        tile->ui = ui;
        tile->role = role;
        tile->index = index;
    }
    return widget;
}

tb_widget rpg_ui_bag_slot(const rpg_ui *ui, size_t slot)
{
    return slot < RPG_BAG_SLOTS ? ui->bag[slot] : TB_WIDGET_NONE;
}

tb_widget rpg_ui_worn_slot(const rpg_ui *ui, rpg_equip_slot slot)
{
    return slot < RPG_EQUIP_COUNT ? ui->worn[slot] : TB_WIDGET_NONE;
}

/* ---------------------------------------------------------------------------
 * An item's card, shown as the tooltip of the slot that holds it.
 * ------------------------------------------------------------------------- */

static void rpg_on_tip(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;
    const rpg_tile_data *const tile = rpg_tile_of(event->target);
    const rpg_item_type *const item =
        tile != NULL && rpg_tile_holds_items(tile) ? rpg_item(rpg_tile_stack(tile).type) : NULL;
    char text[160] = {0};
    size_t length = 0;

    /* Nothing to say of an empty slot, of a button, or with an item in the
     * hand: a tooltip with nothing in it is not shown. */
    tb_widget_set_visible(ui->tip_card, item != NULL && tb_gui_dragging(ui->gui) == NULL);
    if (item == NULL)
    {
        return;
    }
    (void)tb_widget_set_text(ui->parts[RPG_BAG_TIP_NAME], item->name);
    (void)tb_fmt_buffer(text, sizeof(text), "%s %s", rpg_rarity_name(item->rarity),
                        rpg_kind_name(item->kind));
    (void)tb_widget_set_text(ui->tip_lines[0], text);
    text[0] = '\0';
    if (item->attack > 0)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "Attack +%d\n",
                                (int)item->attack);
    }
    if (item->defense > 0)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "Defense +%d\n",
                                (int)item->defense);
    }
    if (item->heals > 0)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "Mends %d health\n",
                                (int)item->heals);
    }
    (void)tb_fmt_buffer(text + length, sizeof(text) - length,
                        item->value == 1 ? "Worth %d coin   Weighs %.1f"
                                         : "Worth %d coins   Weighs %.1f",
                        (int)item->value, (double)item->weight);
    (void)tb_widget_set_text(ui->tip_lines[1], text);
    (void)tb_widget_set_text(ui->tip_lines[2], item->text);
}

static void rpg_build_tip(rpg_ui *ui, tb_widget panel)
{
    const tb_widget tip = tb_tooltip(panel, &(tb_tooltip_desc){.command = rpg_on_tip, .user = ui});
    const tb_widget card = tb_frame(tip, NULL);
    const tb_widget name = rpg_text(card, "", "Heading.Label");
    const tb_widget kind = rpg_text(card, "", "Eyebrow.Label");
    const tb_widget numbers = tb_label(card, &(tb_label_desc){.text = ""});
    const tb_widget words = tb_label(card, &(tb_label_desc){.text = "", .wrap_length = 250.0f});

    tb_widget_set_style(words, "Secondary.Label");
    (void)tb_grid(card, NULL);
    (void)tb_grid(name, &(tb_grid_options){.row = 0, .sticky = TB_STICKY_W});
    (void)tb_grid(kind,
                  &(tb_grid_options){.row = 1, .sticky = TB_STICKY_W, .pady = {2.0f, RPG_GAP}});
    (void)tb_grid(numbers, &(tb_grid_options){.row = 2, .sticky = TB_STICKY_W});
    (void)tb_grid(words,
                  &(tb_grid_options){.row = 3, .sticky = TB_STICKY_W, .pady = {RPG_GAP, 0.0f}});
    ui->parts[RPG_BAG_TIP] = tip;
    ui->parts[RPG_BAG_TIP_NAME] = name;
    ui->tip_card = card;
    ui->tip_lines[0] = kind;
    ui->tip_lines[1] = numbers;
    ui->tip_lines[2] = words;
}

/* ---------------------------------------------------------------------------
 * A slot's menu.
 * ------------------------------------------------------------------------- */

enum
{
    RPG_MENU_USE,
    RPG_MENU_WEAR,
    RPG_MENU_DROP
};

static tb_widget rpg_place_widget(const rpg_ui *ui, rpg_place place)
{
    return place.worn ? ui->worn[place.index] : ui->bag[place.index];
}

static void rpg_on_menu_act(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;

    (void)event;
    (void)tb_widget_invoke(rpg_place_widget(ui, ui->asked));
}

static void rpg_drop_answer(tb_message_result result, void *user)
{
    rpg_ui *const ui = user;
    const tb_widget slot = rpg_place_widget(ui, ui->asked);

    if (result == TB_MESSAGE_RESULT_YES && !ui->asked.worn)
    {
        (void)rpg_bag_drop(ui->state, (size_t)ui->asked.index);
    }
    (void)tb_widget_focus(slot);
    (void)tb_widget_engage(slot, false);
}

static void rpg_on_menu_drop(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;
    const rpg_stack held = ui->state->bag[ui->asked.index];
    const rpg_item_type *const item = rpg_item(held.type);
    char text[96] = {0};

    (void)event;
    if (item == NULL || ui->asked.worn)
    {
        return;
    }
    if (held.count > 1)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Throw away %d %s?", (int)held.count, item->name);
    }
    else
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Throw away the %s?", item->name);
    }
    (void)tb_gui_message_box(ui->gui, text, "What is thrown away is gone.", TB_MESSAGE_YES_NO,
                             rpg_drop_answer, ui);
}

/* Open the menu of a slot that holds something, at a place. */
static bool rpg_tile_menu(rpg_ui *ui, tb_widget widget, tb_vec2 position)
{
    const rpg_tile_data *const tile = rpg_tile_of(widget);
    const tb_widget menu = ui->parts[RPG_BAG_MENU];

    if (tile == NULL || !rpg_tile_holds_items(tile))
    {
        return false;
    }
    const rpg_item_type *const item = rpg_item(rpg_tile_stack(tile).type);
    if (item == NULL)
    {
        return false;
    }
    const bool gear = rpg_equip_slot_of(item->kind) != RPG_EQUIP_COUNT;
    ui->asked = rpg_tile_place(tile);
    (void)tb_menu_set_item_enabled(menu, RPG_MENU_USE, tile->role == RPG_TILE_BAG && item->heals > 0);
    (void)tb_menu_set_item_enabled(menu, RPG_MENU_WEAR, gear);
    (void)tb_menu_set_item_enabled(menu, RPG_MENU_DROP, tile->role == RPG_TILE_BAG);
    return tb_menu_popup(menu, position);
}

bool rpg_ui_context(rpg_ui *ui)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(ui->gui, &stats);
    if (ui->screen != RPG_SCREEN_INVENTORY || tb_gui_dragging(ui->gui) != NULL ||
        rpg_tile_of(stats.focus) == NULL)
    {
        return false;
    }
    const tb_canvas_rect rect = tb_widget_rect(stats.focus);
    return rpg_tile_menu(ui, stats.focus,
                         (tb_vec2){rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f});
}

/* ---------------------------------------------------------------------------
 * The inventory's screen.
 * ------------------------------------------------------------------------- */

static void rpg_on_filter(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;

    ui->filter = (rpg_filter)tb_segmented_current(event->widget);
}

static void rpg_on_sort(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;

    ui->sort = (rpg_sort)tb_segmented_current(event->widget);
    rpg_bag_sort(ui->state, ui->sort);
}

static void rpg_on_tidy(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;

    (void)event;
    rpg_bag_sort(ui->state, ui->sort);
}

static void rpg_on_bag_close(const tb_gui_event *event, void *user)
{
    (void)event;
    rpg_ui_back(user);
}

void rpg_ui_update_inventory(rpg_ui *ui)
{
    const rpg_state *const state = ui->state;
    char text[160] = {0};

    if (ui->items_shown == state->items_version)
    {
        return;
    }
    ui->items_shown = state->items_version;
    (void)tb_fmt_buffer(text, sizeof(text), "Attack %d     Defense %d\nWeight %.1f     %d coins",
                        (int)rpg_attack(state), (int)rpg_defense(state), (double)rpg_weight(state),
                        (int)state->coins);
    (void)tb_widget_set_text(ui->parts[RPG_BAG_STATS], text);
}

void rpg_ui_build_inventory(rpg_ui *ui)
{
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_INVENTORY, "Scrim.Frame");
    const tb_widget panel = tb_frame(screen, &(tb_frame_desc){.background = true, .border = true});
    const tb_widget title = rpg_text(panel, "Inventory", "Title.Label");
    const tb_widget worn = tb_frame(panel, NULL);
    const tb_widget worn_title = rpg_text(worn, "WORN", "Eyebrow.Label");
    const tb_widget stats = tb_label(worn, &(tb_label_desc){.text = ""});
    const tb_widget side = tb_frame(panel, NULL);
    const tb_widget filter =
        tb_segmented(side, &(tb_segmented_desc){.values = "All\nGear\nSupplies\nMaterials",
                                                .command = rpg_on_filter,
                                                .user = ui});
    const tb_widget bag = tb_frame(side, NULL);
    const tb_widget sort_label = rpg_text(side, "Sort by", "Secondary.Label");
    const tb_widget sort = tb_segmented(side, &(tb_segmented_desc){.values =
                                                                       "Kind\nName\nValue\nRarity",
                                                                   .command = rpg_on_sort,
                                                                   .user = ui});
    const tb_widget tidy = rpg_button(ui, side, "Tidy", rpg_on_tidy);
    const tb_widget hint =
        rpg_text(panel, "Drag an item, or pick it up with Enter and put it down with Enter.  "
                        "Right-click, or X on a gamepad, for its menu.",
                 "Caption.Label");
    const tb_widget close = rpg_button(ui, panel, "Close", rpg_on_bag_close);
    const tb_widget menu = tb_menu(panel);
    const tb_gui_value first = tb_gui_bool(true);

    tb_widget_set_style(panel, "Panel.Frame");
    (void)tb_grid_row_configure(screen, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(screen, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(panel, NULL);
    (void)tb_grid(title, &(tb_grid_options){.column_span = 2,
                                            .sticky = TB_STICKY_W,
                                            .pady = {0.0f, RPG_GROUP_GAP}});
    (void)tb_grid(worn, &(tb_grid_options){.row = 1,
                                           .sticky = TB_STICKY_N | TB_STICKY_W,
                                           .padx = {0.0f, RPG_GROUP_GAP * 1.5f}});
    (void)tb_grid(side, &(tb_grid_options){.row = 1, .column = 1, .sticky = TB_STICKY_N});
    (void)tb_grid(hint, &(tb_grid_options){.row = 2,
                                           .sticky = TB_STICKY_W,
                                           .column_span = 2,
                                           .pady = {RPG_GROUP_GAP, 0.0f}});
    (void)tb_grid(close, &(tb_grid_options){.row = 3,
                                            .column = 1,
                                            .sticky = TB_STICKY_E,
                                            .pady = {RPG_GAP, 0.0f}});

    /* What is worn: two columns of three, each slot under its name. */
    (void)tb_grid(worn_title, &(tb_grid_options){.column_span = 2,
                                                 .sticky = TB_STICKY_W,
                                                 .pady = {0.0f, RPG_GAP}});
    for (int32_t slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        const tb_widget cell = tb_frame(worn, NULL);
        const tb_widget tile = rpg_tile(ui, cell, RPG_TILE_WORN, slot);
        const tb_widget name =
            rpg_text(cell, rpg_equip_name((rpg_equip_slot)slot), "Caption.Label");
        (void)tb_grid(cell, &(tb_grid_options){.row = 1 + slot / 2,
                                               .column = slot % 2,
                                               .padx = {0.0f, RPG_GAP * 2.0f},
                                               .pady = {0.0f, RPG_GAP}});
        (void)tb_grid(tile, NULL);
        (void)tb_grid(name, &(tb_grid_options){.row = 1, .pady = {3.0f, 0.0f}});
        ui->worn[slot] = tile;
    }
    (void)tb_grid(stats, &(tb_grid_options){.row = 4,
                                            .column_span = 2,
                                            .sticky = TB_STICKY_W,
                                            .pady = {RPG_GAP, 0.0f}});

    /* The bag: its filter above it, and its sorting below. */
    (void)tb_grid(filter, &(tb_grid_options){.column_span = 3,
                                             .sticky = TB_STICKY_W,
                                             .pady = {0.0f, RPG_GAP * 1.5f}});
    (void)tb_grid(bag, &(tb_grid_options){.row = 1, .column_span = 3});
    (void)tb_grid(sort_label, &(tb_grid_options){.row = 2,
                                                 .sticky = TB_STICKY_W,
                                                 .padx = {0.0f, RPG_GAP},
                                                 .pady = {RPG_GAP * 1.5f, 0.0f}});
    (void)tb_grid(sort, &(tb_grid_options){.row = 2,
                                           .column = 1,
                                           .sticky = TB_STICKY_W,
                                           .pady = {RPG_GAP * 1.5f, 0.0f}});
    (void)tb_grid(tidy, &(tb_grid_options){.row = 2,
                                           .column = 2,
                                           .sticky = TB_STICKY_E,
                                           .padx = {RPG_GAP * 1.5f, 0.0f},
                                           .pady = {RPG_GAP * 1.5f, 0.0f}});
    (void)tb_grid_column_configure(side, 2, &(tb_grid_track){.weight = 1.0f});
    for (int32_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        const tb_widget tile = rpg_tile(ui, bag, RPG_TILE_BAG, slot);
        (void)tb_grid(tile, &(tb_grid_options){.row = slot / RPG_BAG_COLUMNS,
                                               .column = slot % RPG_BAG_COLUMNS,
                                               .padx = {0.0f, slot % RPG_BAG_COLUMNS ==
                                                                      RPG_BAG_COLUMNS - 1
                                                                  ? 0.0f
                                                                  : 6.0f},
                                               .pady = {0.0f, 6.0f}});
        ui->bag[slot] = tile;
    }
    (void)tb_widget_set(ui->bag[0], "default_focus", &first);

    (void)tb_menu_add(menu, &(tb_menu_item_desc){.label = "Use",
                                                 .command = rpg_on_menu_act,
                                                 .user = ui});
    (void)tb_menu_add(menu, &(tb_menu_item_desc){.label = "Wear or take off",
                                                 .command = rpg_on_menu_act,
                                                 .user = ui});
    (void)tb_menu_add(menu, &(tb_menu_item_desc){.label = "Throw away",
                                                 .command = rpg_on_menu_drop,
                                                 .user = ui});
    rpg_build_tip(ui, panel);
    ui->parts[RPG_BAG_FILTER] = filter;
    ui->parts[RPG_BAG_SORT] = sort;
    ui->parts[RPG_BAG_TIDY] = tidy;
    ui->parts[RPG_BAG_CLOSE] = close;
    ui->parts[RPG_BAG_MENU] = menu;
    ui->parts[RPG_BAG_STATS] = stats;
}
