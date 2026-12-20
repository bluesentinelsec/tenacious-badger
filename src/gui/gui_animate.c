/* Animation in the retained GUI: a widget's opacity, shift and scale, which
 * drawing and the mouse follow and layout does not; properties moved from
 * one value to another over a time, by the seconds an update is given; and
 * the fades, slides and screen transitions made of them. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>

/* ---------------------------------------------------------------------------
 * A widget's opacity, shift and scale.
 * ------------------------------------------------------------------------- */

static bool tb_gui_node_transformed(const tb_gui_node *node)
{
    return node->opacity != 1.0f || node->scale != 1.0f || node->shift.x != 0.0f ||
           node->shift.y != 0.0f;
}

/* Change a widget's opacity, shift and scale, and keep count of the
 * widgets drawn other than where and as they are laid out: with none, the
 * GUI draws and finds the mouse as it always did, at no cost. */
static void tb_gui_set_transform(tb_gui *gui, tb_gui_node *node, float opacity, tb_vec2 shift,
                                 float scale)
{
    const bool was = tb_gui_node_transformed(node);

    node->opacity = opacity;
    node->shift = shift;
    node->scale = scale;
    const bool is = tb_gui_node_transformed(node);
    if (is && !was)
    {
        gui->transformed_count++;
    }
    else if (was && !is)
    {
        gui->transformed_count--;
    }
}

void tb_gui_transform_forget(tb_gui *gui, uint32_t index)
{
    tb_gui_node *const node = tb_gui_node_at(gui, index);

    tb_gui_set_transform(gui, node, 1.0f, (tb_vec2){0}, 1.0f);
}

bool tb_widget_set_opacity(tb_widget widget, float opacity)
{
    tb_gui_node *const node = tb_gui_node_of(widget);

    TB_ASSERT(!isnan(opacity));
    if (node == NULL)
    {
        return false;
    }
    tb_gui_set_transform(widget.gui, node, fminf(fmaxf(opacity, 0.0f), 1.0f), node->shift,
                         node->scale);
    return true;
}

float tb_widget_opacity(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->opacity : 1.0f;
}

bool tb_widget_set_shift(tb_widget widget, tb_vec2 shift)
{
    tb_gui_node *const node = tb_gui_node_of(widget);

    TB_ASSERT(isfinite(shift.x) && isfinite(shift.y));
    if (node == NULL)
    {
        return false;
    }
    tb_gui_set_transform(widget.gui, node, node->opacity, shift, node->scale);
    return true;
}

tb_vec2 tb_widget_shift(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->shift : (tb_vec2){0};
}

bool tb_widget_set_scale(tb_widget widget, float scale)
{
    tb_gui_node *const node = tb_gui_node_of(widget);

    if (node == NULL || !(scale > 0.0f) || !isfinite(scale))
    {
        return false;
    }
    tb_gui_set_transform(widget.gui, node, node->opacity, node->shift, scale);
    return true;
}

float tb_widget_scale(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->scale : 1.0f;
}

/* The middle of a widget, which its scale is about. */
static tb_vec2 tb_gui_pivot_of(const tb_gui_node *node)
{
    return (tb_vec2){node->rect.x + node->rect.width * 0.5f,
                     node->rect.y + node->rect.height * 0.5f};
}

/* A point as drawn, from where layout has it. */
static tb_vec2 tb_gui_transform_point(const tb_gui_node *node, tb_vec2 pivot, tb_vec2 point)
{
    return (tb_vec2){pivot.x + (point.x - pivot.x) * node->scale + node->shift.x,
                     pivot.y + (point.y - pivot.y) * node->scale + node->shift.y};
}

static tb_canvas_rect tb_gui_transform_rect(const tb_gui_node *node, tb_vec2 pivot,
                                            tb_canvas_rect rect)
{
    const tb_vec2 corner = tb_gui_transform_point(node, pivot, (tb_vec2){rect.x, rect.y});

    return (tb_canvas_rect){corner.x, corner.y, rect.width * node->scale,
                            rect.height * node->scale};
}

tb_vec2 tb_gui_untransform(const tb_gui_node *node, tb_vec2 point)
{
    const tb_vec2 pivot = tb_gui_pivot_of(node);

    return (tb_vec2){pivot.x + (point.x - node->shift.x - pivot.x) / node->scale,
                     pivot.y + (point.y - node->shift.y - pivot.y) / node->scale};
}

