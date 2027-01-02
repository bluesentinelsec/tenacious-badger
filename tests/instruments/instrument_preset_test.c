/* Presets as data: what is read, what is written, and how what is wrong is told. */
#include "badger/instrument.h"

#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/test.h"

#include <math.h>
#include <string.h>

static const char *const shapes[] = {"round", "flat"};

static const tb_sound_parameter parameters[] = {
    {.name = "bite", .maximum = 1.0f, .normal = 0.5f},
    {.name = "count",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = 1.0f,
     .maximum = 8.0f,
     .normal = 2.0f},
    {.name = "loud", .unit = TB_SOUND_UNIT_SWITCH, .maximum = 1.0f},
    {.name = "shape", .unit = TB_SOUND_UNIT_CHOICE, .maximum = 1.0f, .choices = shapes},
};

static void start(const tb_voice *voice)
{
    (void)voice;
}

static bool render(const tb_voice *voice)
{
    memset(voice->samples_out, 0, voice->frames * sizeof(float));
    return false;
}

/* Version 1 called `bite` `edge`, in hundredths, and had a `glow`. Version 2 had no `count`. */
static bool migrate(uint32_t from, tb_sound_values *values)
{
    float value = 0.0f;
    if (from == 1)
    {
        if (tb_sound_values_get(values, "edge", &value))
        {
            (void)tb_sound_values_remove(values, "edge");
            (void)tb_sound_values_set(values, "bite", value / 100.0f);
        }
        (void)tb_sound_values_remove(values, "glow");
        return !tb_sound_values_get(values, "never", &value);
    }
    return tb_sound_values_set(values, "count", 5.0f) &&
           tb_sound_values_set(values, "count", 4.0f) && !tb_sound_values_remove(values, "glow");
}

static const tb_instrument_type kind = {
    .name = "kind",
    .label = "Kind",
    .version = 3,
    .parameters = parameters,
    .parameter_count = 4,
    .voice_size = 1,
    .start = start,
    .render = render,
    .migrate = migrate,
};

static tb_instrument_types *types_with(const tb_instrument_type *type)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    TB_TEST_REQUIRE(tb_instrument_types_add(types, type) == TB_INSTRUMENT_OK);
    return types;
}

#define HEAD "{\"format\":\"badger-instrument\",\"version\":1,"

static float value_of(const tb_instrument_preset *preset, const char *name)
{
    const size_t index = tb_instrument_preset_find(preset, name);
    TB_TEST_REQUIRE(index < tb_instrument_preset_parameter_count(preset));
    return tb_instrument_preset_get(preset, index);
}

