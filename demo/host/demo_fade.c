/* A fade to black and back, eased over a time. */
#include "demo_fade.h"

static const char *const demo_easing_names[DEMO_EASING_COUNT] = {"linear", "smooth", "cubic"};

double demo_ease(demo_easing easing, double share)
{
    double t = share;

    if (t <= 0.0)
    {
        return 0.0;
    }
    if (t >= 1.0)
    {
        return 1.0;
    }
    switch (easing)
    {
    case DEMO_EASING_SMOOTH:
        return t * t * (3.0 - 2.0 * t);
    case DEMO_EASING_CUBIC:
        if (t < 0.5)
        {
            return 4.0 * t * t * t;
        }
        t = 2.0 * t - 2.0;
        return 1.0 + t * t * t / 2.0;
    case DEMO_EASING_LINEAR:
    case DEMO_EASING_COUNT:
        break;
    }
    return t;
}

double demo_fade_darkness(const demo_fade *fade)
{
    if (fade->seconds <= 0.0 || fade->elapsed >= fade->seconds)
    {
        return fade->to;
    }
    const double eased = demo_ease(fade->easing, fade->elapsed / fade->seconds);
    return fade->from + (fade->to - fade->from) * eased;
}

void demo_fade_start(demo_fade *fade, double to, double seconds, demo_easing easing)
{
    const double now = demo_fade_darkness(fade);

    fade->from = now;
    fade->to = to;
    fade->seconds = seconds > 0.0 ? seconds : 0.0;
    fade->elapsed = 0.0;
    fade->easing = easing;
}

void demo_fade_advance(demo_fade *fade, double seconds)
{
    if (seconds > 0.0)
    {
        fade->elapsed += seconds;
    }
}

bool demo_fade_done(const demo_fade *fade)
{
    return fade->seconds <= 0.0 || fade->elapsed >= fade->seconds;
}

const char *demo_easing_name(demo_easing easing)
{
    if (easing >= DEMO_EASING_COUNT)
    {
        return "";
    }
    return demo_easing_names[easing];
}