/* A point of the GUI as a widget's layout has it: its ancestors' shifts
 * and scales undone from the outermost in, then its own. */
tb_vec2 tb_gui_point_in(tb_gui *gui, uint32_t index, tb_vec2 point)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, index);

    if (node->parent != TB_GUI_NO_NODE)
    {
        point = tb_gui_point_in(gui, node->parent, point);
    }
    return tb_gui_node_transformed(node) ? tb_gui_untransform(node, point) : point;
}

tb_vec2 tb_widget_point(tb_widget widget, tb_vec2 point)
{
    if (tb_gui_node_of(widget) == NULL || widget.gui->transformed_count == 0)
    {
        return point;
    }
    return tb_gui_point_in(widget.gui, widget.index, point);
}

void tb_gui_transform_commands(tb_gui *gui, uint32_t index, size_t first, tb_canvas_rect clip)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, index);
    const tb_vec2 pivot = tb_gui_pivot_of(node);

    if (!tb_gui_node_transformed(node))
    {
        return;
    }
    for (size_t at = first; at < gui->paint.count; at++)
    {
        tb_ui_command *const command = &gui->paint.commands[at];

        command->rect = tb_gui_transform_rect(node, pivot, command->rect);
        command->from = tb_gui_transform_point(node, pivot, command->from);
        command->to = tb_gui_transform_point(node, pivot, command->to);
        command->radius *= node->scale;
        command->thickness *= node->scale;
        command->font_size *= node->scale;
        command->wrap_width *= node->scale;
        command->color.w *= node->opacity;
        /* What it was seen through moves with it, and it is still seen
         * only through the widgets it is in, which did not move. */
        command->clip =
            tb_ui_rect_intersect(tb_gui_transform_rect(node, pivot, command->clip), clip);
    }
}

/* ---------------------------------------------------------------------------
 * Easing.
 * ------------------------------------------------------------------------- */

#define TB_GUI_BACK_OVERSHOOT 1.70158f
#define TB_GUI_BOUNCE_FACTOR 7.5625f
#define TB_GUI_BOUNCE_SPAN 2.75f
#define TB_GUI_ELASTIC_PERIOD 0.3f
#define TB_GUI_TWO_PI 6.28318530718f

static float tb_gui_bounce(float t)
{
    if (t < 1.0f / TB_GUI_BOUNCE_SPAN)
    {
        return TB_GUI_BOUNCE_FACTOR * t * t;
    }
    if (t < 2.0f / TB_GUI_BOUNCE_SPAN)
    {
        const float into = t - 1.5f / TB_GUI_BOUNCE_SPAN;
        return TB_GUI_BOUNCE_FACTOR * into * into + 0.75f;
    }
    if (t < 2.5f / TB_GUI_BOUNCE_SPAN)
    {
        const float into = t - 2.25f / TB_GUI_BOUNCE_SPAN;
        return TB_GUI_BOUNCE_FACTOR * into * into + 0.9375f;
    }
    const float into = t - 2.625f / TB_GUI_BOUNCE_SPAN;
    return TB_GUI_BOUNCE_FACTOR * into * into + 0.984375f;
}

float tb_gui_ease_at(tb_gui_ease ease, float t)
{
    const float at = fminf(fmaxf(t, 0.0f), 1.0f);
    const float left = 1.0f - at;

    if (at <= 0.0f)
    {
        return 0.0f;
    }
    if (at >= 1.0f)
    {
        return 1.0f;
    }
    switch (ease)
    {
    case TB_GUI_EASE_OUT:
        return 1.0f - left * left * left;
    case TB_GUI_EASE_IN:
        return at * at * at;
    case TB_GUI_EASE_IN_OUT:
        return at < 0.5f ? 4.0f * at * at * at : 1.0f - 4.0f * left * left * left;
    case TB_GUI_EASE_OUT_BACK:
        return 1.0f + (TB_GUI_BACK_OVERSHOOT + 1.0f) * (at - 1.0f) * (at - 1.0f) * (at - 1.0f) +
               TB_GUI_BACK_OVERSHOOT * (at - 1.0f) * (at - 1.0f);
    case TB_GUI_EASE_OUT_BOUNCE:
        return tb_gui_bounce(at);
    case TB_GUI_EASE_OUT_ELASTIC:
        return powf(2.0f, -10.0f * at) * sinf((at - TB_GUI_ELASTIC_PERIOD * 0.25f) * TB_GUI_TWO_PI /
                                              TB_GUI_ELASTIC_PERIOD) +
               1.0f;
    case TB_GUI_EASE_LINEAR:
    case TB_GUI_EASE_COUNT:
        break;
    }
    return at;
}

