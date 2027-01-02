/* The rendering side of a band. A block is rendered in steps, each as long as the piece's tempo
 * holds and no longer than the scratch arrays. In a step every instrument of every part is given
 * what happens to it: the notes of its part while it is the one that plays, and every control and
 * every end of a note always, so that whichever plays next has the wheel where it is, and whichever
 * played before lets go of its notes. */
#include "band_internal.h"

#include "badger/assert.h"

#include <string.h>

#define SMOOTH_SECONDS 0.005f

/* What happens to a part in a step. */
typedef struct part_events
{
    const tb_music_event *live; /* At its first frame. */
    size_t live_count;
    const tb_music_event *piece; /* NULL for none. */
    size_t piece_count;
} part_events;

/* An instrument on its way through a step. */
typedef struct player_run
{
    tb_instrument *instrument;
    float *left;
    float *right;
    size_t done; /* Frames that are rendered. */
} player_run;

/* ---------------------------------------------------------------------------
 * What is played live.
 * ------------------------------------------------------------------------- */

static size_t take_sent(const tb_band *band, size_t part, size_t sent, tb_music_event *events,
                        size_t room)
{
    size_t count = 0;
    for (size_t at = tb_platform_atomic_size_load(&band->taken); at != sent && count < room; at++)
    {
        const tb_band_sent *const one = &band->sent_events[at % TB_BAND_QUEUE];
        if (one->part == part)
        {
            events[count] = one->event;
            count++;
        }
    }
    return count;
}

static size_t take_midi(tb_band_part *part, tb_music_event *events, size_t room)
{
    tb_midi_input *const input = (tb_midi_input *)tb_platform_atomic_pointer_load(&part->input);
    size_t count = 0;
    if (input == NULL)
    {
        return 0;
    }
    /* What there is no room for waits in the port. */
    while (room - count >= TB_MIDI_MAP_MOST_EVENTS)
    {
        tb_midi_message message = {.kind = TB_MIDI_CLOCK};
        if (!tb_midi_input_take(input, &message))
        {
            break;
        }
        const size_t added = tb_midi_map_take(part->map, &message, 0, events + count, room - count);
        for (size_t index = count; index < count + added; index++)
        {
            events[index].id |= events[index].id != 0 ? TB_BAND_MIDI_NOTE : 0u;
        }
        count += added;
    }
    return count;
}

/* Everything that a part is played by hand in this block. */
static size_t gather_live(tb_band *band, size_t index, size_t sent)
{
    tb_band_part *const part = band->parts[index];
    size_t count = 0;
    if (tb_platform_atomic_u32_exchange(&part->lets_go, 0) != 0)
    {
        band->live[0] = tb_music_control(0, TB_MUSIC_RELEASE_ALL, 0.0f);
        band->live[1] = tb_music_control(0, TB_MUSIC_RESET_CONTROLS, 0.0f);
        count = 2;
    }
    count += take_sent(band, index, sent, band->live + count, TB_BAND_MOST_LIVE - count);
    count += take_midi(part, band->live + count, TB_BAND_MOST_LIVE - count);
    return count;
}

/* ---------------------------------------------------------------------------
 * Parts.
 * ------------------------------------------------------------------------- */

static void render_to(tb_band *band, player_run *run, size_t frame)
{
    tb_instrument_render(run->instrument, band->given, band->given_count, run->left + run->done,
                         run->right + run->done, frame - run->done);
    run->done = frame;
    band->given_count = 0;
}

static void give(tb_band *band, player_run *run, const tb_music_event *event)
{
    if (band->given_count == TB_BAND_MOST_GIVEN)
    {
        render_to(band, run, event->frame);
    }
    tb_music_event *const to = &band->given[band->given_count];
    *to = *event;
    to->frame -= (uint32_t)run->done;
    band->given_count++;
}

/* A parameter that a piece moves, which it names and each preset numbers as it does. */
static void give_named(tb_band *band, player_run *run, const tb_music_event *event)
{
    tb_music_event numbered = *event;
    numbered.index =
        (uint32_t)tb_instrument_find_playing(run->instrument, band->names[event->index]);
    give(band, run, &numbered);
}

