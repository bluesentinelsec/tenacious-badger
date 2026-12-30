/* Registries at scale: 10,000 types defined in the data model's registry,
 * found by name and removed; and 10,000 settings added, found, set, written
 * as a file's text and loaded from it.
 *
 * The names are made from their numbers and looked up in an order shuffled
 * from a fixed seed, the same in every run. The numbers are nanoseconds for
 * one entry: a registry whose time for an entry grows with its size shows
 * here, where a registry of a hundred hides it. */
#include "tb_bench.h"

#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>

#define REGISTRY_ENTRIES ((size_t)10000)
#define REGISTRY_NAME_CAPACITY ((size_t)40)
#define REGISTRY_SEED UINT64_C(10000)

/* Settings are in families, as an options menu groups them. */
#define REGISTRY_FAMILIES ((size_t)100)

typedef struct registry_state
{
    size_t entries;
    char (*names)[REGISTRY_NAME_CAPACITY]; /* Of the types, or of the settings. */
    size_t *order;                         /* Every index once, shuffled. */
    tb_data_registry *types;
    tb_settings *settings;
    char *text; /* The settings as a file's text. */
    size_t text_length;
} registry_state;

/* ---------------------------------------------------------------------------
 * The data model's types.
 * ------------------------------------------------------------------------- */

/* A type as a game's component is: a few fields of the common kinds. */
static void define_types(registry_state *state)
{
    static const tb_data_field_info fields[] = {
        {.name = "speed", .kind = TB_DATA_KIND_FLOAT, .default_json = "1.5"},
        {.name = "health", .kind = TB_DATA_KIND_INT, .default_json = "100"},
        {.name = "label", .kind = TB_DATA_KIND_STRING},
        {.name = "position", .kind = TB_DATA_KIND_VEC3},
    };
    uint64_t defined = 0;

    for (size_t index = 0; index < state->entries; index++)
    {
        const tb_data_type_info info = {
            .name = state->names[index], .role = TB_DATA_ROLE_COMPONENT, .origin = "game"};
        tb_data_type *type = NULL;

        if (tb_data_define_type(state->types, &info, &type) != TB_DATA_OK)
        {
            continue;
        }
        for (size_t field = 0; field < sizeof(fields) / sizeof(fields[0]); field++)
        {
            (void)tb_data_add_field(type, &fields[field]);
        }
        defined++;
    }
    tb_bench_keep(defined);
}

static void create_types(void *context)
{
    registry_state *const state = (registry_state *)context;

    state->types = tb_data_registry_create(NULL);
}

static void create_and_define_types(void *context)
{
    create_types(context);
    define_types((registry_state *)context);
}

static void destroy_types(void *context)
{
    registry_state *const state = (registry_state *)context;

    tb_data_registry_destroy(state->types);
    state->types = NULL;
}

static void run_define_types(void *context)
{
    define_types((registry_state *)context);
}

static void run_find_types(void *context)
{
    const registry_state *const state = (const registry_state *)context;
    uint64_t found = 0;

    for (size_t index = 0; index < state->entries; index++)
    {
        if (tb_data_find_type(state->types, state->names[state->order[index]]) != NULL)
        {
            found++;
        }
    }
    tb_bench_keep(found);
}

static void run_remove_types(void *context)
{
    const registry_state *const state = (const registry_state *)context;
    uint64_t removed = 0;

    for (size_t index = 0; index < state->entries; index++)
    {
        if (tb_data_remove_type(state->types, state->names[state->order[index]]) == TB_DATA_OK)
        {
            removed++;
        }
    }
    tb_bench_keep(removed);
}

static void measure_types(tb_bench *bench, registry_state *state)
{
    const tb_bench_case cases[3] = {
        {.name = "10,000 types: define one, with four fields",
         .variant = "tb_data_define_type",
         .operations = (double)state->entries,
         .setup = create_types,
         .run = run_define_types,
         .teardown = destroy_types,
         .context = state},
        {.name = "10,000 types: find one by name",
         .variant = "tb_data_find_type",
         .operations = (double)state->entries,
         .setup = create_and_define_types,
         .run = run_find_types,
         .teardown = destroy_types,
         .context = state},
        {.name = "10,000 types: remove one",
         .variant = "tb_data_remove_type",
         .operations = (double)state->entries,
         .setup = create_and_define_types,
         .run = run_remove_types,
         .teardown = destroy_types,
         .context = state},
    };

    for (size_t index = 0; index < state->entries; index++)
    {
        (void)tb_fmt_buffer(state->names[index], REGISTRY_NAME_CAPACITY, "game.component_%05zu",
                            index);
    }
    /* Apart, so that each is timed against a registry that only it changed. */
    tb_bench_measure(bench, "scale_registry", &cases[0], 1);
    tb_bench_measure(bench, "scale_registry", &cases[1], 1);
    tb_bench_measure(bench, "scale_registry", &cases[2], 1);
}

/* ---------------------------------------------------------------------------
 * Settings.
 * ------------------------------------------------------------------------- */