/* ---------------------------------------------------------------------------
 * Animations.
 * ------------------------------------------------------------------------- */

struct tb_gui_animation
{
    uint32_t generation; /* of the slot; another for each animation it holds */
    bool active;
    bool started; /* its delay has passed, and its start value was read */
    tb_widget widget;
    const tb_gui_property *property; /* of the widget's kind, or a common one: static */
    tb_gui_value from;
    tb_gui_value to;
    bool has_from;
    double duration;
    double delay;
    double elapsed; /* since it was let go, by its `after` */
    tb_gui_ease ease;
    int32_t repeat;
    bool yoyo;
    bool backward; /* a yoyo's run back */
    tb_animation after;
    tb_animation_done *done;
    void *user;
};

static tb_gui_animation *tb_gui_animation_of(tb_animation animation)
{
    if (animation.gui == NULL || animation.index >= animation.gui->animation_capacity)
    {
        return NULL;
    }
    tb_gui_animation *const found = &animation.gui->animations[animation.index];
    return found->active && found->generation == animation.generation ? found : NULL;
}

static bool tb_gui_animates(tb_gui_type type)
{
    return type == TB_GUI_TYPE_FLOAT || type == TB_GUI_TYPE_VEC2 || type == TB_GUI_TYPE_COLOR;
}

/* Whether a value of a type that animates is one a property can be set to
 * on the way: every number in it finite. */
static bool tb_gui_animated_value_is_finite(const tb_gui_value *value)
{
    if (value->type == TB_GUI_TYPE_FLOAT)
    {
        return isfinite(value->number);
    }
    if (value->type == TB_GUI_TYPE_VEC2)
    {
        return isfinite(value->vec2.x) && isfinite(value->vec2.y);
    }
    if (value->type == TB_GUI_TYPE_COLOR)
    {
        return isfinite(value->color.x) && isfinite(value->color.y) && isfinite(value->color.z) &&
               isfinite(value->color.w);
    }
    return false;
}

static float tb_gui_lerp(float from, float to, float t)
{
    return from + (to - from) * t;
}

static tb_gui_value tb_gui_value_between(const tb_gui_value *from, const tb_gui_value *to, float t)
{
    tb_gui_value value = *to;

    if (to->type == TB_GUI_TYPE_FLOAT)
    {
        value.number = tb_gui_lerp(from->number, to->number, t);
    }
    else if (to->type == TB_GUI_TYPE_VEC2)
    {
        value.vec2 = (tb_vec2){tb_gui_lerp(from->vec2.x, to->vec2.x, t),
                               tb_gui_lerp(from->vec2.y, to->vec2.y, t)};
    }
    else
    {
        value.color = (tb_vec4){
            tb_gui_lerp(from->color.x, to->color.x, t), tb_gui_lerp(from->color.y, to->color.y, t),
            tb_gui_lerp(from->color.z, to->color.z, t), tb_gui_lerp(from->color.w, to->color.w, t)};
    }
    return value;
}

/* End an animation: its slot is free, its handles are stale, and its
 * callback hears how it ended. The callback is called last, since it may
 * start another animation in the slot. */
static void tb_gui_animation_end(tb_gui *gui, tb_gui_animation *animation, bool finished)
{
    const tb_widget widget = animation->widget;
    tb_animation_done *const done = animation->done;
    void *const user = animation->user;

    animation->active = false;
    animation->generation = animation->generation == UINT32_MAX ? 1u : animation->generation + 1u;
    gui->animation_count--;
    if (done != NULL && tb_widget_alive(widget))
    {
        done(widget, finished, user);
    }
}

