/* A fade to black and back, eased over a time. */
#include "host_fade.h"

static const char *const tb_host_easing_names[TB_HOST_EASING_COUNT] = {"linear", "smooth", "cubic"};

double tb_host_ease(tb_host_easing easing, double share)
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
    case TB_HOST_EASING_SMOOTH:
        return t * t * (3.0 - 2.0 * t);
    case TB_HOST_EASING_CUBIC:
        if (t < 0.5)
        {
            return 4.0 * t * t * t;
        }
        t = 2.0 * t - 2.0;
        return 1.0 + t * t * t / 2.0;
    case TB_HOST_EASING_LINEAR:
    case TB_HOST_EASING_COUNT:
        break;
    }
    return t;
}

double tb_host_fade_darkness(const tb_host_fade *fade)
{
    if (fade->seconds <= 0.0 || fade->elapsed >= fade->seconds)
    {
        return fade->to;
    }
    const double eased = tb_host_ease(fade->easing, fade->elapsed / fade->seconds);
    return fade->from + (fade->to - fade->from) * eased;
}

void tb_host_fade_start(tb_host_fade *fade, double to, double seconds, tb_host_easing easing)
{
    const double now = tb_host_fade_darkness(fade);

    fade->from = now;
    fade->to = to;
    fade->seconds = seconds > 0.0 ? seconds : 0.0;
    fade->elapsed = 0.0;
    fade->easing = easing;
}

void tb_host_fade_advance(tb_host_fade *fade, double seconds)
{
    if (seconds > 0.0)
    {
        fade->elapsed += seconds;
    }
}

bool tb_host_fade_done(const tb_host_fade *fade)
{
    return fade->seconds <= 0.0 || fade->elapsed >= fade->seconds;
}

const char *tb_host_easing_name(tb_host_easing easing)
{
    if (easing >= TB_HOST_EASING_COUNT)
    {
        return "";
    }
    return tb_host_easing_names[easing];
}
