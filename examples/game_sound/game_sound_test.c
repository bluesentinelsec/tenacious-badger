/* The walk with no window and no device: the test walks it a frame at a
 * time, pulls the sound a device would, and listens.
 *
 * Exit status: 0 when what should be heard was; 1, with what was not on
 * standard error. */
#include "walk.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <stdlib.h>

#define RATE 48000
#define FRAMES_A_SECOND 60
#define BLOCK (RATE / FRAMES_A_SECOND)

static int failures = 0;

static void expect(bool holds, const char *what)
{
    if (!holds)
    {
        (void)tb_fmt_print_error("game_sound_test: %s\n", what);
        failures++;
    }
}

typedef struct heard
{
    double left; /* The mean power of each side. */
    double right;
    double both;
} heard;

/* Walk a way for some seconds, and listen. */
static heard listen(walk *state, tb_vec2 way, double seconds)
{
    const int frames = (int)(seconds * FRAMES_A_SECOND);
    heard sum = {0};

    for (int frame = 0; frame < frames; frame++)
    {
        float samples[BLOCK * 2] = {0};
        walk_step(state, way, 1.0 / FRAMES_A_SECOND);
        tb_audio_update(state->audio, 1.0 / FRAMES_A_SECOND);
        tb_audio_render(state->audio, samples, BLOCK);
        for (size_t at = 0; at < BLOCK; at++)
        {
            sum.left += (double)samples[at * 2] * (double)samples[at * 2];
            sum.right += (double)samples[at * 2 + 1] * (double)samples[at * 2 + 1];
        }
    }
    sum.left /= (double)frames * BLOCK;
    sum.right /= (double)frames * BLOCK;
    sum.both = sum.left + sum.right;
    return sum;
}

static tb_audio_status status_of(const walk *state)
{
    tb_audio_status status = {0};

    tb_audio_get_status(state->audio, &status);
    return status;
}

static void volume(walk *state, tb_audio_category category, float gain)
{
    tb_mixer_set_volume(tb_audio_get_mixer(state->audio), tb_audio_bus(category), gain);
}

static const tb_vec2 still = {0.0f, 0.0f};

static void check_places(walk *state)
{
    volume(state, TB_AUDIO_MUSIC, 0.0f);
    state->walker = (tb_vec2){5.0f, 7.0f};
    (void)listen(state, still, 1.0);
    const heard beside = listen(state, still, 1.0);
    state->walker = (tb_vec2){15.0f, 7.0f};
    (void)listen(state, still, 0.1);
    const heard past = listen(state, still, 1.0);
    expect(beside.right > beside.left * 2.0, "the fire is on the right of who is left of it");
    expect(past.left > past.right, "and on the left of who has passed it");

    expect(walk_enter(state, WALK_CELLAR), "the cellar is entered");
    (void)listen(state, still, 1.0);
    state->walker = (tb_vec2){26.0f, 6.0f};
    const heard near = listen(state, still, 3.0);
    state->walker = (tb_vec2){2.0f, 18.0f};
    const heard far = listen(state, still, 3.0);
    expect(near.both > far.both * 8.0, "what drips is louder near than far");
    expect(walk_enter(state, WALK_YARD), "the yard is entered again");
    volume(state, TB_AUDIO_MUSIC, 1.0f);
}

static void check_music(walk *state)
{
    const double before = status_of(state).music_seconds;

    (void)walk_enter(state, WALK_CELLAR);
    (void)listen(state, still, 1.0);
    expect(tb_str_equal(status_of(state).music_path, sounds_path(SOUND_CALM)) &&
               fabs(status_of(state).music_seconds - before - 1.0) < 0.05,
           "the music goes on through a door as if there were none");
    (void)walk_enter(state, WALK_RUINS);
    expect(tb_str_equal(status_of(state).music_path, sounds_path(SOUND_TENSE)),
           "the ruins have music of their own");
    volume(state, TB_AUDIO_AMBIENCE, 0.0f);
    bool gap = false;
    for (int part = 0; part < 20; part++)
    {
        gap = listen(state, still, 0.15).both < 1e-6 || gap;
    }
    expect(!gap, "one tune crosses over to the other with no gap between");
    volume(state, TB_AUDIO_AMBIENCE, 1.0f);
    (void)walk_enter(state, WALK_YARD);
    (void)listen(state, still, 2.5);
}

static void check_voices(walk *state)
{
    const tb_mixer *const mixer = tb_audio_get_mixer(state->audio);

    walk_burst(state);
    walk_call(state);
    (void)listen(state, still, 0.1);
    expect(walk_sparks_heard(state) > 0 && walk_sparks_heard(state) < WALK_SPARKS,
           "there are more sparks than voices, and some are heard");
    expect(tb_mixer_voice_active(mixer, state->horn), "the horn has a voice in the middle of them");
    for (size_t index = 0; index < 3; index++)
    {
        expect(tb_mixer_voice_active(mixer, state->things[index]),
               "what the place sounds of keeps its voice");
    }
    expect(status_of(state).music_playing, "and so does the music");
    (void)listen(state, still, 2.5);
    expect(walk_sparks_heard(state) == 0, "the sparks end");
}

static void check_pause(walk *state)
{
    const double at = state->seconds;

    walk_pause(state, true);
    const heard click = listen(state, still, 0.2);
    const heard silence = listen(state, still, 0.5);
    expect(click.both > 0.0, "the pause menu's click is heard");
    expect(silence.both == 0.0, "nothing of the world is heard while it is paused");
    expect(state->seconds == at, "and the cart waits");
    walk_pause(state, false);
    (void)listen(state, still, 0.2);
    expect(listen(state, still, 0.5).both > 0.0, "all goes on after it");
}

static void check_volumes(walk *state)
{
    for (int category = 0; category < TB_AUDIO_CATEGORY_COUNT; category++)
    {
        volume(state, (tb_audio_category)category, 0.0f);
    }
    (void)listen(state, still, 0.1);
    expect(listen(state, still, 0.5).both == 0.0, "each category has a volume, and that is all");
}

int main(void)
{
    sounds made = {0};
    walk state = {0};
    tb_audio *audio = NULL;
    tb_audio_options options = {.offline = true, .format = {.sample_rate = RATE, .channels = 2}};

    walk_options(&options, &made);
    if (!sounds_make(&made) || tb_audio_open(&options, &audio, NULL) != TB_AUDIO_OK ||
        !walk_begin(&state, audio))
    {
        expect(false, "the walk does not begin");
        goto cleanup;
    }
    check_places(&state);
    check_music(&state);
    check_voices(&state);
    check_pause(&state);
    check_volumes(&state);
    expect(status_of(&state).music_underruns == 0, "the music never ran dry");

cleanup:
    tb_audio_close(audio);
    sounds_free(&made);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