static tb_gui_animation *tb_gui_animation_take(tb_gui *gui, uint32_t *index)
{
    for (size_t at = 0; at < gui->animation_capacity; at++)
    {
        if (!gui->animations[at].active)
        {
            *index = (uint32_t)at;
            return &gui->animations[at];
        }
    }
    const size_t before = gui->animation_capacity;
    const size_t grown = before == 0 ? 16u : before * 2u;
    gui->animations =
        tb_blocks_realloc_array(&gui->blocks, gui->animations, grown, sizeof(*gui->animations));
    for (size_t at = before; at < grown; at++)
    {
        gui->animations[at] = (tb_gui_animation){.generation = 1u};
    }
    gui->animation_capacity = grown;
    *index = (uint32_t)before;
    return &gui->animations[before];
}

tb_animation tb_widget_animate(tb_widget widget, const tb_animation_desc *desc)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    tb_gui *const gui = widget.gui;
    uint32_t index = 0;

    TB_ASSERT(desc != NULL);
    TB_ASSERT(desc->property != NULL);
    if (node == NULL)
    {
        return TB_ANIMATION_NONE;
    }
    const tb_gui_property *const property = tb_gui_property_find(node, desc->property);
    if (property == NULL || !tb_gui_animates(property->type) || desc->to.type != property->type ||
        !tb_gui_animated_value_is_finite(&desc->to) ||
        (desc->has_from &&
         (desc->from.type != property->type || !tb_gui_animated_value_is_finite(&desc->from))) ||
        !(desc->duration >= 0.0) || !(desc->delay >= 0.0))
    {
        return TB_ANIMATION_NONE;
    }
    /* One animation moves a property of a widget: the one before it ends
     * where it is, and this one goes on from there. One that waits for
     * another to end replaces nothing yet: a fade in, then a fade out, are
     * two animations of one property, one after the other. */
    for (size_t at = 0; at < gui->animation_capacity && !tb_animation_running(desc->after); at++)
    {
        tb_gui_animation *const running = &gui->animations[at];
        if (running->active && running->property == property &&
            tb_widget_equal(running->widget, widget))
        {
            tb_gui_animation_end(gui, running, false);
        }
    }
    if (!tb_widget_alive(widget))
    {
        /* The callback of the one replaced destroyed it. */
        return TB_ANIMATION_NONE;
    }
    tb_gui_animation *const animation = tb_gui_animation_take(gui, &index);
    const uint32_t generation = animation->generation;
    *animation = (tb_gui_animation){.generation = generation,
                                    .active = true,
                                    .widget = widget,
                                    .property = property,
                                    .from = desc->from,
                                    .to = desc->to,
                                    .has_from = desc->has_from,
                                    .duration = desc->duration > 0.0 ? desc->duration
                                                                     : TB_GUI_ANIMATION_SECONDS,
                                    .delay = desc->delay,
                                    .ease = desc->ease,
                                    .repeat = desc->repeat,
                                    .yoyo = desc->yoyo,
                                    .after = desc->after,
                                    .done = desc->done,
                                    .user = desc->user};
    gui->animation_count++;
    return (tb_animation){gui, index, generation};
}

bool tb_animation_running(tb_animation animation)
{
    return tb_gui_animation_of(animation) != NULL;
}

/* Set an animation's property to a part of its way. */
static void tb_gui_animation_apply(tb_gui_animation *animation, float progress)
{
    const float along = animation->backward ? 1.0f - progress : progress;
    const tb_gui_value value = along >= 1.0f ? animation->to
                               : along <= 0.0f
                                   ? animation->from
                                   : tb_gui_value_between(&animation->from, &animation->to, along);

    (void)tb_widget_set(animation->widget, animation->property->name, &value);
}

/* Read where a property is, as an animation's start. */
static void tb_gui_animation_begin(tb_gui_animation *animation)
{
    animation->started = true;
    if (!animation->has_from)
    {
        tb_gui_value current = {0};
        animation->from = animation->to;
        if (tb_widget_get(animation->widget, animation->property->name, &current) &&
            current.type == animation->to.type)
        {
            animation->from = current;
        }
        animation->has_from = true;
    }
}

bool tb_animation_stop(tb_animation animation, bool finish)
{
    tb_gui_animation *const found = tb_gui_animation_of(animation);

    if (found == NULL)
    {
        return false;
    }
    if (finish && tb_widget_alive(found->widget))
    {
        tb_gui_animation_begin(found);
        found->backward = false;
        tb_gui_animation_apply(found, 1.0f);
    }
    /* Setting the property may have run a callback that ended it. */
    if (tb_gui_animation_of(animation) != NULL)
    {
        tb_gui_animation_end(animation.gui, found, finish);
    }
    return true;
}

