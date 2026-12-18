/* The preferences a settings application edits: see prefs.h. */
#include "prefs.h"

#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/str.h"

#include <string.h>

#define PREFS_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))
#define PREFS_FIELD(member) .offset = offsetof(prefs, member), .size = sizeof(((prefs *)0)->member)

const char *const prefs_look_names[PREFS_LOOK_COUNT] = {"badger", "solarized", "classic"};

static const char *const prefs_category_names[PREFS_CATEGORY_COUNT] = {"General", "Appearance",
                                                                       "Editor", "Audio"};
static const char *const prefs_languages[] = {"English", "Spanish", "French", "German", "Japanese"};
static const char *const prefs_looks[PREFS_LOOK_COUNT] = {"Badger", "Solarized", "Classic"};
static const char *const prefs_wraps[] = {"Off", "At the window", "At a column"};

static const tb_inspector_field prefs_general[] = {
    {.name = "name",
     .label = "Your name",
     .type = TB_INSPECTOR_TEXT,
     .doc = "Written into what you make. 1 to 31 characters.",
     PREFS_FIELD(name)},
    {.name = "language",
     .label = "Language",
     .type = TB_INSPECTOR_ENUM,
     .choices = prefs_languages,
     .choice_count = PREFS_COUNT_OF(prefs_languages),
     PREFS_FIELD(language)},
    {.name = "autosave",
     .label = "Save as I work",
     .type = TB_INSPECTOR_BOOL,
     .group = "Saving",
     PREFS_FIELD(autosave)},
    {.name = "autosave_minutes",
     .label = "Every (minutes)",
     .type = TB_INSPECTOR_INT,
     .group = "Saving",
     .minimum = 1.0,
     .maximum = 60.0,
     .doc = "From 1 to 60.",
     PREFS_FIELD(autosave_minutes)},
    {.name = "check_updates",
     .label = "Look for updates",
     .type = TB_INSPECTOR_BOOL,
     PREFS_FIELD(check_updates)},
};

static const tb_inspector_field prefs_appearance[] = {
    {.name = "look",
     .label = "Look",
     .type = TB_INSPECTOR_ENUM,
     .choices = prefs_looks,
     .choice_count = PREFS_LOOK_COUNT,
     PREFS_FIELD(look)},
    {.name = "dark", .label = "Dark", .type = TB_INSPECTOR_BOOL, PREFS_FIELD(dark)},
    {.name = "accent",
     .label = "Accent",
     .type = TB_INSPECTOR_COLOR,
     .doc = "The color of what is chosen.",
     PREFS_FIELD(accent)},
};

static const tb_inspector_field prefs_editor[] = {
    {.name = "font_size",
     .label = "Font size",
     .type = TB_INSPECTOR_INT,
     .minimum = 8.0,
     .maximum = 32.0,
     PREFS_FIELD(font_size)},
    {.name = "tab_width",
     .label = "Tab width",
     .type = TB_INSPECTOR_INT,
     .group = "Indentation",
     .minimum = 1.0,
     .maximum = 16.0,
     PREFS_FIELD(tab_width)},
    {.name = "spaces",
     .label = "Indent with spaces",
     .type = TB_INSPECTOR_BOOL,
     .group = "Indentation",
     PREFS_FIELD(spaces)},
    {.name = "show_whitespace",
     .label = "Show whitespace",
     .type = TB_INSPECTOR_BOOL,
     .group = "Indentation",
     PREFS_FIELD(show_whitespace)},
    {.name = "wrap",
     .label = "Wrap lines",
     .type = TB_INSPECTOR_ENUM,
     .group = "Wrapping",
     .choices = prefs_wraps,
     .choice_count = PREFS_COUNT_OF(prefs_wraps),
     PREFS_FIELD(wrap)},
    {.name = "wrap_column",
     .label = "Column",
     .type = TB_INSPECTOR_INT,
     .group = "Wrapping",
     .minimum = 40.0,
     .maximum = 200.0,
     PREFS_FIELD(wrap_column)},
};

static const tb_inspector_field prefs_audio[] = {
    {.name = "master",
     .label = "Master",
     .type = TB_INSPECTOR_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     PREFS_FIELD(master)},
    {.name = "music",
     .label = "Music",
     .type = TB_INSPECTOR_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     PREFS_FIELD(music)},
    {.name = "effects",
     .label = "Effects",
     .type = TB_INSPECTOR_FLOAT,
     .minimum = 0.0,
     .maximum = 1.0,
     .step = 0.05,
     PREFS_FIELD(effects)},
    {.name = "mute_unfocused",
     .label = "Mute in the background",
     .type = TB_INSPECTOR_BOOL,
     PREFS_FIELD(mute_unfocused)},
};

const char *prefs_category_name(prefs_category category)
{
    return (int32_t)category >= 0 && category < PREFS_CATEGORY_COUNT
               ? prefs_category_names[category]
               : "";
}

