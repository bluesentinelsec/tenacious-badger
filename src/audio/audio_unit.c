/* Sound that a program makes itself, on the voices of the facade. */
#include "audio_internal.h"

#include "badger/assert.h"

static tb_audio_unit *tb_audio_find_unit(const tb_audio *audio, const void *context)
{
    tb_audio_unit *unit = audio->units;
    while (unit != NULL && unit->context != context)
    {
        unit = unit->next;
    }
    return unit;
}

void tb_audio_trim_units(tb_audio *audio)
{
    for (tb_audio_unit **link = &audio->units; *link != NULL;)
    {
        tb_audio_unit *const unit = *link;
        if (tb_mixer_unit_destroy(unit->unit))
        {
            *link = unit->next;
            tb_blocks_free(&audio->blocks, unit);
        }
        else
        {
            link = &unit->next;
        }
    }
}

tb_audio_result tb_audio_play_unit(tb_audio *audio, tb_audio_render_function *render, void *context,
                                   const tb_audio_play_options *options, tb_mixer_voice *voice)
{
    static const tb_audio_play_options usual = {.category = TB_AUDIO_MUSIC,
                                                .gain = 1.0f,
                                                .pitch = 1.0f,
                                                .priority = TB_AUDIO_MUSIC_PRIORITY};
    TB_ASSERT(audio != NULL);
    TB_ASSERT(render != NULL);
    TB_ASSERT(context != NULL);
    const tb_audio_play_options *const chosen = options == NULL ? &usual : options;
    if (voice != NULL)
    {
        *voice = TB_LITERAL(tb_mixer_voice){0};
    }
    tb_audio_trim_units(audio);
    if (!tb_audio_play_options_valid(chosen) || tb_audio_find_unit(audio, context) != NULL)
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "options within their ranges are required, and a context that is not "
                             "played already: tb_audio_release_unit() says when it is free");
    }
    const size_t fade = tb_audio_frames_of(audio, chosen->fade_in_seconds);
    const tb_mixer_play_desc desc = {.bus = tb_audio_bus(chosen->category),
                                     .gain = fade > 0 ? 0.0f : chosen->gain,
                                     .pan = chosen->pan,
                                     .pitch = 1.0f,
                                     .start_frame = chosen->start_frame,
                                     .priority = chosen->priority,
                                     .place = TB_MIXER_PLACE_INIT};
    tb_mixer_unit *const made = tb_mixer_unit_create(audio->mixer, render, context);
    const tb_mixer_voice started = tb_mixer_play_unit(audio->mixer, made, &desc);
    if (started.serial == 0)
    {
        (void)tb_mixer_unit_destroy(made);
        return tb_audio_fail(audio, TB_AUDIO_BUSY, "%s",
                             "no voice is free for it, or the mixer took no more commands");
    }
    tb_audio_unit *const unit = TB_BLOCKS_NEW(&audio->blocks, tb_audio_unit);
    unit->context = context;
    unit->unit = made;
    unit->voice = started;
    unit->next = audio->units;
    audio->units = unit;
    if (voice != NULL)
    {
        *voice = started;
    }
    if (fade > 0 && !tb_mixer_fade(audio->mixer, started, chosen->gain, fade))
    {
        return tb_audio_fail(
            audio, TB_AUDIO_BUSY, "%s",
            "it plays and is silent: the mixer took no more commands to fade it in");
    }
    return TB_AUDIO_OK;
}

bool tb_audio_release_unit(tb_audio *audio, const void *context)
{
    TB_ASSERT(audio != NULL);
    const tb_audio_unit *const unit = tb_audio_find_unit(audio, context);
    if (unit != NULL && tb_mixer_voice_active(audio->mixer, unit->voice))
    {
        /* A full queue is no loss: the caller asks again. */
        (void)tb_mixer_stop(audio->mixer, unit->voice, 0);
    }
    tb_audio_trim_units(audio);
    return tb_audio_find_unit(audio, context) == NULL;
}

tb_audio_format tb_audio_get_format(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->format;
}
