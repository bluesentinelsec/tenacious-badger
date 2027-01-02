#include "walk.h"

#include "badger/fmt.h"

#include <math.h>

/* What is worth a voice: sparks nothing, the things of a place more, and the
 * horn the most but for the music. */
#define THING_PRIORITY 10
#define HORN_PRIORITY 100
#define FADE_SECONDS 0.5
#define CROSSFADE_SECONDS 2.0
#define CART_TURNS_PER_SECOND 0.12
#define TAU 6.28318530717958647692

static const walk_thing yard[] = {{"Fire", SOUND_FIRE, {10.0f, 7.0f}, 0.0f},
                                  {"Brook", SOUND_BROOK, {34.0f, 16.0f}, 0.0f},
                                  {"Cart", SOUND_CART, {24.0f, 8.0f}, 6.0f}};
static const walk_thing cellar[] = {{"Drip", SOUND_DRIP, {28.0f, 6.0f}, 0.0f}};
static const walk_thing ruins[] = {{"Fire", SOUND_FIRE, {32.0f, 14.0f}, 0.0f}};

static const struct
{
    const char *name;
    const walk_thing *things;
    size_t count;
    sound_name music;
} places[WALK_PLACE_COUNT] = {{"Yard", yard, sizeof(yard) / sizeof(yard[0]), SOUND_CALM},
                              {"Cellar", cellar, sizeof(cellar) / sizeof(cellar[0]), SOUND_CALM},
                              {"Ruins", ruins, sizeof(ruins) / sizeof(ruins[0]), SOUND_TENSE}};

static bool say(const walk *state, tb_audio_result result)
{
    tb_audio_error error = {0};

    /* A sound that found every voice worth more than itself is no fault. */
    if (result == TB_AUDIO_OK || result == TB_AUDIO_BUSY)
    {
        return true;
    }
    tb_audio_get_error(state->audio, &error);
    (void)tb_fmt_print_error("game_sound: %s\n", error.message);
    return false;
}

/* The world is flat: across it is X, and down it, toward who looks at the
 * screen, is Z. */
static tb_vec3 in_world(tb_vec2 at)
{
    return (tb_vec3){at.x, 0.0f, at.y};
}

const walk_thing *walk_things(walk_place place, size_t *count)
{
    *count = places[place].count;
    return places[place].things;
}

const char *walk_place_name(walk_place place)
{
    return places[place].name;
}

static double turned(const walk *state)
{
    return state->seconds * CART_TURNS_PER_SECOND * TAU;
}

tb_vec2 walk_thing_at(const walk *state, const walk_thing *thing)
{
    const double angle = turned(state);

    return (tb_vec2){thing->position.x + thing->circles * (float)cos(angle),
                     thing->position.y + thing->circles * (float)sin(angle)};
}

/* A thing as the listener has it: where it is, and how fast it moves, which
 * is what bends the pitch of the cart as it passes. */
static tb_spatial_source source_of(const walk *state, const walk_thing *thing)
{
    const double angle = turned(state);
    const float speed = thing->circles * (float)(CART_TURNS_PER_SECOND * TAU);
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;

    source.position = in_world(walk_thing_at(state, thing));
    source.velocity = (tb_vec3){-speed * (float)sin(angle), 0.0f, speed * (float)cos(angle)};
    source.near_distance = 2.0f;
    source.far_distance = 30.0f;
    return source;
}

void walk_options(tb_audio_options *options, sounds *from)
{
    options->open_file = sounds_open;
    options->open_context = from;
    options->voice_limit = WALK_VOICES;
}

static bool begin_things(walk *state)
{
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    bool began = true;

    options.category = TB_AUDIO_AMBIENCE;
    options.loop = true;
    options.fade_in_seconds = FADE_SECONDS;
    options.priority = THING_PRIORITY;
    for (size_t index = 0; index < places[state->place].count; index++)
    {
        const walk_thing *const thing = &places[state->place].things[index];
        const tb_spatial_source source = source_of(state, thing);
        began = say(state, tb_audio_play_at(state->audio, sounds_path(thing->sound), &options,
                                            &source, &state->things[index])) &&
                began;
    }
    return began;
}