size_t tb_widget_stop_animations(tb_widget widget, bool finish)
{
    tb_gui *const gui = widget.gui;
    size_t stopped = 0;

    if (tb_gui_node_of(widget) == NULL)
    {
        return 0;
    }
    for (size_t at = 0; at < gui->animation_capacity; at++)
    {
        const tb_gui_animation *const running = &gui->animations[at];
        if (running->active && tb_widget_equal(running->widget, widget) &&
            tb_animation_stop((tb_animation){gui, (uint32_t)at, running->generation}, finish))
        {
            stopped++;
        }
    }
    return stopped;
}

size_t tb_gui_animation_count(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->animation_count;
}

void tb_gui_animations_free(tb_gui *gui)
{
    tb_blocks_free(&gui->blocks, gui->animations);
    gui->animations = NULL;
    gui->animation_capacity = 0;
    gui->animation_count = 0;
}

/* Move one animation on by the seconds of an update. Returns the seconds
 * left over when it ended, which the one that waits for it begins with. */
static void tb_gui_animation_advance(tb_gui *gui, size_t at, double seconds)
{
    tb_gui_animation *animation = &gui->animations[at];
    const uint32_t generation = animation->generation;

    if (!tb_widget_alive(animation->widget))
    {
        /* Its widget went: so does it, unheard. */
        animation->done = NULL;
        tb_gui_animation_end(gui, animation, false);
        return;
    }
    if (tb_animation_running(animation->after))
    {
        return;
    }
    animation->elapsed += seconds;
    if (animation->elapsed < animation->delay)
    {
        return;
    }
    if (!animation->started)
    {
        /* Its turn has come: whatever else moves its property ends where
         * it is, as when an animation is started in the ordinary way. */
        const tb_widget widget = animation->widget;
        const tb_gui_property *const property = animation->property;
        for (size_t other = 0; other < gui->animation_capacity; other++)
        {
            tb_gui_animation *const running = &gui->animations[other];
            if (other != at && running->active && running->started &&
                running->property == property && tb_widget_equal(running->widget, widget))
            {
                tb_gui_animation_end(gui, running, false);
            }
        }
        animation = &gui->animations[at];
        if (!animation->active || animation->generation != generation ||
            !tb_widget_alive(animation->widget))
        {
            return;
        }
        tb_gui_animation_begin(animation);
    }
    double run = (animation->elapsed - animation->delay) / animation->duration;
    /* A run that ended is followed by the next, as often as it repeats. */
    while (run >= 1.0 && animation->repeat != 0)
    {
        run -= 1.0;
        animation->elapsed -= animation->duration;
        animation->backward = animation->yoyo && !animation->backward;
        if (animation->repeat > 0)
        {
            animation->repeat--;
        }
    }
    const bool ended = run >= 1.0;
    tb_gui_animation_apply(animation, ended ? 1.0f : tb_gui_ease_at(animation->ease, (float)run));
    /* Setting the property may have run code that ended it, or grown the
     * animations. */
    animation = &gui->animations[at];
    if (ended && animation->active && animation->generation == generation)
    {
        tb_gui_animation_end(gui, animation, true);
    }
}

void tb_gui_animations_update(tb_gui *gui, double seconds)
{
    if (gui->animation_count == 0)
    {
        return;
    }
    /* Those started by a callback wait for the next update. */
    const size_t capacity = gui->animation_capacity;
    for (size_t at = 0; at < capacity; at++)
    {
        if (gui->animations[at].active)
        {
            tb_gui_animation_advance(gui, at, seconds);
        }
    }
}

/* ---------------------------------------------------------------------------
 * The productivity layer: fades, slides, and screens that give way.
 * ------------------------------------------------------------------------- */

tb_animation tb_widget_fade(tb_widget widget, float opacity, double seconds)
{
    return tb_widget_animate(widget, &(tb_animation_desc){.property = "opacity",
                                                          .to = tb_gui_float(opacity),
                                                          .duration = seconds});
}

tb_animation tb_widget_slide_in(tb_widget widget, tb_vec2 from, double seconds)
{
    return tb_widget_animate(widget, &(tb_animation_desc){.property = "shift",
                                                          .from = tb_gui_vec2(from),
                                                          .has_from = true,
                                                          .to = tb_gui_vec2((tb_vec2){0}),
                                                          .duration = seconds});
}

