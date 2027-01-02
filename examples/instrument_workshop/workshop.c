#include "workshop.h"

#include "badger/band_export.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/hash.h"
#include "badger/instrument_catalog.h"
#include "badger/path.h"
#include "badger/sequence.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <math.h>

#define MOST_PRESET_BYTES ((size_t)16 << 20)
#define VELOCITY 0.8f
/* Of a slider of hertz whose least is 0. */
#define LEAST_HERTZ 0.1f

static bool say(workshop *shop, bool done, const char *what, const char *more)
{
    (void)tb_fmt_buffer(shop->said, sizeof(shop->said), "%s%s%s", what, more[0] != '\0' ? ": " : "",
                        more);
    return done;
}

static tb_instrument_types *types_of(const workshop *shop)
{
    return tb_band_types(shop->band);
}

const tb_instrument_preset *workshop_preset(const workshop *shop)
{
    return shop->waiting != NULL ? shop->waiting
                                 : tb_instrument_get_preset(tb_band_instrument(shop->band, 0, 0));
}

/* Give the band a preset, which is the workshop's from here. What sounds
 * goes on. */
static void take(workshop *shop, tb_instrument_preset *preset)
{
    tb_instrument_preset_destroy(shop->waiting);
    shop->waiting = preset;
    if (tb_band_set_instrument(shop->band, 0, 0, preset) != TB_BAND_BUSY)
    {
        tb_instrument_preset_destroy(preset);
        shop->waiting = NULL;
    }
}

/* Read the file. NULL when it is what it was, and, with what is wrong and
 * where, when it is no instrument. */
static tb_instrument_preset *read_file(workshop *shop)
{
    tb_fs_buffer bytes = {0};
    tb_sound_file_error error = {0};
    tb_instrument_preset *preset = NULL;
    char where[WORKSHOP_TEXT] = {0};
    const tb_fs_result opened = tb_fs_read_changed_file(tb_path_from_string(shop->path), NULL,
                                                        MOST_PRESET_BYTES, NULL, &bytes);

    if (opened != TB_FS_OK)
    {
        (void)say(shop, false, shop->name, tb_fs_result_name(opened));
        return NULL;
    }
    const uint64_t held = tb_hash_bytes(bytes.data, bytes.length);
    if (held == shop->known)
    {
        tb_fs_buffer_free(&bytes);
        return NULL;
    }
    shop->known = held;
    if (tb_instrument_preset_load(types_of(shop), bytes.data, bytes.length, NULL, &preset,
                                  &error) != TB_INSTRUMENT_OK)
    {
        (void)tb_fmt_buffer(where, sizeof(where), "line %zu, %s: %s", error.line, error.where,
                            error.message);
        (void)say(shop, false, shop->name, where);
    }
    tb_fs_buffer_free(&bytes);
    return preset;
}

static void watch(workshop *shop)
{
    char directory[WORKSHOP_PATH] = {0};
    size_t length = 0;

    if (tb_path_parent(tb_fs_native_style(), tb_path_from_string(shop->path), directory,
                       sizeof(directory), &length) == TB_PATH_OK)
    {
        (void)tb_watcher_open(tb_path_from_string(directory[0] != '\0' ? directory : "."), NULL,
                              &shop->watcher);
    }
}

bool workshop_open(workshop *shop, const char *path, float rate)
{
    const tb_band_options options = {.rate = rate};
    const size_t slash = tb_str_rfind_any(path, 0, TB_STR_END, "/\\");
    tb_instrument_preset *preset = NULL;
    bool there = false;

    *shop = (workshop){.rate = rate};
    (void)tb_fmt_buffer(shop->path, sizeof(shop->path), "%s", path);
    (void)tb_fmt_buffer(shop->name, sizeof(shop->name), "%s",
                        slash != TB_STR_NOT_FOUND ? path + slash + 1 : path);
    if (tb_band_create(&options, &shop->band) != TB_BAND_OK)
    {
        return say(shop, false, "no instrument is played at this rate", "");
    }
    there = tb_fs_query(tb_path_from_string(path), &(tb_fs_info){0}) == TB_FS_OK;
    if (there)
    {
        preset = read_file(shop);
    }
    if (preset == NULL &&
        tb_instrument_catalog_load(types_of(shop), "piano", NULL, &preset) != TB_INSTRUMENT_OK)
    {
        return say(shop, false, "the catalog has no piano", "");
    }
    if (!there)
    {
        (void)say(shop, true, shop->name, "new, from the catalog's piano");
    }
    else if (shop->said[0] == '\0')
    {
        (void)say(shop, true, shop->name, "read");
    }
    const bool added = tb_band_add_preset(shop->band, "workshop", preset, NULL) == TB_BAND_OK;
    tb_instrument_preset_destroy(preset);
    watch(shop);
    return added;
}