TB_TEST(instrument_preset, types_are_registered_and_removed)
{
    tb_instrument_types *const types = types_with(&kind);
    const size_t count = tb_instrument_types_count(types);
    TB_TEST_EXPECT(tb_instrument_types_add(types, &kind) == TB_INSTRUMENT_DUPLICATE);
    TB_TEST_EXPECT(tb_instrument_types_find(types, "kind") == &kind);
    TB_TEST_EXPECT(tb_instrument_types_at(types, count) == NULL);
    TB_TEST_EXPECT(tb_instrument_types_remove(types, "subtractive") == TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_types_remove(types, "subtractive") == TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT(tb_instrument_types_find(types, "kind") == &kind);
    TB_TEST_EXPECT_UINT(tb_instrument_types_count(types), ==, count - 1);
    tb_instrument_types_destroy(types);
    tb_instrument_types_destroy(NULL);
}

TB_TEST(instrument_preset, a_malformed_type_is_refused)
{
    static const tb_sound_parameter twice[] = {{.name = "a", .maximum = 1.0f},
                                               {.name = "a", .maximum = 1.0f}};
    static const tb_sound_parameter taken[] = {{.name = "volume", .maximum = 1.0f}};
    static const tb_sound_parameter layered[] = {{.name = "tune", .maximum = 1.0f}};
    static const tb_sound_parameter backward[] = {{.name = "a", .minimum = 1.0f}};
    static const tb_sound_parameter chosen[] = {{.name = "a", .unit = TB_SOUND_UNIT_CHOICE}};
    static const tb_sound_parameter named[] = {{.name = "A b", .maximum = 1.0f}};
    const tb_sound_parameter *const tables[] = {twice, taken, layered, backward, chosen, named};
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    for (size_t index = 0; index < sizeof(tables) / sizeof(tables[0]); index++)
    {
        tb_instrument_type wrong = kind;
        wrong.parameters = tables[index];
        wrong.parameter_count = index == 0 ? 2 : 1;
        TB_TEST_EXPECT(tb_instrument_types_add(types, &wrong) == TB_INSTRUMENT_INVALID);
    }
    for (size_t index = 0; index < 5; index++)
    {
        tb_instrument_type wrong = kind;
        wrong.name = index == 0 ? "" : wrong.name;
        wrong.label = index == 1 ? NULL : wrong.label;
        wrong.version = index == 2 ? 0 : wrong.version;
        wrong.start = index == 3 ? NULL : wrong.start;
        wrong.render = index == 4 ? NULL : wrong.render;
        TB_TEST_EXPECT(tb_instrument_types_add(types, &wrong) == TB_INSTRUMENT_INVALID);
    }
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_preset, one_is_made_in_code)
{
    tb_instrument_types *const types = types_with(&kind);
    tb_instrument_preset *preset = NULL;
    const char *layer = NULL;
    TB_TEST_EXPECT(tb_instrument_preset_create(types, "none", NULL, &preset) ==
                   TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT(preset == NULL);
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "kind", NULL, &preset) == TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "kind", "low", NULL) ==
                   TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "kind", "low", NULL) ==
                   TB_INSTRUMENT_DUPLICATE);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "kind", "No", NULL) ==
                   TB_INSTRUMENT_INVALID);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "none", "x", NULL) ==
                   TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_layers(preset), ==, 2);
    TB_TEST_EXPECT(tb_instrument_preset_layer(preset, 1, NULL) == &kind);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_find(preset, "pan"), ==, TB_INSTRUMENT_PAN);
    const size_t count = tb_instrument_preset_parameter_count(preset);
    const size_t own = tb_instrument_preset_find(preset, "bite");
    const size_t low = tb_instrument_preset_find(preset, "low.count");
    TB_TEST_EXPECT(own < low && low < count);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_find(preset, "low.pan"), ==, count);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_find(preset, "high.count"), ==, count);
    TB_TEST_EXPECT_STRING(tb_instrument_preset_parameter(preset, low, &layer)->name, ==, "count");
    TB_TEST_EXPECT_STRING(layer, ==, "low");
    TB_TEST_EXPECT(tb_instrument_preset_get(preset, low) == 2.0f);
    tb_instrument_preset_set(preset, low, 3.4f);
    TB_TEST_EXPECT(tb_instrument_preset_get(preset, low) == 3.0f);
    tb_instrument_preset_set(preset, low, NAN);
    TB_TEST_EXPECT(tb_instrument_preset_get(preset, low) == 2.0f);
    tb_instrument_preset_set(preset, own, 7.0f);
    TB_TEST_EXPECT(tb_instrument_preset_get(preset, own) == 1.0f);
    /* A name is cut between characters, not in one. */
    tb_instrument_preset_rename(
        preset, "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijab\xC3\xA9");
    TB_TEST_EXPECT_UINT(tb_str_length(tb_instrument_preset_name(preset)), ==, 62);
    tb_instrument_preset_destroy(preset);
    tb_instrument_preset_destroy(NULL);
    tb_instrument_types_destroy(types);
}

/* What a preset with everything in it is written as, in either form. */
static tb_stream written(const tb_instrument_preset *preset, bool cooked)
{
    tb_stream stream = TB_ZERO;
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE((cooked ? tb_instrument_preset_cook(preset, &stream)
                            : tb_instrument_preset_save(preset, &stream)) == TB_INSTRUMENT_OK);
    return stream;
}

