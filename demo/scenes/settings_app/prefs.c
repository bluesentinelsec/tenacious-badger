/* The preferences a settings application edits: see prefs.h. */
#include "prefs.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <string.h>

#define PREFS_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

const char *const prefs_look_names[PREFS_LOOK_COUNT] = {"badger", "solarized", "classic"};

static const char *const prefs_category_names[PREFS_CATEGORY_COUNT] = {"General", "Appearance",
                                                                       "Editor", "Audio"};
static const char *const prefs_languages[] = {"English", "Spanish", "French", "German", "Japanese"};
static const char *const prefs_looks[PREFS_LOOK_COUNT] = {"Badger", "Solarized", "Classic"};
static const char *const prefs_wraps[] = {"Off", "At the window", "At a column"};

/* Every member, a page after another: prefs_pages says where each page's
 * begin. */
static const tb_data_member prefs_table[] = {
    /* General. */
    {.name = "name",
     .label = "Your name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Written into what you make. 1 to 31 characters.",
     .default_json = "\"Player\"",
     TB_DATA_MEMBER(prefs, name)},
    {.name = "language",
     .label = "Language",
     .kind = TB_DATA_KIND_ENUM,
     .choices = prefs_languages,
     .choice_count = PREFS_COUNT_OF(prefs_languages),
     TB_DATA_MEMBER(prefs, language)},
    {.name = "autosave",
     .label = "Save as I work",
     .kind = TB_DATA_KIND_BOOL,
     .group = "Saving",
     .default_json = "true",
     TB_DATA_MEMBER(prefs, autosave)},
    {.name = "autosave_minutes",
     .label = "Every (minutes)",
     .kind = TB_DATA_KIND_INT,
     .group = "Saving",
     .minimum = 1.0,
     .maximum = 60.0,
     .doc = "From 1 to 60.",
     .default_json = "5",
     TB_DATA_MEMBER(prefs, autosave_minutes)},
    {.name = "check_updates",
     .label = "Look for updates",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     TB_DATA_MEMBER(prefs, check_updates)},
    /* Appearance. */
    {.name = "look",
     .label = "Look",
     .kind = TB_DATA_KIND_ENUM,
     .choices = prefs_looks,
     .choice_count = PREFS_LOOK_COUNT,
     TB_DATA_MEMBER(prefs, look)},
    {.name = "dark",
     .label = "Dark",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     TB_DATA_MEMBER(prefs, dark)},
    {.name = "accent",
     .label = "Accent",
     .kind = TB_DATA_KIND_COLOR,
     .doc = "The color of what is chosen.",
     .default_json = "[0.04, 0.52, 1, 1]",
     TB_DATA_MEMBER(prefs, accent)},
    /* Editor. */
    {.name = "font_size",
     .label = "Font size",
     .kind = TB_DATA_KIND_INT,
     .minimum = 8.0,
     .maximum = 32.0,
     .default_json = "14",
     TB_DATA_MEMBER(prefs, font_size)},
    {.name = "tab_width",
     .label = "Tab width",
     .kind = TB_DATA_KIND_INT,
     .group = "Indentation",
     .minimum = 1.0,
     .maximum = 16.0,
     .default_json = "4",
     TB_DATA_MEMBER(prefs, tab_width)},
    {.name = "spaces",
     .label = "Indent with spaces",
     .kind = TB_DATA_KIND_BOOL,
     .group = "Indentation",
     .default_json = "true",
     TB_DATA_MEMBER(prefs, spaces)},
    {.name = "show_whitespace",
     .label = "Show whitespace",
     .kind = TB_DATA_KIND_BOOL,
     .group = "Indentation",
     TB_DATA_MEMBER(prefs, show_whitespace)},
    {.name = "wrap",
     .label = "Wrap lines",
     .kind = TB_DATA_KIND_ENUM,
     .group = "Wrapping",
     .choices = prefs_wraps,
     .choice_count = PREFS_COUNT_OF(prefs_wraps),
     TB_DATA_MEMBER(prefs, wrap)},
    {.name = "wrap_column",
     .label = "Column",
     .kind = TB_DATA_KIND_INT,
     .group = "Wrapping",
     .minimum = 40.0,
     .maximum = 200.0,
     .default_json = "100",
     TB_DATA_MEMBER(prefs, wrap_column)},
    /* Audio. */
    {.name = "master",
     .label = "Master",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     .default_json = "0.8",
     TB_DATA_MEMBER(prefs, master)},
    {.name = "music",
     .label = "Music",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     .default_json = "0.6",
     TB_DATA_MEMBER(prefs, music)},
    {.name = "effects",
     .label = "Effects",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     .default_json = "0.8",
     TB_DATA_MEMBER(prefs, effects)},
    {.name = "mute_unfocused",
     .label = "Mute in the background",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     TB_DATA_MEMBER(prefs, mute_unfocused)},
};