void workshop_close(workshop *shop)
{
    tb_watcher_close(shop->watcher);
    tb_instrument_preset_destroy(shop->waiting);
    tb_band_destroy(shop->band);
    *shop = (workshop){0};
}

bool workshop_update(workshop *shop)
{
    tb_watcher_change change = {0};
    bool changed = false;

    if (shop->waiting != NULL)
    {
        take(shop, tb_instrument_preset_duplicate(shop->waiting, NULL));
    }
    while (shop->watcher != NULL && tb_watcher_next(shop->watcher, 0, &change) == TB_WATCH_OK)
    {
        changed = changed ||
                  (change.kind == TB_WATCHER_CHANGED && tb_str_equal(change.path.data, shop->name));
    }
    if (!changed)
    {
        return false;
    }
    /* What was saved here is no news. A file with something wrong in it says
     * so, and the instrument stays as it was. */
    tb_instrument_preset *const preset = read_file(shop);
    if (preset == NULL)
    {
        return false;
    }
    take(shop, preset);
    return say(shop, true, shop->name, "read again");
}

bool workshop_begin_from(workshop *shop, const char *name)
{
    tb_instrument_preset *preset = NULL;
    const tb_instrument_result result =
        tb_instrument_catalog_load(types_of(shop), name, NULL, &preset);

    if (result != TB_INSTRUMENT_OK)
    {
        return say(shop, false, name, tb_instrument_result_name(result));
    }
    take(shop, preset);
    return say(shop, true, "from the catalog", name);
}

bool workshop_begin_type(workshop *shop, const char *type)
{
    tb_instrument_preset *preset = NULL;
    const tb_instrument_result result =
        tb_instrument_preset_create(types_of(shop), type, NULL, &preset);

    if (result != TB_INSTRUMENT_OK)
    {
        return say(shop, false, type, tb_instrument_result_name(result));
    }
    tb_instrument_preset_rename(preset, type);
    take(shop, preset);
    return say(shop, true, "a new instrument of the type", type);
}

void workshop_set(workshop *shop, size_t parameter, float value)
{
    const tb_instrument_preset *const now = workshop_preset(shop);
    tb_instrument_preset *changed = NULL;

    if (shop->waiting == NULL &&
        tb_instrument_set(tb_band_instrument(shop->band, 0, 0), parameter, value))
    {
        return;
    }
    changed = tb_instrument_preset_duplicate(now, NULL);
    tb_instrument_preset_set(changed, parameter, value);
    take(shop, changed);
}

float workshop_position(const tb_sound_parameter *parameter, float value)
{
    const float range = parameter->maximum - parameter->minimum;

    if (!(range > 0.0f))
    {
        return 0.0f;
    }
    if (parameter->unit == TB_SOUND_UNIT_HERTZ)
    {
        const float least = fmaxf(parameter->minimum, LEAST_HERTZ);
        return value <= least ? 0.0f : log2f(value / least) / log2f(parameter->maximum / least);
    }
    const float share = (value - parameter->minimum) / range;
    return parameter->unit == TB_SOUND_UNIT_SECONDS ? cbrtf(share) : share;
}

