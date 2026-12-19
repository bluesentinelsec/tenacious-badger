/* A frame's fade, and the transition made of two. */
#include "badger/fade.h"

#include "badger/assert.h"

static const char *const tb_fade_ease_names[TB_FADE_EASE_COUNT] = {"smooth", "linear", "cubic"};

double tb_fade_ease_at(tb_fade_ease ease, double share)
{
    double t = share;

    if (!(t > 0.0))
    {
        return 0.0;
    }
    if (t >= 1.0)
    {
        return 1.0;
    }
    switch (ease)
    {
    case TB_FADE_EASE_SMOOTH:
        return t * t * (3.0 - 2.0 * t);
    case TB_FADE_EASE_CUBIC:
        if (t < 0.5)
        {
            return 4.0 * t * t * t;
        }
        t = 2.0 * t - 2.0;
        return 1.0 + t * t * t / 2.0;
    case TB_FADE_EASE_LINEAR:
    case TB_FADE_EASE_COUNT:
        break;
    }
    return t;
}

const char *tb_fade_ease_name(tb_fade_ease ease)
{
    if ((unsigned)ease >= TB_FADE_EASE_COUNT)
    {
        return "";
    }
    return tb_fade_ease_names[ease];
}

bool tb_fade_done(const tb_fade *fade)
{
    TB_ASSERT(fade != NULL);
    return fade->seconds <= 0.0 || fade->elapsed >= fade->seconds;
}

double tb_fade_cover(const tb_fade *fade)
{
    TB_ASSERT(fade != NULL);
    if (tb_fade_done(fade))
    {
        return fade->to;
    }
    const double share = fade->elapsed / fade->seconds;
    const double eased = fade->curve != NULL ? fade->curve(fade->curve_user, share)
                                             : tb_fade_ease_at(fade->ease, share);
    return fade->from + (fade->to - fade->from) * eased;
}

void tb_fade_start(tb_fade *fade, double to, double seconds, tb_fade_ease ease)
{
    TB_ASSERT(fade != NULL);
    const double now = tb_fade_cover(fade);

    fade->from = now;
    fade->to = to;
    fade->seconds = seconds > 0.0 ? seconds : 0.0;
    fade->elapsed = 0.0;
    fade->ease = ease;
}

void tb_fade_advance(tb_fade *fade, double seconds)
{
    TB_ASSERT(fade != NULL);
    if (seconds > 0.0)
    {
        fade->elapsed += seconds;
    }
}

bool tb_fade_covered(const tb_fade *fade)
{
    return tb_fade_done(fade) && fade->to >= 1.0;
}

tb_vec4 tb_fade_color(const tb_fade *fade)
{
    const double cover = tb_fade_cover(fade);
    tb_vec4 color = fade->color;

    if (!(cover > 0.0))
    {
        color.w = 0.0f;
        return color;
    }
    color.w *= cover < 1.0 ? (float)cover : 1.0f;
    return color;
}

void tb_fade_draw(const tb_fade *fade, tb_renderer *renderer, const tb_viewport *viewport)
{
    TB_ASSERT(fade != NULL && renderer != NULL);
    const tb_vec4 color = tb_fade_color(fade);
    tb_canvas_view view = tb_canvas_view_pixels();
    tb_canvas_rect rect = {0};

    if (viewport != NULL)
    {
        view = tb_canvas_view_viewport(viewport);
        rect.width = viewport->size.x;
        rect.height = viewport->size.y;
    }
    else
    {
        uint32_t width = 0;
        uint32_t height = 0;

        tb_renderer_size(renderer, &width, &height);
        rect.width = (float)width;
        rect.height = (float)height;
    }
    tb_canvas_set_view(renderer, &view);
    if (color.w > 0.0f)
    {
        tb_canvas_fill_rect(renderer, rect, color);
    }
}

/* ---------------------------------------------------------------------------
 * A transition.
 * ------------------------------------------------------------------------- */

void tb_fade_transition_start(tb_fade_transition *transition, const tb_fade_transition_desc *desc)
{
    TB_ASSERT(transition != NULL && desc != NULL);
    const tb_vec4 black = {0.0f, 0.0f, 0.0f, 1.0f};

    transition->fade.color = desc->color.w > 0.0f ? desc->color : black;
    tb_fade_start(&transition->fade, 1.0, desc->out_seconds, desc->ease);
    transition->phase = TB_FADE_TRANSITION_OUT;
    transition->in_seconds = desc->in_seconds;
    transition->swap = desc->swap;
    transition->user = desc->user;
    transition->swapped = false;
}

bool tb_fade_transition_advance(tb_fade_transition *transition, double seconds)
{
    TB_ASSERT(transition != NULL);
    if (transition->phase == TB_FADE_TRANSITION_IDLE)
    {
        return false;
    }
    if (transition->swapped)
    {
        /* The time since the swap was the swap's own. */
        transition->swapped = false;
    }
    else
    {
        tb_fade_advance(&transition->fade, seconds);
    }
    if (transition->phase == TB_FADE_TRANSITION_OUT && tb_fade_covered(&transition->fade))
    {
        tb_fade_swap *const swap = transition->swap;

        transition->phase = TB_FADE_TRANSITION_IN;
        transition->swapped = true;
        tb_fade_start(&transition->fade, 0.0, transition->in_seconds, transition->fade.ease);
        /* Last, so that a swap may start the next transition. */
        if (swap != NULL)
        {
            swap(transition->user);
        }
        return transition->phase != TB_FADE_TRANSITION_IDLE;
    }
    if (transition->phase == TB_FADE_TRANSITION_IN && tb_fade_done(&transition->fade))
    {
        transition->phase = TB_FADE_TRANSITION_IDLE;
        return false;
    }
    return true;
}

bool tb_fade_transition_active(const tb_fade_transition *transition)
{
    TB_ASSERT(transition != NULL);
    return transition->phase != TB_FADE_TRANSITION_IDLE;
}