/* Where each page's members begin in the table, and one past the last. */
static const size_t prefs_pages[PREFS_CATEGORY_COUNT + 1] = {0, 5, 8, 14,
                                                             PREFS_COUNT_OF(prefs_table)};

const char *prefs_category_name(prefs_category category)
{
    return (int32_t)category >= 0 && category < PREFS_CATEGORY_COUNT
               ? prefs_category_names[category]
               : "";
}

const tb_data_member *prefs_members(size_t *count)
{
    *count = PREFS_COUNT_OF(prefs_table);
    return prefs_table;
}

const tb_data_member *prefs_fields(prefs_category category, size_t *count)
{
    if ((int32_t)category < 0 || category >= PREFS_CATEGORY_COUNT)
    {
        *count = 0;
        return NULL;
    }
    *count = prefs_pages[category + 1] - prefs_pages[category];
    return &prefs_table[prefs_pages[category]];
}

void prefs_defaults(prefs *values)
{
    *values = TB_LITERAL(prefs) TB_ZERO;
    /* The table's defaults are of its members' kinds: this cannot fail. */
    (void)tb_data_struct_defaults(prefs_table, PREFS_COUNT_OF(prefs_table), values, NULL);
}

bool prefs_equal(const prefs *left, const prefs *right)
{
    return tb_data_struct_equal(prefs_table, PREFS_COUNT_OF(prefs_table), left, right);
}

static bool prefs_refuse(const char **reason, const char *why)
{
    if (reason != NULL)
    {
        *reason = why;
    }
    return false;
}

bool prefs_check(const tb_data_member *field, const tb_data_value *value, const char **reason)
{
    if (field->kind != TB_DATA_KIND_STRING)
    {
        return true;
    }
    const size_t length = tb_str_length(value->text);
    if (length == 0)
    {
        return prefs_refuse(reason, "A name cannot be empty.");
    }
    if (length >= field->size)
    {
        return prefs_refuse(reason, "A name is 31 characters at most.");
    }
    for (size_t at = 0; at < length; at++)
    {
        if ((unsigned char)value->text[at] < ' ')
        {
            return prefs_refuse(reason, "A name has no line break.");
        }
    }
    return true;
}

tb_data_result prefs_save(const prefs *values, const char *path, tb_data_struct_error *error)
{
    return tb_data_struct_save_file(path, prefs_table, PREFS_COUNT_OF(prefs_table), values, error);
}

tb_data_result prefs_load(prefs *values, const char *path, tb_data_struct_error *error)
{
    prefs loaded = *values;
    tb_data_value name = TB_ZERO;
    const char *reason = "";

    const tb_data_result result =
        tb_data_struct_load_file(path, prefs_table, PREFS_COUNT_OF(prefs_table), &loaded, error);
    if (result != TB_DATA_OK)
    {
        return result;
    }
    /* The application's own rule, which no table says: a name is not empty. */
    (void)tb_data_member_get(&prefs_table[0], &loaded, 0, &name);
    if (!prefs_check(&prefs_table[0], &name, &reason))
    {
        if (error != NULL)
        {
            *error = TB_LITERAL(tb_data_struct_error){.result = TB_DATA_INVALID, .reason = reason};
            (void)tb_fmt_buffer(error->member, sizeof(error->member), "%s", prefs_table[0].name);
            (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s: %s", path, reason);
        }
        return TB_DATA_INVALID;
    }
    *values = loaded;
    return TB_DATA_OK;
}