float workshop_value(const tb_sound_parameter *parameter, float position)
{
    if (parameter->unit == TB_SOUND_UNIT_HERTZ)
    {
        const float least = fmaxf(parameter->minimum, LEAST_HERTZ);
        return position <= 0.0f ? parameter->minimum
                                : least * powf(parameter->maximum / least, position);
    }
    const float share =
        parameter->unit == TB_SOUND_UNIT_SECONDS ? position * position * position : position;
    return tb_sound_parameter_keep(
        parameter, parameter->minimum + share * (parameter->maximum - parameter->minimum));
}

void workshop_note(workshop *shop, int note, bool down)
{
    const uint32_t id = (uint32_t)note + 1;
    const tb_music_event event =
        down ? tb_music_note_on(0, id, (float)note, VELOCITY) : tb_music_note_off(0, id);

    (void)tb_band_send(shop->band, 0, &event);
}

bool workshop_save(workshop *shop)
{
    tb_stream text = {0};
    size_t length = 0;
    tb_fs_result written = TB_FS_OK;

    tb_stream_open_buffer(NULL, &text);
    if (tb_instrument_preset_save(workshop_preset(shop), &text) != TB_INSTRUMENT_OK)
    {
        (void)tb_stream_close(&text);
        return say(shop, false, shop->name, "it cannot be written");
    }
    /* Whole or not at all: whoever watches the file never reads a half. */
    const unsigned char *const bytes = tb_stream_buffer_bytes(&text, &length);
    shop->known = tb_hash_bytes(bytes, length);
    written = tb_fs_replace_file(tb_path_from_string(shop->path), bytes, length);
    (void)tb_stream_close(&text);
    return written == TB_FS_OK ? say(shop, true, shop->name, "saved")
                               : say(shop, false, shop->name, tb_fs_result_name(written));
}

/* A scale up, and the chord it is of: high and low, short and long. */
static tb_sequence *write_phrase(void)
{
    static const float scale[] = {48.0f, 52.0f, 55.0f, 60.0f, 64.0f, 67.0f, 72.0f, 76.0f};
    static const float chord[] = {48.0f, 55.0f, 64.0f, 72.0f};
    tb_sequence *const phrase = tb_sequence_create(NULL);

    (void)tb_sequence_add_track(phrase, "workshop", NULL);
    for (size_t index = 0; index < sizeof(scale) / sizeof(scale[0]); index++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time((int64_t)index, 2),
                                       .length = tb_sequence_time(1, 2),
                                       .note = scale[index],
                                       .velocity = index % 2 == 0 ? 0.8f : 0.5f};
        (void)tb_sequence_add_note(phrase, 0, &note);
    }
    for (size_t index = 0; index < sizeof(chord) / sizeof(chord[0]); index++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time(4, 1),
                                       .length = tb_sequence_time(4, 1),
                                       .note = chord[index],
                                       .velocity = 0.7f};
        (void)tb_sequence_add_note(phrase, 0, &note);
    }
    return phrase;
}

bool workshop_export(workshop *shop)
{
    /* A band of its own, so that what is being played is not stopped. It
     * knows the same types. */
    const tb_band_options options = {.rate = shop->rate, .types = types_of(shop)};
    const tb_band_export_options how = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_band_export_report report = {0};
    char path[WORKSHOP_PATH] = {0};
    char text[WORKSHOP_TEXT] = {0};
    size_t length = 0;
    tb_band *band = NULL;
    tb_sequence *const phrase = write_phrase();
    bool done = false;

    if (tb_path_replace_extension(tb_fs_native_style(), tb_path_from_string(shop->path),
                                  tb_path_from_string(".wav"), path, sizeof(path),
                                  &length) == TB_PATH_OK &&
        tb_band_create(&options, &band) == TB_BAND_OK &&
        tb_band_add_preset(band, "workshop", workshop_preset(shop), NULL) == TB_BAND_OK)
    {
        done = tb_band_export(band, phrase, path, &how, &report) == TB_BAND_EXPORT_OK;
    }
    tb_band_destroy(band);
    tb_sequence_destroy(phrase);
    if (!done)
    {
        return say(shop, false, "no sound was written", report.message);
    }
    (void)tb_fmt_buffer(text, sizeof(text), "%.1f seconds, peak %.2f", report.seconds,
                        (double)report.peak);
    return say(shop, true, path, text);
}