/* The player that a change of instrument leads to. */
static size_t follow_change(const tb_band_part *part, size_t playing, const tb_music_event *event)
{
    const size_t count = tb_platform_atomic_size_load(&part->player_count);
    for (size_t index = 0; index < count && event->kind == TB_MUSIC_INSTRUMENT; index++)
    {
        if (part->players[index].number == event->index)
        {
            return index;
        }
    }
    return playing;
}

static bool is_parameter(const tb_music_event *event)
{
    return event->kind == TB_MUSIC_PARAMETER || event->kind == TB_MUSIC_PARAMETER_REST;
}

/* Render one player of a part for a whole step. */
static void render_player(tb_band *band, const tb_band_part *part, size_t player,
                          const part_events *happens, player_run *run, size_t frames)
{
    size_t playing = part->playing;
    band->given_count = 0;
    for (size_t index = 0; index < happens->live_count; index++)
    {
        const tb_music_event *const event = &happens->live[index];
        playing = follow_change(part, playing, event);
        if (player == playing || (event->kind != TB_MUSIC_NOTE_ON && !is_parameter(event)))
        {
            give(band, run, event);
        }
    }
    for (size_t index = 0; index < happens->piece_count; index++)
    {
        const tb_music_event *const event = &happens->piece[index];
        playing = follow_change(part, playing, event);
        if (is_parameter(event))
        {
            give_named(band, run, event);
        }
        else if (player == playing || event->kind != TB_MUSIC_NOTE_ON)
        {
            give(band, run, event);
        }
    }
    render_to(band, run, frames);
}

/* Which player a part has after a step, and how many changes led nowhere. */
static size_t follow_changes(const tb_band_part *part, const part_events *happens, size_t *missing)
{
    size_t playing = part->playing;
    for (size_t index = 0; index < happens->live_count + happens->piece_count; index++)
    {
        const tb_music_event *const event = index < happens->live_count
                                                ? &happens->live[index]
                                                : &happens->piece[index - happens->live_count];
        playing = follow_change(part, playing, event);
        if (event->kind == TB_MUSIC_INSTRUMENT && part->players[playing].number != event->index)
        {
            (*missing)++;
        }
    }
    return playing;
}

static void apply_sides(const tb_band *band, tb_band_part *part, size_t frames)
{
    const size_t soon = (size_t)(band->rate * SMOOTH_SECONDS);
    float *const samples[2] = {part->left, part->right};
    float sides[2] = {0};
    tb_band_sides(part, sides);
    for (size_t side = 0; side < 2; side++)
    {
        if (part->sides[side].target != (double)sides[side])
        {
            tb_ramp_to(&part->sides[side], sides[side], soon);
        }
        tb_ramp_apply(&part->sides[side], samples[side], frames);
    }
}

static void render_part(tb_band *band, tb_band_part *part, const part_events *happens,
                        size_t frames)
{
    const size_t players = tb_platform_atomic_size_load(&part->player_count);
    size_t missing = 0;
    for (size_t player = 0; player < players; player++)
    {
        /* The first writes where the part's sound goes, and the rest are added to it. */
        float left[TB_BAND_STEP];
        float right[TB_BAND_STEP];
        player_run run = {.instrument = part->players[player].instrument,
                          .left = player == 0 ? part->left : left,
                          .right = player == 0 ? part->right : right};
        render_player(band, part, player, happens, &run, frames);
        if (player > 0)
        {
            tb_dsp_mix(part->left, left, 1.0f, frames);
            tb_dsp_mix(part->right, right, 1.0f, frames);
        }
    }
    part->playing = follow_changes(part, happens, &missing);
    if (missing > 0)
    {
        tb_platform_atomic_size_store(&band->missing,
                                      tb_platform_atomic_size_load(&band->missing) + missing);
    }
    apply_sides(band, part, frames);
}

/* ---------------------------------------------------------------------------
 * The whole.
 * ------------------------------------------------------------------------- */