bool walk_begin(walk *state, tb_audio *audio)
{
    const tb_audio_music_options music = {.gain = 0.6f};

    *state = (walk){.audio = audio, .walker = {WALK_WIDTH / 2.0f, WALK_DEPTH * 0.75f}};
    /* What is first heard in the middle of something else is read now. */
    for (size_t name = SOUND_SPARK; name <= SOUND_CLICK; name++)
    {
        if (!say(state, tb_audio_preload(audio, sounds_path((sound_name)name))))
        {
            return false;
        }
    }
    return say(state,
               tb_audio_play_music(audio, sounds_path(places[state->place].music), &music)) &&
           begin_things(state);
}

bool walk_enter(walk *state, walk_place place)
{
    const tb_audio_music_options music = {.gain = 0.6f, .crossfade_seconds = CROSSFADE_SECONDS};
    const sound_name before = places[state->place].music;
    bool entered = true;

    if (place == state->place)
    {
        return true;
    }
    for (size_t index = 0; index < places[state->place].count; index++)
    {
        (void)tb_audio_stop(state->audio, state->things[index], FADE_SECONDS);
        state->things[index] = (tb_mixer_voice){0};
    }
    state->place = place;
    if (places[place].music != before)
    {
        entered =
            say(state, tb_audio_play_music(state->audio, sounds_path(places[place].music), &music));
    }
    return begin_things(state) && entered;
}

static float within(float value, float most)
{
    return fmaxf(1.0f, fminf(value, most - 1.0f));
}

void walk_step(walk *state, tb_vec2 way, double seconds)
{
    tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;

    if (!state->paused)
    {
        state->seconds += seconds;
        state->walker.x = within(state->walker.x + way.x * WALK_SPEED * (float)seconds, WALK_WIDTH);
        state->walker.y = within(state->walker.y + way.y * WALK_SPEED * (float)seconds, WALK_DEPTH);
        listener.velocity = (tb_vec3){way.x * WALK_SPEED, 0.0f, way.y * WALK_SPEED};
    }
    listener.position = in_world(state->walker);
    (void)tb_audio_set_listener(state->audio, &listener);
    for (size_t index = 0; index < places[state->place].count; index++)
    {
        const tb_spatial_source source = source_of(state, &places[state->place].things[index]);
        (void)tb_audio_move(state->audio, state->things[index], &source);
    }
}

void walk_burst(walk *state)
{
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    const size_t now = tb_mixer_frame(tb_audio_get_mixer(state->audio));

    if (state->paused)
    {
        return;
    }
    options.gain = 0.5f;
    for (size_t index = 0; index < WALK_SPARKS; index++)
    {
        tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
        /* Steps of the golden ratio spread them without a pattern. */
        const double across = fmod((double)index * 0.6180339887498949, 1.0);
        const double down = fmod((double)index * 0.7548776662466927, 1.0);
        state->spark_at[index] = (tb_vec2){(float)across * WALK_WIDTH, (float)down * WALK_DEPTH};
        source.position = in_world(state->spark_at[index]);
        source.near_distance = 3.0f;
        options.pitch = 0.8f + 0.02f * (float)index;
        /* One after another, each in its own frame of the mixer. */
        options.start_frame = now + index * 600;
        (void)say(state, tb_audio_play_at(state->audio, sounds_path(SOUND_SPARK), &options, &source,
                                          &state->sparks[index]));
    }
}

void walk_call(walk *state)
{
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;

    options.category = TB_AUDIO_VOICE;
    options.priority = HORN_PRIORITY;
    if (!state->paused)
    {
        (void)say(state,
                  tb_audio_play(state->audio, sounds_path(SOUND_HORN), &options, &state->horn));
    }
}

void walk_pause(walk *state, bool paused)
{
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;

    state->paused = paused;
    tb_audio_set_paused(state->audio, paused);
    options.category = TB_AUDIO_INTERFACE;
    options.priority = HORN_PRIORITY;
    (void)say(state, tb_audio_play(state->audio, sounds_path(SOUND_CLICK), &options, NULL));
}

size_t walk_sparks_heard(const walk *state)
{
    size_t heard = 0;

    for (size_t index = 0; index < WALK_SPARKS; index++)
    {
        heard +=
            tb_mixer_voice_active(tb_audio_get_mixer(state->audio), state->sparks[index]) ? 1 : 0;
    }
    return heard;
}