/* A setting of each type in turn, as a game's are mixed. */
static void add_settings(registry_state *state)
{
    static const char *const choices[] = {"low", "medium", "high"};
    char family[16] = {0};
    uint64_t added = 0;

    for (size_t index = 0; index < REGISTRY_FAMILIES; index++)
    {
        (void)tb_fmt_buffer(family, sizeof(family), "family%02zu", index);
        tb_settings_add_family(
            state->settings, TB_TEMPORARY(tb_settings_family, .name = family, .for_players = true));
    }
    for (size_t index = 0; index < state->entries; index++)
    {
        tb_setting_definition definition = {.name = state->names[index]};

        switch (index % 4)
        {
        case 0:
            definition.type = TB_SETTING_BOOLEAN;
            definition.boolean.default_value = true;
            break;
        case 1:
            definition.type = TB_SETTING_INTEGER;
            definition.integer.default_value = 60;
            definition.integer.minimum = 0;
            definition.integer.maximum = 1000000;
            break;
        case 2:
            definition.type = TB_SETTING_NUMBER;
            definition.number.default_value = 0.5;
            definition.number.minimum = 0.0;
            definition.number.maximum = 1.0;
            break;
        default:
            definition.type = TB_SETTING_CHOICE;
            definition.choice.names = choices;
            definition.choice.count = sizeof(choices) / sizeof(choices[0]);
            definition.choice.default_value = 1;
            break;
        }
        if (tb_settings_add(state->settings, &definition) != NULL)
        {
            added++;
        }
    }
    tb_bench_keep(added);
}

static void create_settings(void *context)
{
    registry_state *const state = (registry_state *)context;

    state->settings = tb_settings_create();
}

static void create_and_add_settings(void *context)
{
    create_settings(context);
    add_settings((registry_state *)context);
}

static void destroy_settings(void *context)
{
    registry_state *const state = (registry_state *)context;

    tb_settings_destroy(state->settings);
    state->settings = NULL;
}

static void run_add_settings(void *context)
{
    add_settings((registry_state *)context);
}

static void run_find_settings(void *context)
{
    const registry_state *const state = (const registry_state *)context;
    uint64_t found = 0;

    for (size_t index = 0; index < state->entries; index++)
    {
        if (tb_settings_find(state->settings, state->names[state->order[index]]) != NULL)
        {
            found++;
        }
    }
    tb_bench_keep(found);
}

/* Every setting given a value by its name, as a console command or a
 * command line gives one: found, the text read, the value checked. */
static void run_set_settings(void *context)
{
    const registry_state *const state = (const registry_state *)context;
    static const char *const values[4] = {"false", "144", "0.25", "high"};
    uint64_t set = 0;

    for (size_t index = 0; index < state->entries; index++)
    {
        const size_t entry = state->order[index];

        if (tb_settings_set(state->settings, TB_SETTING_LAYER_RUNTIME, state->names[entry],
                            values[entry % 4], NULL) == TB_SETTING_OK)
        {
            set++;
        }
    }
    tb_bench_keep(set);
}

static void run_write_settings(void *context)
{
    const registry_state *const state = (const registry_state *)context;
    size_t length = 0;
    char *const text = tb_settings_write_text(state->settings, NULL, &length);

    tb_bench_keep(length);
    tb_str_free(NULL, text);
}

static void run_load_settings(void *context)
{
    const registry_state *const state = (const registry_state *)context;

    tb_bench_keep(tb_settings_load_text(state->settings, TB_SETTING_LAYER_PLAYER_FILE, state->text,
                                        state->text_length, NULL, NULL));
}

/* The settings, each changed from its default so that a file lists it, and
 * the text of that file. */
static void create_changed_settings(void *context)
{
    registry_state *const state = (registry_state *)context;

    create_and_add_settings(state);
    run_set_settings(state);
    state->text = tb_settings_write_text(state->settings, NULL, &state->text_length);
}

static void destroy_changed_settings(void *context)
{
    registry_state *const state = (registry_state *)context;

    tb_str_free(NULL, state->text);
    state->text = NULL;
    destroy_settings(state);
}

static void measure_settings(tb_bench *bench, registry_state *state)
{
    const tb_bench_case cases[5] = {
        {.name = "10,000 settings: add one",
         .variant = "tb_settings_add",
         .operations = (double)state->entries,
         .setup = create_settings,
         .run = run_add_settings,
         .teardown = destroy_settings,
         .context = state},
        {.name = "10,000 settings: find one by name",
         .variant = "tb_settings_find",
         .operations = (double)state->entries,
         .setup = create_and_add_settings,
         .run = run_find_settings,
         .teardown = destroy_settings,
         .context = state},
        {.name = "10,000 settings: set one by name, from text",
         .variant = "tb_settings_set",
         .operations = (double)state->entries,
         .setup = create_and_add_settings,
         .run = run_set_settings,
         .teardown = destroy_settings,
         .context = state},
        {.name = "10,000 settings: write one into a file's text",
         .variant = "tb_settings_write_text",
         .operations = (double)state->entries,
         .setup = create_changed_settings,
         .run = run_write_settings,
         .teardown = destroy_changed_settings,
         .context = state},
        {.name = "10,000 settings: load one from a file's text",
         .variant = "tb_settings_load_text",
         .operations = (double)state->entries,
         .setup = create_changed_settings,
         .run = run_load_settings,
         .teardown = destroy_changed_settings,
         .context = state},
    };

    for (size_t index = 0; index < state->entries; index++)
    {
        (void)tb_fmt_buffer(state->names[index], REGISTRY_NAME_CAPACITY, "family%02zu.value_%05zu",
                            index % REGISTRY_FAMILIES, index);
    }
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_bench_measure(bench, "scale_registry", &cases[index], 1);
    }
}

void tb_bench_scale_registry(tb_bench *bench)
{
    registry_state state = {0};

    if (!tb_bench_wants(bench, "scale_registry"))
    {
        return;
    }
    state.entries = tb_bench_size(bench, REGISTRY_ENTRIES);
    state.names = (char (*)[REGISTRY_NAME_CAPACITY])tb_calloc(state.entries, sizeof(*state.names));
    state.order = (size_t *)tb_calloc(state.entries, sizeof(*state.order));
    tb_bench_shuffle(state.order, state.entries, REGISTRY_SEED);
    measure_types(bench, &state);
    measure_settings(bench, &state);
    tb_free(state.order);
    tb_free(state.names);
}
