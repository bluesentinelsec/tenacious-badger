/* The player of a sheet's animation: the time of one animation, kept as the
 * step it shows and how long that step has shown, and moved on a step at a
 * time. It reads the sheet through the sheet's public functions alone. */
#include "badger/sprite.h"

#include "badger/assert.h"

#include <math.h>

/* Milliseconds a second: a step's duration is in milliseconds. */
#define TB_SPRITE_PLAYER_MILLISECONDS 1000.0

static double tb_sprite_player_step_seconds(const tb_sprite_animation *animation, size_t step)
{
    return (double)animation->steps[step].duration_ms / TB_SPRITE_PLAYER_MILLISECONDS;
}

static const tb_sprite_animation *tb_sprite_player_animation(const tb_sprite_player *player)
{
    if (player->sheet == NULL || player->animation == TB_SPRITE_NONE)
    {
        return NULL;
    }
    return tb_sprite_sheet_animation(player->sheet, player->animation);
}

/* Whether a step is passed twice in one round of a ping-pong: every step
 * but the two ends, which are not repeated. */
static bool tb_sprite_player_is_inner(const tb_sprite_animation *animation, size_t step)
{
    return step > 0 && step + 1 < animation->step_count;
}

/* How long one round of an animation takes before it is where it began,
 * and how often it comes to the marked frame in it. A round of none, for an
 * animation that plays once. */
static double tb_sprite_player_round(const tb_sprite_player *player,
                                     const tb_sprite_animation *animation, uint32_t *marks)
{
    double seconds = 0.0;

    *marks = 0;
    if (player->loop == TB_SPRITE_ONCE)
    {
        return 0.0;
    }
    for (size_t step = 0; step < animation->step_count; step++)
    {
        const bool twice =
            player->loop == TB_SPRITE_PING_PONG && tb_sprite_player_is_inner(animation, step);
        const uint32_t times = twice ? 2u : 1u;

        seconds += tb_sprite_player_step_seconds(animation, step) * (double)times;
        if (animation->steps[step].frame == player->mark)
        {
            *marks += times;
        }
    }
    return seconds;
}

static void tb_sprite_player_count(uint32_t *count, double more)
{
    const double sum = (double)*count + more;

    *count = sum >= (double)UINT32_MAX ? UINT32_MAX : (uint32_t)sum;
}

/* Go from the step shown to the one after it, as the loop says. */
static void tb_sprite_player_next(tb_sprite_player *player, const tb_sprite_animation *animation,
                                  tb_sprite_player_report *report)
{
    const size_t last = animation->step_count - 1;
    const size_t before = player->step;
    bool looped = false;

    switch (player->loop)
    {
    case TB_SPRITE_ONCE:
        if (player->step == last)
        {
            player->has_ended = true;
            player->step_seconds = tb_sprite_player_step_seconds(animation, last);
            report->events |= TB_SPRITE_PLAYER_ENDED;
            return;
        }
        player->step++;
        break;
    case TB_SPRITE_PING_PONG:
        if (last == 0)
        {
            looped = true;
            break;
        }
        if (!player->is_backward)
        {
            player->step++;
            player->is_backward = player->step == last;
            break;
        }
        player->step--;
        if (player->step == 0)
        {
            player->is_backward = false;
            looped = true;
        }
        break;
    case TB_SPRITE_LOOP:
    case TB_SPRITE_LOOP_COUNT:
        if (player->step == last)
        {
            player->step = 0;
            looped = true;
            break;
        }
        player->step++;
        break;
    }
    player->step_seconds = 0.0;
    if (looped)
    {
        report->events |= TB_SPRITE_PLAYER_LOOPED;
        tb_sprite_player_count(&report->loops, 1.0);
    }
    if (player->step != before)
    {
        report->events |= TB_SPRITE_PLAYER_STEPPED;
    }
    if (animation->steps[player->step].frame == player->mark)
    {
        report->events |= TB_SPRITE_PLAYER_MARKED;
        tb_sprite_player_count(&report->marks, 1.0);
    }
}

void tb_sprite_player_start(tb_sprite_player *player, const tb_sprite_sheet *sheet,
                            size_t animation)
{
    TB_ASSERT(player != NULL && sheet != NULL);
    TB_ASSERT_MSG(animation < tb_sprite_sheet_animation_count(sheet), "an animation of the sheet");
    player->sheet = sheet;
    player->animation = animation;
    player->step = 0;
    player->step_seconds = 0.0;
    player->loop = tb_sprite_sheet_animation(sheet, animation)->loop;
    player->is_backward = false;
    player->has_ended = false;
}

bool tb_sprite_player_play(tb_sprite_player *player, const tb_sprite_sheet *sheet, const char *name)
{
    TB_ASSERT(player != NULL && sheet != NULL && name != NULL);
    const size_t animation = tb_sprite_sheet_find_animation(sheet, name);

    if (animation == TB_SPRITE_NONE)
    {
        return false;
    }
    if (player->sheet == sheet && player->animation == animation && !player->has_ended)
    {
        return true;
    }
    tb_sprite_player_start(player, sheet, animation);
    return true;
}

uint32_t tb_sprite_player_advance(tb_sprite_player *player, double seconds,
                                  tb_sprite_player_report *report)
{
    tb_sprite_player_report happened = {0};
    uint32_t marks_a_round = 0;

    TB_ASSERT(player != NULL);
    TB_ASSERT_MSG(player->speed >= 0.0, "a speed of 0 or more");
    const tb_sprite_animation *const animation = tb_sprite_player_animation(player);
    double remaining = seconds > 0.0 ? seconds * player->speed : 0.0;

    if (animation == NULL || player->has_ended || !(remaining > 0.0))
    {
        if (report != NULL)
        {
            *report = happened;
        }
        return 0;
    }
    /* Whole rounds leave the player where it is: only what they did is
     * counted, so that a time of any length takes a round's steps at most. */
    const double round = tb_sprite_player_round(player, animation, &marks_a_round);
    if (round > 0.0 && remaining >= round)
    {
        const double rounds = floor(remaining / round);

        remaining -= rounds * round;
        happened.events |= TB_SPRITE_PLAYER_LOOPED;
        tb_sprite_player_count(&happened.loops, rounds);
        if (marks_a_round > 0)
        {
            happened.events |= TB_SPRITE_PLAYER_MARKED;
            tb_sprite_player_count(&happened.marks, rounds * (double)marks_a_round);
        }
    }
    while (remaining > 0.0 && !player->has_ended)
    {
        const double left =
            tb_sprite_player_step_seconds(animation, player->step) - player->step_seconds;

        if (remaining < left)
        {
            player->step_seconds += remaining;
            break;
        }
        remaining -= left;
        tb_sprite_player_next(player, animation, &happened);
    }
    if (report != NULL)
    {
        *report = happened;
    }
    return happened.events;
}

const tb_sprite_frame *tb_sprite_player_frame(const tb_sprite_player *player)
{
    TB_ASSERT(player != NULL);
    const tb_sprite_animation *const animation = tb_sprite_player_animation(player);

    if (animation == NULL)
    {
        return NULL;
    }
    return tb_sprite_sheet_frame(player->sheet, animation->steps[player->step].frame);
}
