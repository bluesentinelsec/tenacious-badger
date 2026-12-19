/* The preferences a settings application edits: a structure, one table
 * that says what each of its fields is, its defaults, the rules of what a
 * field takes, and its text as a file. The table is the inspector's
 * (tb_inspector_field), so that the window's pages and the file's lines
 * are made from one description and neither is written by hand. */
#ifndef DEMO_PREFS_H
#define DEMO_PREFS_H

#include "badger/gui.h"
#include "badger/math.h"
#include "badger/stream.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The pages of the settings window. */
typedef enum prefs_category
{
    PREFS_GENERAL,
    PREFS_APPEARANCE,
    PREFS_EDITOR,
    PREFS_AUDIO,
    PREFS_CATEGORY_COUNT
} prefs_category;

#define PREFS_NAME_SIZE 32

typedef struct prefs
{
    /* General. */
    char name[PREFS_NAME_SIZE];
    int32_t language; /* an index of the languages */
    bool autosave;
    int32_t autosave_minutes;
    bool check_updates;
    /* Appearance. */
    int32_t look; /* an index of prefs_look_names */
    bool dark;
    tb_vec4 accent;
    /* Editor. */
    int32_t font_size;
    int32_t tab_width;
    bool spaces;
    bool show_whitespace;
    int32_t wrap; /* off, at the window, or at a column */
    int32_t wrap_column;
    /* Audio. */
    float master;
    float music;
    float effects;
    bool mute_unfocused;
} prefs;

/* The names of the GUI's looks, in the order of prefs::look. */
#define PREFS_LOOK_COUNT 3
extern const char *const prefs_look_names[PREFS_LOOK_COUNT];

const char *prefs_category_name(prefs_category category);

/* The fields of a page, each with its offset in a prefs. */
const tb_inspector_field *prefs_fields(prefs_category category, size_t *count);

void prefs_defaults(prefs *values);
bool prefs_equal(const prefs *left, const prefs *right);

/* Whether a field takes a value, beyond its least and most, which the
 * inspector keeps: a name is 1 to 31 characters with no line break. false
 * says why. */
bool prefs_check(const tb_inspector_field *field, const tb_inspector_value *value,
                 const char **reason);

/* Write the preferences as lines of `key = value`, a comment above each
 * page's. */
bool prefs_write(const prefs *values, tb_stream *sink);

/* Read preferences from such text over the defaults: a key that is not
 * named keeps its default. false leaves `values` as it was and says which
 * line was wrong and why: a key no field has, a value that is not of its
 * field's type, or one outside its range. */
bool prefs_read(prefs *values, tb_text text, size_t *line, const char **reason);

#endif