const tb_inspector_field *prefs_fields(prefs_category category, size_t *count)
{
    switch (category)
    {
    case PREFS_GENERAL:
        *count = PREFS_COUNT_OF(prefs_general);
        return prefs_general;
    case PREFS_APPEARANCE:
        *count = PREFS_COUNT_OF(prefs_appearance);
        return prefs_appearance;
    case PREFS_EDITOR:
        *count = PREFS_COUNT_OF(prefs_editor);
        return prefs_editor;
    case PREFS_AUDIO:
        *count = PREFS_COUNT_OF(prefs_audio);
        return prefs_audio;
    case PREFS_CATEGORY_COUNT:
        break;
    }
    *count = 0;
    return NULL;
}

void prefs_defaults(prefs *values)
{
    *values = (prefs){.name = "Player",
                      .autosave = true,
                      .autosave_minutes = 5,
                      .check_updates = true,
                      .dark = true,
                      .accent = {0.04f, 0.52f, 1.0f, 1.0f},
                      .font_size = 14,
                      .tab_width = 4,
                      .spaces = true,
                      .wrap_column = 100,
                      .master = 0.8f,
                      .music = 0.6f,
                      .effects = 0.8f,
                      .mute_unfocused = true};
}

/* A field's value in a prefs, through the inspector's reading of a
 * structure: one reading for the window, the file and this. */
static bool prefs_get(const prefs *values, const tb_inspector_field *field,
                      tb_inspector_value *value)
{
    /* The source reads, and never writes, through `get`. */
    const tb_inspector_source source =
        tb_inspector_struct_source(field, 1, (void *)(uintptr_t)values);

    *value = (tb_inspector_value){.type = field->type};
    return source.get(source.object, field, value);
}

static bool prefs_set(prefs *values, const tb_inspector_field *field,
                      const tb_inspector_value *value)
{
    const tb_inspector_source source = tb_inspector_struct_source(field, 1, values);

    return source.set(source.object, field, value);
}

/* A field's value as a file's text. */
static void prefs_value_text(const tb_inspector_field *field, const tb_inspector_value *value,
                             char *text, size_t capacity)
{
    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        (void)tb_fmt_buffer(text, capacity, "%s", value->boolean ? "true" : "false");
        break;
    case TB_INSPECTOR_INT:
        (void)tb_fmt_buffer(text, capacity, "%d", (int)value->integer);
        break;
    case TB_INSPECTOR_FLOAT:
        (void)tb_fmt_buffer(text, capacity, "%g", value->number);
        break;
    case TB_INSPECTOR_TEXT:
        (void)tb_fmt_buffer(text, capacity, "%s", value->text);
        break;
    case TB_INSPECTOR_ENUM:
        (void)tb_fmt_buffer(text, capacity, "%s",
                            value->choice >= 0 && (size_t)value->choice < field->choice_count
                                ? field->choices[value->choice]
                                : "");
        break;
    case TB_INSPECTOR_COLOR:
        if (capacity >= TB_COLOR_TEXT_SIZE)
        {
            tb_color_format(value->color, true, text);
        }
        break;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
    case TB_INSPECTOR_TYPE_COUNT:
        text[0] = '\0';
        break;
    }
}

bool prefs_equal(const prefs *left, const prefs *right)
{
    char a[TB_INSPECTOR_TEXT_SIZE] = {0};
    char b[TB_INSPECTOR_TEXT_SIZE] = {0};

    /* Field by field, as text: a structure's padding is no part of it. */
    for (int32_t category = 0; category < PREFS_CATEGORY_COUNT; category++)
    {
        size_t count = 0;
        const tb_inspector_field *const fields = prefs_fields((prefs_category)category, &count);

        for (size_t index = 0; index < count; index++)
        {
            tb_inspector_value value = {0};

            (void)prefs_get(left, &fields[index], &value);
            prefs_value_text(&fields[index], &value, a, sizeof(a));
            (void)prefs_get(right, &fields[index], &value);
            prefs_value_text(&fields[index], &value, b, sizeof(b));
            if (!tb_str_equal(a, b))
            {
                return false;
            }
        }
    }
    return true;
}

static bool prefs_refuse(const char **reason, const char *why)
{
    if (reason != NULL)
    {
        *reason = why;
    }
    return false;
}

