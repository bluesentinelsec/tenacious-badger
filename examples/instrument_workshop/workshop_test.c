/* The workshop with no window and no device: an instrument is changed,
 * kept, changed in its file by another program, and listened to.
 *
 * Exit status: 0 when it did what it should; 1, with what it did not on
 * standard error. */
#include "workshop.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/instrument_catalog.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <math.h>
#include <stdlib.h>

#define RATE 48000.0f
#define BLOCK 480
#define MOST_WAITS 1000
#define WAIT_NANOSECONDS UINT64_C(10000000)

static int failures = 0;

static void expect(bool holds, const char *what)
{
    if (!holds)
    {
        (void)tb_fmt_print_error("workshop_test: %s\n", what);
        failures++;
    }
}

/* How much is heard over some hundredths of a second, and how much of it
 * moves fast, which is what is bright. */
typedef struct heard
{
    double power;
    double bright;
} heard;

static heard listen(workshop *shop, size_t blocks)
{
    heard sum = {0};
    float last = 0.0f;

    for (size_t block = 0; block < blocks; block++)
    {
        float samples[BLOCK] = {0};
        tb_band_render(shop->band, samples, BLOCK, 1);
        for (size_t at = 0; at < BLOCK; at++)
        {
            const double step = (double)(samples[at] - last);
            sum.power += (double)samples[at] * (double)samples[at];
            sum.bright += step * step;
            last = samples[at];
        }
    }
    sum.bright = sum.power > 0.0 ? sum.bright / sum.power : 0.0;
    return sum;
}

static heard strike(workshop *shop)
{
    workshop_note(shop, 48, true);
    const heard struck = listen(shop, 30);
    workshop_note(shop, 48, false);
    (void)listen(shop, 300);
    return struck;
}

static size_t find(const workshop *shop, const char *name)
{
    const size_t found = tb_instrument_preset_find(workshop_preset(shop), name);

    expect(found < tb_instrument_preset_parameter_count(workshop_preset(shop)), name);
    return found;
}

static void check_sliders(const workshop *shop)
{
    const tb_instrument_preset *const preset = workshop_preset(shop);

    for (size_t index = 0; index < tb_instrument_preset_parameter_count(preset); index++)
    {
        const tb_sound_parameter *const parameter =
            tb_instrument_preset_parameter(preset, index, NULL);
        const float value = tb_instrument_preset_get(preset, index);
        const float back = workshop_value(parameter, workshop_position(parameter, value));
        const float near = 0.001f * (parameter->maximum - parameter->minimum);
        expect(fabsf(back - value) <= near, parameter->name);
    }
}

static void check_types(workshop *shop)
{
    const tb_instrument_types *const types = tb_band_types(shop->band);

    for (size_t index = 0; index < tb_instrument_types_count(types); index++)
    {
        const char *const name = tb_instrument_types_at(types, index)->name;
        expect(workshop_begin_type(shop, name), name);
        (void)listen(shop, 1);
        (void)workshop_update(shop);
        expect(tb_str_equal(tb_instrument_preset_name(workshop_preset(shop)), name),
               "a new instrument is of the type asked for");
        check_sliders(shop);
    }
}

/* Wait for the system to say that the file changed. */
static bool wait_for_change(workshop *shop, const char *said)
{
    for (size_t wait = 0; wait < MOST_WAITS; wait++)
    {
        (void)workshop_update(shop);
        (void)listen(shop, 1);
        if (tb_str_find(shop->said, 0, TB_STR_END, said) != TB_STR_NOT_FOUND)
        {
            return true;
        }
        tb_platform_sleep(WAIT_NANOSECONDS);
    }
    return false;
}

static void write_text(const workshop *shop, const char *text)
{
    expect(tb_fs_replace_file(tb_path_from_string(shop->path), text, tb_str_length(text)) ==
               TB_FS_OK,
           "the file is written by another program");
}

static void check_reload(workshop *shop)
{
    /* What an editor would write: the same type, darker. */
    static const char *const edited =
        "{\"format\": \"badger-instrument\", \"version\": 1, \"name\": \"Edited\",\n"
        " \"layers\": [{\"type\": \"subtractive\", \"type_version\": 1, \"parameters\": "
        "{\"cutoff\": 200}}]}\n";

    if (shop->watcher == NULL)
    {
        return;
    }
    write_text(shop, edited);
    expect(wait_for_change(shop, "read again"), "a file that was saved is heard");
    expect(tb_str_equal(tb_instrument_preset_name(workshop_preset(shop)), "Edited") &&
               tb_instrument_preset_get(workshop_preset(shop), find(shop, "cutoff")) == 200.0f,
           "and shown");
    write_text(shop, "{\n\"format\": \"badger-instrument\", \"version\": 1, \"layers\": 7}\n");
    expect(wait_for_change(shop, "line 2"), "what is wrong in a file is said, with its line");
    expect(tb_str_equal(tb_instrument_preset_name(workshop_preset(shop)), "Edited") &&
               strike(shop).power > 0.0,
           "and the instrument stays as it was");
}

static void check_keeping(workshop *shop, const char *path)
{
    workshop again = {0};
    char sound[WORKSHOP_PATH] = {0};
    tb_fs_info info = {0};
    size_t length = 0;

    expect(workshop_begin_type(shop, "subtractive"), "a synthesizer is begun");
    (void)listen(shop, 1);
    const heard open = strike(shop);
    workshop_set(shop, find(shop, "cutoff"), 300.0f);
    const heard dark = strike(shop);
    expect(open.power > 0.0 && dark.bright < open.bright * 0.8, "a filter that closes is heard");

    expect(workshop_save(shop), shop->said);
    expect(workshop_open(&again, path, RATE), again.said);
    expect(tb_instrument_preset_get(workshop_preset(&again), find(&again, "cutoff")) == 300.0f,
           "what was kept is what is opened");
    workshop_close(&again);

    expect(workshop_export(shop), shop->said);
    (void)tb_path_replace_extension(tb_fs_native_style(), tb_path_from_string(path),
                                    tb_path_from_string(".wav"), sound, sizeof(sound), &length);
    expect(tb_fs_query(tb_path_from_string(sound), &info) == TB_FS_OK && info.size > 400000,
           "a phrase of four seconds is written");
}

int main(int count, char **values)
{
    workshop shop = {0};

    if (count != 2)
    {
        (void)tb_fmt_print_error("usage: workshop_test FILE\n");
        return EXIT_FAILURE;
    }
    (void)tb_fs_remove(tb_path_from_string(values[1]));
    if (!workshop_open(&shop, values[1], RATE))
    {
        expect(false, shop.said);
    }
    else
    {
        expect(strike(&shop).power > 0.0, "a new file begins as something to play");
        expect(workshop_begin_from(&shop, "jazz-guitar") && !workshop_begin_from(&shop, "kazoo"),
               "the catalog is what there is to begin from");
        check_types(&shop);
        check_keeping(&shop, values[1]);
        check_reload(&shop);
    }
    workshop_close(&shop);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