/* The screen that left is hidden, and is as it was for the next time it is
 * shown. */
static void tb_gui_transition_gone(tb_widget widget, bool finished, void *user)
{
    (void)user;
    if (!finished)
    {
        return;
    }
    tb_widget_set_visible(widget, false);
    (void)tb_widget_set_opacity(widget, 1.0f);
    (void)tb_widget_set_shift(widget, (tb_vec2){0});
    (void)tb_widget_set_scale(widget, 1.0f);
}

/* How far a screen travels: the size of the one that has one. */
static tb_vec2 tb_gui_transition_travel(tb_widget from, tb_widget to, tb_gui_transition how)
{
    const tb_canvas_rect rect = tb_widget_alive(to) && tb_widget_rect(to).width > 0.0f
                                    ? tb_widget_rect(to)
                                    : tb_widget_rect(from);

    switch (how)
    {
    case TB_GUI_TRANSITION_LEFT:
        return (tb_vec2){rect.width, 0.0f};
    case TB_GUI_TRANSITION_RIGHT:
        return (tb_vec2){-rect.width, 0.0f};
    case TB_GUI_TRANSITION_UP:
        return (tb_vec2){0.0f, rect.height};
    case TB_GUI_TRANSITION_DOWN:
        return (tb_vec2){0.0f, -rect.height};
    case TB_GUI_TRANSITION_FADE:
    case TB_GUI_TRANSITION_ZOOM:
    case TB_GUI_TRANSITION_COUNT:
        break;
    }
    return (tb_vec2){0};
}

#define TB_GUI_ZOOM_FROM 0.92f

tb_animation tb_gui_transition_between(tb_widget from, tb_widget to, tb_gui_transition how,
                                       double seconds)
{
    const bool leaves = tb_widget_alive(from);
    const bool comes = tb_widget_alive(to) && !tb_widget_equal(from, to);
    const bool slides = how == TB_GUI_TRANSITION_LEFT || how == TB_GUI_TRANSITION_RIGHT ||
                        how == TB_GUI_TRANSITION_UP || how == TB_GUI_TRANSITION_DOWN;
    const tb_vec2 travel = tb_gui_transition_travel(from, to, how);
    tb_animation last = TB_ANIMATION_NONE;

    /* A time no animation takes changes nothing: neither screen is shown,
     * hidden or faded for an animation that would be refused. */
    if (!(seconds >= 0.0))
    {
        return TB_ANIMATION_NONE;
    }
    if (comes)
    {
        tb_widget_set_visible(to, true);
        if (leaves)
        {
            /* The focus goes with the screen: to the one that comes, when
             * it was in the one that leaves. The screen is placed first,
             * since the focus is given only to what is shown. */
            tb_gui_layout(to.gui);
            for (tb_widget at = to.gui->focus; tb_widget_alive(at); at = tb_widget_parent(at))
            {
                if (tb_widget_equal(at, from))
                {
                    (void)tb_widget_focus_default(to);
                    break;
                }
            }
        }
        if (slides)
        {
            (void)tb_widget_set_opacity(to, 1.0f);
            last = tb_widget_slide_in(to, travel, seconds);
        }
        else
        {
            (void)tb_widget_set_opacity(to, 0.0f);
            last = tb_widget_fade(to, 1.0f, seconds);
        }
        if (how == TB_GUI_TRANSITION_ZOOM)
        {
            (void)tb_widget_animate(to, &(tb_animation_desc){.property = "scale",
                                                             .from = tb_gui_float(TB_GUI_ZOOM_FROM),
                                                             .has_from = true,
                                                             .to = tb_gui_float(1.0f),
                                                             .duration = seconds});
        }
    }
    if (leaves)
    {
        if (slides)
        {
            last = tb_widget_animate(
                from, &(tb_animation_desc){.property = "shift",
                                           .to = tb_gui_vec2((tb_vec2){-travel.x, -travel.y}),
                                           .duration = seconds,
                                           .done = tb_gui_transition_gone});
        }
        else
        {
            last = tb_widget_animate(from, &(tb_animation_desc){.property = "opacity",
                                                                .to = tb_gui_float(0.0f),
                                                                .duration = seconds,
                                                                .done = tb_gui_transition_gone});
        }
    }
    return last;
}