static tb_instrument_preset *full_preset(const tb_instrument_types *types)
{
    static const float samples[] = {0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 0.1f};
    const tb_instrument_sample sample = {.name = "tap",
                                         .samples = samples,
                                         .count = 6,
                                         .rate = 22050.0f,
                                         .root = 64.0f,
                                         .high_note = 99.0f,
                                         .loop_start = 2,
                                         .loop_end = 6};
    const tb_instrument_zone zone = {.low_note = 30.0f,
                                     .high_note = 40.0f,
                                     .low_velocity = 0.25f,
                                     .high_velocity = 0.75f,
                                     .fixed_note = 35.5f,
                                     .choke = 3};
    tb_instrument_sample wrong = sample;
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "kind", NULL, &preset) == TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_layer(preset, types, "kind", "tap", &zone) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_preset_add_sample(preset, 1, &sample) == TB_INSTRUMENT_OK);
    wrong.loop_end = 7;
    TB_TEST_EXPECT(tb_instrument_preset_add_sample(preset, 1, &wrong) == TB_INSTRUMENT_INVALID);
    tb_instrument_preset_rename(preset, "All of it");
    tb_instrument_preset_set(preset, TB_INSTRUMENT_MODE, 2.0f);
    tb_instrument_preset_set(preset, tb_instrument_preset_find(preset, "bite"), 0.1f);
    tb_instrument_preset_set(preset, tb_instrument_preset_find(preset, "tap.shape"), 1.0f);
    tb_instrument_preset_set(preset, tb_instrument_preset_find(preset, "tap.loud"), 1.0f);
    return preset;
}

