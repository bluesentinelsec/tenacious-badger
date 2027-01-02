/* The second way: a band plays a sequence with presets, through a graph.
 * What is left to write is what the music is, what it sounds like and how it
 * is mixed. */
#include "with_a_band.h"

#include "badger/sequence.h"
#include "tune.h"

typedef struct setting
{
    const char *name;
    float value;
} setting;

static const setting lead[] = {
    {"wave_2", 3.0f},         {"level_1", 0.6f},       {"level_2", 0.3f},
    {"fine_2", 6.05f},        {"cutoff", 1400.0f},     {"resonance", 1.2f},
    {"tracking", 0.0f},       {"filter_amount", 2.0f}, {"filter_velocity", 0.0f},
    {"filter_sustain", 0.3f}, {"attack", 0.01f},       {"decay", 0.3f},
    {"sustain", 0.6f},        {"release", 0.25f},      {"velocity", 1.0f},
    {"volume", -9.0f},        {"pan", -0.3f}};
static const setting bass[] = {
    {"wave_2", 3.0f},          {"level_1", 0.6f},         {"level_2", 0.4f},
    {"tune_2", -12.0f},        {"fine_2", 0.0f},          {"cutoff", 500.0f},
    {"resonance", 1.5f},       {"tracking", 0.0f},        {"filter_amount", 2.5f},
    {"filter_velocity", 0.0f}, {"filter_attack", 0.002f}, {"filter_decay", 0.15f},
    {"filter_sustain", 0.2f},  {"filter_release", 0.1f},  {"attack", 0.003f},
    {"decay", 0.2f},           {"sustain", 0.7f},         {"release", 0.08f},
    {"velocity", 1.0f},        {"volume", -8.0f},         {"pan", 0.2f}};

static bool add_part(tb_band *band, const char *type, const char *name, const setting *settings,
                     size_t count)
{
    tb_instrument_preset *preset = NULL;
    bool added =
        tb_instrument_preset_create(tb_band_types(band), type, NULL, &preset) == TB_INSTRUMENT_OK;

    for (size_t index = 0; added && index < count; index++)
    {
        /* A type that has no such parameter does without it. */
        const size_t found = tb_instrument_preset_find(preset, settings[index].name);
        if (found < tb_instrument_preset_parameter_count(preset))
        {
            tb_instrument_preset_set(preset, found, settings[index].value);
        }
    }
    added = added && tb_band_add_preset(band, name, preset, NULL) == TB_BAND_OK;
    tb_instrument_preset_destroy(preset);
    return added;
}

/* The lead is heard through its echo, which is a delay as it normally is,
 * and the bass beside it. */
static bool mix_to_master(tb_sound_graph *graph)
{
    return tb_sound_graph_send(graph, "echo", "master", 0.0f) == TB_SOUND_GRAPH_OK &&
           tb_sound_graph_send(graph, "bass", "master", 0.0f) == TB_SOUND_GRAPH_OK;
}

static bool set_mix(tb_band *band, mix_function *mix)
{
    const tb_effect_types *const effects = tb_instrument_types_effects(tb_band_types(band));
    tb_sound_graph *const graph = tb_sound_graph_create(NULL);
    const bool mixed =
        tb_sound_graph_add(graph, TB_SOUND_NODE_INPUT, "lead") == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_add(graph, TB_SOUND_NODE_INPUT, "bass") == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_add_effect(graph, effects, "delay", "echo") == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_send(graph, "lead", "echo", 0.0f) == TB_SOUND_GRAPH_OK && mix(graph) &&
        tb_band_set_graph(band, graph) == TB_BAND_OK;

    tb_sound_graph_destroy(graph);
    return mixed;
}

static bool play(tb_band *band)
{
    tune_note notes[TUNE_MOST_NOTES] = {0};
    const size_t count = tune_write(notes);
    tb_sequence *const piece = tb_sequence_create(NULL);

    (void)tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), TUNE_TEMPO);
    (void)tb_sequence_add_track(piece, "lead", NULL);
    (void)tb_sequence_add_track(piece, "bass", NULL);
    for (size_t index = 0; index < count; index++)
    {
        const tb_sequence_note note = {
            .at = tb_sequence_time(notes[index].at, TUNE_STEPS_PER_QUARTER),
            .length = tb_sequence_time(notes[index].length, TUNE_STEPS_PER_QUARTER),
            .note = notes[index].note,
            .velocity = notes[index].velocity};
        (void)tb_sequence_add_note(piece, notes[index].part, &note);
    }
    const bool playing = tb_band_play(band, piece) == TB_BAND_OK;
    tb_sequence_destroy(piece);
    return playing;
}

tb_band *band_open(float rate, const tb_instrument_type *type, mix_function *mix)
{
    const tb_band_options options = {.rate = rate};
    const char *const name = type != NULL ? type->name : "subtractive";
    tb_band *band = NULL;

    if (tb_band_create(&options, &band) != TB_BAND_OK ||
        (type != NULL && tb_instrument_types_add(tb_band_types(band), type) != TB_INSTRUMENT_OK) ||
        !add_part(band, name, "lead", lead, sizeof(lead) / sizeof(lead[0])) ||
        !add_part(band, name, "bass", bass, sizeof(bass) / sizeof(bass[0])) ||
        !set_mix(band, mix) || !play(band))
    {
        tb_band_destroy(band);
        return NULL;
    }
    return band;
}

static void *open_usual(float rate)
{
    return band_open(rate, NULL, mix_to_master);
}

static void render(void *state, float *output, size_t frames)
{
    tb_band_render(state, output, frames, 2);
}

static void close_band(void *state)
{
    tb_band_destroy(state);
}

const way with_a_band = {"a band", open_usual, render, close_band};
