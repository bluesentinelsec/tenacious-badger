/* The preferences a settings application edits: a structure, and one table
 * that says what each of its members is. The table is the data model's
 * (tb_data_member), so the window's pages, the defaults, the comparison
 * and the file are all made from one description: the inspector shows a
 * row for each member, and tb_data_struct_save_file() and
 * tb_data_struct_load_file() keep the structure in a JSON file. Nothing
 * here reads or writes a file by hand. */
#ifndef DEMO_PREFS_H
#define DEMO_PREFS_H

#include "badger/data.h"
#include "badger/math.h"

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

/* The whole table: every member of a prefs, a page after another. */
const tb_data_member *prefs_members(size_t *count);

/* The members of a page: a part of the whole table. */
const tb_data_member *prefs_fields(prefs_category category, size_t *count);

/* Every member's default, as the table gives it. */
void prefs_defaults(prefs *values);
bool prefs_equal(const prefs *left, const prefs *right);

/* Whether a member takes a value, beyond its kind and its range, which
 * the table says: a name is 1 to 31 characters with no line break. false
 * says why. */
bool prefs_check(const tb_data_member *field, const tb_data_value *value, const char **reason);

/* Save the preferences as a JSON file, put in place in one step. */
tb_data_result prefs_save(const prefs *values, const char *path, tb_data_struct_error *error);

/* Load preferences from such a file over what `values` holds: a member the
 * file does not name keeps its value. A failure leaves `values` as it was
 * and says which member was at fault, where and why: a key no member has,
 * a value that is not of its member's kind, or one outside its range. */
tb_data_result prefs_load(prefs *values, const char *path, tb_data_struct_error *error);

#endif