TB_TEST(instrument_preset, what_is_written_reads_back_the_same)
{
    tb_instrument_types *const types = types_with(&kind);
    tb_instrument_preset *const preset = full_preset(types);
    tb_stream text = written(preset, false);
    size_t text_length = 0;
    const unsigned char *const text_bytes = tb_stream_buffer_bytes(&text, &text_length);
    for (size_t form = 0; form < 3; form++)
    {
        tb_instrument_preset *again = NULL;
        tb_sound_file_error error = TB_ZERO;
        tb_stream file = written(preset, form == 1);
        size_t length = 0;
        const unsigned char *const bytes = tb_stream_buffer_bytes(&file, &length);
        if (form == 2)
        {
            again = tb_instrument_preset_duplicate(preset, NULL);
        }
        else
        {
            TB_TEST_EXPECT(tb_instrument_preset_load(types, bytes, length, NULL, &again, &error) ==
                           TB_INSTRUMENT_OK);
            TB_TEST_EXPECT_STRING(error.message, ==, "");
        }
        TB_TEST_REQUIRE(again != NULL);
        /* The JSON of both is the same to the byte, and it holds all there is. */
        tb_stream second = written(again, false);
        size_t second_length = 0;
        const unsigned char *const second_bytes = tb_stream_buffer_bytes(&second, &second_length);
        TB_TEST_REQUIRE(second_length == text_length);
        TB_TEST_EXPECT(memcmp(second_bytes, text_bytes, text_length) == 0);
        tb_stream_close(&second);
        tb_stream_close(&file);
        tb_instrument_preset_destroy(again);
    }
    tb_stream_close(&text);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_preset, a_damaged_compact_file_is_refused)
{
    tb_instrument_types *const types = types_with(&kind);
    tb_instrument_preset *const preset = full_preset(types);
    tb_stream file = written(preset, true);
    size_t length = 0;
    const unsigned char *const bytes = tb_stream_buffer_bytes(&file, &length);
    unsigned char copy[512] = {0};
    TB_TEST_REQUIRE(length < sizeof(copy));
    for (size_t cut = 0; cut < length; cut++)
    {
        tb_instrument_preset *again = NULL;
        TB_TEST_EXPECT(tb_instrument_preset_load(types, bytes, cut, NULL, &again, NULL) !=
                       TB_INSTRUMENT_OK);
        TB_TEST_EXPECT(again == NULL);
    }
    for (size_t at = 0; at < length; at++)
    {
        for (unsigned bit = 0; bit < 8; bit++)
        {
            tb_instrument_preset *again = NULL;
            memcpy(copy, bytes, length);
            copy[at] = (unsigned char)(copy[at] ^ (1u << bit));
            /* Some are another right file; none does harm. */
            (void)tb_instrument_preset_load(types, copy, length, NULL, &again, NULL);
            tb_instrument_preset_destroy(again);
        }
    }
    tb_stream_close(&file);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_preset, what_is_wrong_is_told_with_its_place)
{
    static const struct
    {
        const char *text;
        tb_instrument_result result;
        size_t line;
        const char *where;
        const char *says;
    } wrongs[] = {
        {"{", TB_INSTRUMENT_MALFORMED, 1, "", "not JSON"},
        {"[]", TB_INSTRUMENT_MALFORMED, 1, "", "an object"},
        {"{\"layers\":[]}", TB_INSTRUMENT_MALFORMED, 1, "format", "badger-instrument"},
        {HEAD "\"layers\":[]}", TB_INSTRUMENT_MALFORMED, 1, "layers", "1 to 64"},
        {HEAD "\"layers\":[3]}", TB_INSTRUMENT_MALFORMED, 1, "layers[0]", "an object"},
        {HEAD "\"extra\":1}", TB_INSTRUMENT_MALFORMED, 1, "", "extra"},
        {"{\"format\":\"badger-instrument\",\n\"version\":9}", TB_INSTRUMENT_UNSUPPORTED, 2,
         "version", "newer"},
        {HEAD "\"layers\":[{}]}", TB_INSTRUMENT_MALFORMED, 1, "layers[0]", "type"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":3}", TB_INSTRUMENT_MALFORMED, 1,
         "effects", "at most 16"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[3]}", TB_INSTRUMENT_MALFORMED, 1,
         "effects[0]", "an object"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{}]}", TB_INSTRUMENT_MALFORMED, 1,
         "effects[0]", "type"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{\"wet\":1}]}",
         TB_INSTRUMENT_MALFORMED, 1, "effects[0]", "wet"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{\"type\":\"none\"}]}",
         TB_INSTRUMENT_NOT_FOUND, 1, "effects[0]", "\"none\""},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{\"type\":\"delay\"},{\"type\":"
              "\"delay\"}]}",
         TB_INSTRUMENT_MALFORMED, 1, "effects[1]", "no other"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{\"type\":\"delay\","
              "\"type_version\":99}]}",
         TB_INSTRUMENT_UNSUPPORTED, 1, "effects[0]", "version 99"},
        {HEAD "\"layers\":[{\"type\":\"kind\"}],\"effects\":[{\"type\":\"delay\","
              "\"parameters\":{\"time\":9}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "effects[0].parameters.time", "to 2"},
        {HEAD "\"layers\":[{\"type\":\"none\"}]}", TB_INSTRUMENT_NOT_FOUND, 1, "layers[0]",
         "\"none\""},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"type_version\":4}]}", TB_INSTRUMENT_UNSUPPORTED, 1,
         "layers[0]", "version 4"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"colour\":4}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].colour", "no such member"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"notes\":[5,1]}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].notes", "above"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"notes\":[5]}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].notes", "two numbers"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"velocities\":[0,2]}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].velocities", "0 to 1"},
        {HEAD "\"layers\":[{\"type\":\"kind\"},{\"type\":\"kind\"}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[1]", "a name"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"name\":\"Bad\"}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].name", "a-z"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\n\"parameters\":{\"bite\":2}}]}",
         TB_INSTRUMENT_MALFORMED, 2, "layers[0].parameters.bite", "0 to 1"},
        {HEAD
         "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\"parameters\":{\"bite\":\"x\"}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters.bite", "a number"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\"parameters\":{\"count\":1.5}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters.count", "whole"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\"parameters\":{\"loud\":1}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters.loud", "true or false"},
        {HEAD
         "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\"parameters\":{\"shape\":\"x\"}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters.shape", "round"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"type_version\":3,\"parameters\":{\"glow\":1}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters.glow", "no such parameter"},
        {HEAD "\"parameters\":{\"bite\":1}}", TB_INSTRUMENT_MALFORMED, 1, "parameters.bite",
         "no such parameter"},
        {HEAD "\"parameters\":[]}", TB_INSTRUMENT_MALFORMED, 1, "parameters", "an object"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":1}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].samples", "an array"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":[1]}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].samples[0]", "an object"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":[{}]}]}", TB_INSTRUMENT_MALFORMED, 1,
         "layers[0].samples[0]", "pcm16"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":[{\"pcm16\":\"AAA=\",\"loop\":[0,9]}]}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].samples[0]", "loop"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":[{\"pcm16\":7}]}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].samples[0]", "text"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"samples\":[{\"size\":7}]}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].samples[0]", "size"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"parameters\":{\"ever\":1}}]}",
         TB_INSTRUMENT_MALFORMED, 1, "layers[0].parameters", "ever"},
        {HEAD "\"layers\":[{\"type\":\"kind\",\"parameters\":{\"never\":1}}]}",
         TB_INSTRUMENT_UNSUPPORTED, 1, "layers[0].parameters", "version 1 to 2"},
    };
    tb_instrument_types *const types = types_with(&kind);
    for (size_t index = 0; index < sizeof(wrongs) / sizeof(wrongs[0]); index++)
    {
        tb_instrument_preset *preset = NULL;
        tb_sound_file_error error = TB_ZERO;
        const size_t length = tb_str_length(wrongs[index].text);
        TB_TEST_EXPECT(tb_instrument_preset_load(types, wrongs[index].text, length, NULL, &preset,
                                                 &error) == wrongs[index].result);
        TB_TEST_EXPECT(preset == NULL);
        TB_TEST_EXPECT_UINT(error.line, ==, wrongs[index].line);
        TB_TEST_EXPECT_STRING(error.where, ==, wrongs[index].where);
        if (tb_str_find(error.message, 0, TB_STR_END, wrongs[index].says) == TB_STR_NOT_FOUND)
        {
            TB_TEST_EXPECT_STRING(error.message, ==, wrongs[index].says);
        }
    }
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_preset, an_older_file_is_brought_up_to_date)
{
    static const char text[] =
        HEAD "\"name\":\"Old\",\"layers\":[{\"type\":\"kind\",\"type_version\":1,"
             "\"parameters\":{\"edge\":25,\"glow\":3,\"loud\":true,\"shape\":\"flat\"}}]}";
    tb_instrument_types *const types = types_with(&kind);
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_load(types, text, sizeof(text) - 1, NULL, &preset, NULL) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_EXPECT_STRING(tb_instrument_preset_name(preset), ==, "Old");
    TB_TEST_EXPECT_FLOAT(value_of(preset, "bite"), ==, 0.25f);
    TB_TEST_EXPECT(value_of(preset, "count") == 4.0f);
    TB_TEST_EXPECT(value_of(preset, "loud") == 1.0f);
    TB_TEST_EXPECT(value_of(preset, "shape") == 1.0f);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_preset, units_and_articulations_have_names)
{
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_HERTZ), ==, "Hz");
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_SECONDS), ==, "s");
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_DECIBELS), ==, "dB");
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_SEMITONES), ==, "st");
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_CENTS), ==, "ct");
    TB_TEST_EXPECT_STRING(tb_sound_unit_name(TB_SOUND_UNIT_NONE), ==, "");
    TB_TEST_EXPECT_STRING(tb_articulation_name(TB_ARTICULATION_MUTE), ==, "mute");
    TB_TEST_EXPECT_STRING(tb_articulation_name(TB_ARTICULATION_COUNT), ==, "unknown");
    TB_TEST_EXPECT_STRING(tb_instrument_result_name(TB_INSTRUMENT_TOO_LARGE), ==, "too large");
}