bool prefs_check(const tb_inspector_field *field, const tb_inspector_value *value,
                 const char **reason)
{
    if (field->type != TB_INSPECTOR_TEXT)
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

bool prefs_write(const prefs *values, tb_stream *sink)
{
    char text[TB_INSPECTOR_TEXT_SIZE] = {0};
    char line[TB_INSPECTOR_TEXT_SIZE + 64] = {0};

    for (int32_t category = 0; category < PREFS_CATEGORY_COUNT; category++)
    {
        size_t count = 0;
        const tb_inspector_field *const fields = prefs_fields((prefs_category)category, &count);
        size_t length = tb_fmt_buffer(line, sizeof(line), "%s# %s\n", category > 0 ? "\n" : "",
                                      prefs_category_name((prefs_category)category));

        if (tb_stream_write_all(sink, line, length) != TB_STREAM_OK)
        {
            return false;
        }
        for (size_t index = 0; index < count; index++)
        {
            tb_inspector_value value = {0};

            (void)prefs_get(values, &fields[index], &value);
            prefs_value_text(&fields[index], &value, text, sizeof(text));
            length = tb_fmt_buffer(line, sizeof(line), "%s = %s\n", fields[index].name, text);
            if (tb_stream_write_all(sink, line, length) != TB_STREAM_OK)
            {
                return false;
            }
        }
    }
    return true;
}

static tb_text prefs_trim(tb_text text)
{
    while (text.length > 0 && (text.bytes[0] == ' ' || text.bytes[0] == '\t'))
    {
        text.bytes++;
        text.length--;
    }
    while (text.length > 0 &&
           (text.bytes[text.length - 1] == ' ' || text.bytes[text.length - 1] == '\t' ||
            text.bytes[text.length - 1] == '\r'))
    {
        text.length--;
    }
    return text;
}

static const tb_inspector_field *prefs_field_named(tb_text name)
{
    for (int32_t category = 0; category < PREFS_CATEGORY_COUNT; category++)
    {
        size_t count = 0;
        const tb_inspector_field *const fields = prefs_fields((prefs_category)category, &count);

        for (size_t index = 0; index < count; index++)
        {
            if (tb_text_equal(name, tb_text_from_cstr(fields[index].name)))
            {
                return &fields[index];
            }
        }
    }
    return NULL;
}

/* A file's text as a field's value; false says why it is not one. */
static bool prefs_text_value(const tb_inspector_field *field, tb_text text,
                             tb_inspector_value *value, const char **reason)
{
    const bool bounded = field->minimum != 0.0 || field->maximum != 0.0;
    char copy[TB_INSPECTOR_TEXT_SIZE] = {0};

    *value = (tb_inspector_value){.type = field->type};
    if (text.length >= sizeof(copy))
    {
        return prefs_refuse(reason, "That value is too long.");
    }
    memcpy(copy, text.bytes, text.length);
    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        value->boolean = tb_str_equal(copy, "true");
        return value->boolean || tb_str_equal(copy, "false")
                   ? true
                   : prefs_refuse(reason, "That is neither true nor false.");
    case TB_INSPECTOR_INT:
        if (!tb_json_number_int64(copy, text.length, &value->integer))
        {
            return prefs_refuse(reason, "That is not a whole number.");
        }
        return !bounded || ((double)value->integer >= field->minimum &&
                            (double)value->integer <= field->maximum)
                   ? true
                   : prefs_refuse(reason, "That number is outside its range.");
    case TB_INSPECTOR_FLOAT:
        if (!tb_json_number_double(copy, text.length, &value->number))
        {
            return prefs_refuse(reason, "That is not a number.");
        }
        return !bounded || (value->number >= field->minimum && value->number <= field->maximum)
                   ? true
                   : prefs_refuse(reason, "That number is outside its range.");
    case TB_INSPECTOR_TEXT:
        memcpy(value->text, copy, sizeof(copy));
        return prefs_check(field, value, reason);
    case TB_INSPECTOR_ENUM:
        for (size_t choice = 0; choice < field->choice_count; choice++)
        {
            if (tb_str_equal(copy, field->choices[choice]))
            {
                value->choice = (int32_t)choice;
                return true;
            }
        }
        return prefs_refuse(reason, "That is not one of its choices.");
    case TB_INSPECTOR_COLOR:
        return tb_color_parse(copy, &value->color) ? true
                                                   : prefs_refuse(reason, "That is not a color.");
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return prefs_refuse(reason, "That field is not kept in a file.");
}

bool prefs_read(prefs *values, tb_text text, size_t *line, const char **reason)
{
    prefs read = {0};
    size_t number = 0;
    size_t begin = 0;

    prefs_defaults(&read);
    for (size_t at = 0; at <= text.length; at++)
    {
        tb_inspector_value value = {0};
        size_t equals = 0;

        if (at < text.length && text.bytes[at] != '\n')
        {
            continue;
        }
        const tb_text one = prefs_trim(tb_text_make(text.bytes + begin, at - begin));
        begin = at + 1;
        number++;
        if (line != NULL)
        {
            *line = number;
        }
        if (one.length == 0 || one.bytes[0] == '#')
        {
            continue;
        }
        while (equals < one.length && one.bytes[equals] != '=')
        {
            equals++;
        }
        if (equals == one.length)
        {
            return prefs_refuse(reason, "A line is `key = value`.");
        }
        const tb_inspector_field *const field =
            prefs_field_named(prefs_trim(tb_text_make(one.bytes, equals)));
        if (field == NULL)
        {
            return prefs_refuse(reason, "No preference has that name.");
        }
        const tb_text written =
            prefs_trim(tb_text_make(one.bytes + equals + 1, one.length - equals - 1));
        if (!prefs_text_value(field, written, &value, reason) || !prefs_set(&read, field, &value))
        {
            return false;
        }
    }
    *values = read;
    return true;
}