static void mix_parts(tb_band *band, size_t parts, const tb_sound_out *outputs, size_t output_count,
                      size_t frames)
{
    tb_sound_rack *const rack = tb_band_rack(band);
    size_t mixed = 0;
    if (rack != NULL)
    {
        tb_sound_rack_process(rack, NULL, 0, band->inputs, parts, outputs, output_count, frames);
        mixed = tb_sound_rack_inputs(rack);
    }
    for (size_t index = 0; index < output_count && rack == NULL; index++)
    {
        if (outputs[index].left != NULL)
        {
            tb_dsp_clear(outputs[index].left, frames);
        }
        if (outputs[index].right != NULL)
        {
            tb_dsp_clear(outputs[index].right, frames);
        }
    }
    for (size_t part = mixed; part < parts && output_count > 0; part++)
    {
        if (outputs[0].left != NULL)
        {
            tb_dsp_mix(outputs[0].left, band->parts[part]->left, 1.0f, frames);
        }
        if (outputs[0].right != NULL)
        {
            tb_dsp_mix(outputs[0].right, band->parts[part]->right, 1.0f, frames);
        }
    }
}

/* Render a step, of at most TB_BAND_STEP frames. Returns how many it has, which may be none. */
static size_t render_step(tb_band *band, size_t parts, const size_t *sent,
                          const tb_sound_out *outputs, size_t output_count, size_t most)
{
    tb_sequencer *const sequencer = tb_band_sequencer(band);
    const size_t frames = sequencer == NULL ? most : tb_sequencer_advance(sequencer, most);
    for (size_t index = 0; index < parts; index++)
    {
        part_events happens = {.live = band->live};
        if (sent != NULL)
        {
            happens.live_count = gather_live(band, index, *sent);
        }
        if (sequencer != NULL)
        {
            happens.piece = tb_sequencer_events(sequencer, index, &happens.piece_count);
        }
        render_part(band, band->parts[index], &happens, frames);
        band->inputs[index] =
            TB_LITERAL(tb_sound_in){band->parts[index]->left, band->parts[index]->right};
    }
    if (frames > 0)
    {
        mix_parts(band, parts, outputs, output_count, frames);
    }
    return frames;
}

void tb_band_process(tb_band *band, const tb_sound_out *outputs, size_t output_count, size_t frames)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(outputs != NULL || output_count == 0);
    const size_t count =
        output_count < TB_SOUND_GRAPH_MOST_NODES ? output_count : TB_SOUND_GRAPH_MOST_NODES;
    bool is_first = true;
    /* tb_band_listen() waits for this to be 0 again before it gives back what was listened to. */
    tb_platform_atomic_u32_store(&band->rendering, 1);
    const size_t parts = tb_platform_atomic_size_load(&band->part_count);
    const size_t sent = tb_platform_atomic_size_load(&band->sent);
    for (size_t done = 0; done < frames;)
    {
        const size_t left = frames - done;
        for (size_t index = 0; index < count; index++)
        {
            const tb_sound_out *const output = &outputs[index];
            band->outputs[index] =
                TB_LITERAL(tb_sound_out){output->left == NULL ? NULL : output->left + done,
                                         output->right == NULL ? NULL : output->right + done};
        }
        done += render_step(band, parts, is_first ? &sent : NULL, band->outputs, count,
                            left < TB_BAND_STEP ? left : TB_BAND_STEP);
        if (is_first)
        {
            tb_platform_atomic_size_store(&band->taken, sent);
            is_first = false;
        }
    }
    tb_platform_atomic_u32_store(&band->rendering, 0);
}

void tb_band_render(void *context, float *output, size_t frames, uint32_t channels)
{
    tb_band *const band = (tb_band *)context;
    TB_ASSERT(band != NULL);
    TB_ASSERT(output != NULL || frames == 0);
    TB_ASSERT(channels > 0);
    const tb_sound_out master = {band->left, band->right};
    for (size_t done = 0; done < frames;)
    {
        const size_t left = frames - done;
        const size_t count = left < TB_BAND_STEP ? left : TB_BAND_STEP;
        float *const to = output + done * channels;
        tb_band_process(band, &master, 1, count);
        memset(to, 0, count * channels * sizeof(float));
        tb_dsp_mix_channel(to, channels, 0, band->left, channels == 1 ? 0.5f : 1.0f, count);
        tb_dsp_mix_channel(to, channels, channels == 1 ? 0 : 1, band->right,
                           channels == 1 ? 0.5f : 1.0f, count);
        done += count;
    }
}
