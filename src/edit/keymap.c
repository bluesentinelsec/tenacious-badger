/* The keymap of badger/keymap.h: actions each in a block of its own, so that
 * a binding keeps pointing at one that is redefined; bindings in a list,
 * looked through as keys come, a REPL's few hundred at most; and the text
 * form of keystrokes. */
#include "badger/keymap.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

/* The column a help listing's names start at, and its descriptions. */
#define TB_KEYMAP_HELP_NAME_COLUMN 22u
#define TB_KEYMAP_HELP_DESCRIPTION_COLUMN 50u

typedef struct tb_keymap_entry
{
    tb_keymap_action action; /* Its name and description are the entry's copies. */
    char *name;
    char *description;
} tb_keymap_entry;

typedef struct tb_keymap_bound
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX];
    size_t count;
    tb_keymap_entry *entry;
} tb_keymap_bound;

struct tb_keymap
{
    tb_allocator allocator;
    tb_array *entries;  /* tb_keymap_entry *, in the order first defined */
    tb_array *bindings; /* tb_keymap_bound, in the order first bound */
};

/* ---------------------------------------------------------------------------
 * Keystrokes.
 * ------------------------------------------------------------------------- */

/* A keystroke as a keymap compares it: no Shift with a character, a letter
 * with Control in lower case, and no scalar for a named key. */
static tb_keystroke tb_keystroke_normal(const tb_keystroke *key)
{
    tb_keystroke normal = *key;
    if (normal.key == TB_KEYSTROKE_CHARACTER)
    {
        normal.modifiers &= ~(uint32_t)TB_KEYSTROKE_SHIFT;
        if ((normal.modifiers & TB_KEYSTROKE_CONTROL) != 0 && normal.scalar >= 'A' &&
            normal.scalar <= 'Z')
        {
            normal.scalar = normal.scalar - 'A' + 'a';
        }
    }
    else
    {
        normal.scalar = 0;
    }
    return normal;
}

bool tb_keystroke_equal(const tb_keystroke *left, const tb_keystroke *right)
{
    TB_ASSERT(left != NULL && right != NULL);
    const tb_keystroke first = tb_keystroke_normal(left);
    const tb_keystroke second = tb_keystroke_normal(right);
    return first.key == second.key && first.scalar == second.scalar &&
           first.modifiers == second.modifiers;
}

static bool tb_keystroke_sequences_equal(const tb_keystroke *left, const tb_keystroke *right,
                                         size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        if (!tb_keystroke_equal(&left[index], &right[index]))
        {
            return false;
        }
    }
    return true;
}

static const struct
{
    const char *name;
    tb_keystroke_key key;
} tb_keystroke_names[] = {
    {"Enter", TB_KEYSTROKE_ENTER},
    {"Tab", TB_KEYSTROKE_TAB},
    {"Backspace", TB_KEYSTROKE_BACKSPACE},
    {"Escape", TB_KEYSTROKE_ESCAPE},
    {"Up", TB_KEYSTROKE_UP},
    {"Down", TB_KEYSTROKE_DOWN},
    {"Left", TB_KEYSTROKE_LEFT},
    {"Right", TB_KEYSTROKE_RIGHT},
    {"Home", TB_KEYSTROKE_HOME},
    {"End", TB_KEYSTROKE_END},
    {"PageUp", TB_KEYSTROKE_PAGE_UP},
    {"PageDown", TB_KEYSTROKE_PAGE_DOWN},
    {"Insert", TB_KEYSTROKE_INSERT},
    {"Delete", TB_KEYSTROKE_DELETE},
    {"F1", TB_KEYSTROKE_F1},
    {"F2", TB_KEYSTROKE_F2},
    {"F3", TB_KEYSTROKE_F3},
    {"F4", TB_KEYSTROKE_F4},
    {"F5", TB_KEYSTROKE_F5},
    {"F6", TB_KEYSTROKE_F6},
    {"F7", TB_KEYSTROKE_F7},
    {"F8", TB_KEYSTROKE_F8},
    {"F9", TB_KEYSTROKE_F9},
    {"F10", TB_KEYSTROKE_F10},
    {"F11", TB_KEYSTROKE_F11},
    {"F12", TB_KEYSTROKE_F12},
};

static const struct
{
    char letter;
    uint32_t modifier;
} tb_keystroke_modifiers[] = {
    {'C', TB_KEYSTROKE_CONTROL},
    {'M', TB_KEYSTROKE_ALT},
    {'s', TB_KEYSTROKE_SUPER},
    {'S', TB_KEYSTROKE_SHIFT},
};

/* The modifier a letter names, or 0. */
static uint32_t tb_keystroke_modifier_of(char letter)
{
    for (size_t index = 0;
         index < sizeof(tb_keystroke_modifiers) / sizeof(tb_keystroke_modifiers[0]); index++)
    {
        if (tb_keystroke_modifiers[index].letter == letter)
        {
            return tb_keystroke_modifiers[index].modifier;
        }
    }
    return 0;
}

/* Read one keystroke from a token: no spaces, not empty. On failure, the
 * offset in the token it goes wrong at. */
static bool tb_keystroke_parse_one(tb_text token, tb_keystroke *key, size_t *error)
{
    uint32_t modifiers = 0;
    size_t offset = 0;

    /* A modifier is a letter and '-' with something after them. */
    while (token.length - offset >= 3u && token.bytes[offset + 1u] == '-')
    {
        const uint32_t modifier = tb_keystroke_modifier_of(token.bytes[offset]);
        if (modifier == 0 || (modifiers & modifier) != 0)
        {
            *error = offset;
            return false;
        }
        modifiers |= modifier;
        offset += 2u;
    }
    const tb_text rest = tb_text_sub(token, offset, token.length);
    uint32_t scalar = 0;
    size_t next = 0;
    if (tb_utf8_decode(rest.bytes, rest.length, 0, &scalar, &next) && next == rest.length)
    {
        const bool shifted = (modifiers & TB_KEYSTROKE_SHIFT) != 0;
        const bool control_upper =
            (modifiers & TB_KEYSTROKE_CONTROL) != 0 && scalar >= 'A' && scalar <= 'Z';
        if (shifted || control_upper || scalar < 0x20u || scalar == 0x7Fu)
        {
            *error = offset;
            return false;
        }
        *key = TB_KEYSTROKE_CHAR(scalar, modifiers);
        return true;
    }
    if (tb_text_equal(rest, TB_TEXT("Space")))
    {
        if ((modifiers & TB_KEYSTROKE_SHIFT) != 0)
        {
            *error = offset;
            return false;
        }
        *key = TB_KEYSTROKE_CHAR(' ', modifiers);
        return true;
    }
    for (size_t index = 0; index < sizeof(tb_keystroke_names) / sizeof(tb_keystroke_names[0]);
         index++)
    {
        if (tb_text_equal(rest, tb_text_from_cstr(tb_keystroke_names[index].name)))
        {
            *key = TB_KEYSTROKE_KEY(tb_keystroke_names[index].key, modifiers);
            return true;
        }
    }
    *error = offset;
    return false;
}

bool tb_keystroke_parse(tb_text text, tb_keystroke *keys, size_t capacity, size_t *count,
                        size_t *error_offset)
{
    size_t read = 0;
    size_t offset = 0;

    TB_ASSERT(count != NULL && (keys != NULL || capacity == 0));
    *count = 0;
    while (offset < text.length)
    {
        if (text.bytes[offset] == ' ')
        {
            offset++;
            continue;
        }
        size_t end = tb_text_find_char(text, offset, TB_TEXT_END, ' ');
        end = end == TB_TEXT_NOT_FOUND ? text.length : end;
        tb_keystroke key = TB_ZERO;
        size_t error = 0;
        if (read == capacity ||
            !tb_keystroke_parse_one(tb_text_sub(text, offset, end), &key, &error))
        {
            if (error_offset != NULL)
            {
                *error_offset = read == capacity ? offset : offset + error;
            }
            return false;
        }
        keys[read] = key;
        read++;
        offset = end;
    }
    if (read == 0)
    {
        if (error_offset != NULL)
        {
            *error_offset = 0;
        }
        return false;
    }
    *count = read;
    return true;
}

void tb_keystroke_format(const tb_keystroke *keys, size_t count, tb_text_builder *output)
{
    TB_ASSERT(output != NULL && (keys != NULL || count == 0));
    for (size_t index = 0; index < count; index++)
    {
        const tb_keystroke key = tb_keystroke_normal(&keys[index]);
        if (index > 0)
        {
            tb_text_builder_append_byte(output, ' ');
        }
        for (size_t modifier = 0;
             modifier < sizeof(tb_keystroke_modifiers) / sizeof(tb_keystroke_modifiers[0]);
             modifier++)
        {
            if ((key.modifiers & tb_keystroke_modifiers[modifier].modifier) != 0)
            {
                tb_text_builder_append_byte(output, tb_keystroke_modifiers[modifier].letter);
                tb_text_builder_append_byte(output, '-');
            }
        }
        if (key.key == TB_KEYSTROKE_CHARACTER && key.scalar == ' ')
        {
            tb_text_builder_append(output, TB_TEXT("Space"));
            continue;
        }
        if (key.key == TB_KEYSTROKE_CHARACTER)
        {
            if (!tb_text_builder_append_scalar(output, key.scalar))
            {
                tb_text_builder_append(output, TB_TEXT("\xEF\xBF\xBD"));
            }
            continue;
        }
        for (size_t name = 0; name < sizeof(tb_keystroke_names) / sizeof(tb_keystroke_names[0]);
             name++)
        {
            if (tb_keystroke_names[name].key == key.key)
            {
                tb_text_builder_append(output, tb_text_from_cstr(tb_keystroke_names[name].name));
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * The keymap.
 * ------------------------------------------------------------------------- */

void tb_keymap_create(const tb_keymap_options *options, tb_keymap **keymap)
{
    const tb_keymap_options defaults = {0};
    const tb_keymap_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(keymap != NULL);
    tb_keymap *made = TB_ALLOCATOR_NEW(&allocator, tb_keymap);
    made->allocator = allocator;
    made->entries = TB_ARRAY_CREATE(&made->allocator, tb_keymap_entry *);
    made->bindings = TB_ARRAY_CREATE(&made->allocator, tb_keymap_bound);
    *keymap = made;
}

static void tb_keymap_free_entry(tb_keymap *keymap, tb_keymap_entry *entry)
{
    tb_str_free(&keymap->allocator, entry->name);
    tb_str_free(&keymap->allocator, entry->description);
    TB_ALLOCATOR_DELETE(&keymap->allocator, tb_keymap_entry, entry);
}

void tb_keymap_destroy(tb_keymap *keymap)
{
    if (keymap == NULL)
    {
        return;
    }
    for (size_t index = 0; index < tb_array_length(keymap->entries); index++)
    {
        tb_keymap_free_entry(keymap, *TB_ARRAY_AT(keymap->entries, tb_keymap_entry *, index));
    }
    tb_array_destroy(keymap->entries);
    tb_array_destroy(keymap->bindings);
    const tb_allocator allocator = keymap->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_keymap, keymap);
}

static bool tb_keymap_name_is_valid(const char *name)
{
    if (name == NULL || name[0] == '\0')
    {
        return false;
    }
    for (const char *byte = name; *byte != '\0'; byte++)
    {
        const bool valid =
            (*byte >= 'a' && *byte <= 'z') || (*byte >= '0' && *byte <= '9') || *byte == '-';
        if (!valid)
        {
            return false;
        }
    }
    return true;
}

static tb_keymap_entry *tb_keymap_entry_named(const tb_keymap *keymap, const char *name,
                                              size_t *position)
{
    for (size_t index = 0; index < tb_array_length(keymap->entries); index++)
    {
        tb_keymap_entry *entry = *TB_ARRAY_AT(keymap->entries, tb_keymap_entry *, index);
        if (tb_str_equal(entry->name, name))
        {
            if (position != NULL)
            {
                *position = index;
            }
            return entry;
        }
    }
    return NULL;
}

tb_keymap_result tb_keymap_define(tb_keymap *keymap, const tb_keymap_action *action)
{
    TB_ASSERT(keymap != NULL && action != NULL);
    TB_ASSERT_MSG(action->function != NULL, "a keymap's action has a function");
    if (!tb_keymap_name_is_valid(action->name))
    {
        return TB_KEYMAP_INVALID_NAME;
    }
    tb_keymap_entry *entry = tb_keymap_entry_named(keymap, action->name, NULL);
    if (entry == NULL)
    {
        entry = TB_ALLOCATOR_NEW(&keymap->allocator, tb_keymap_entry);
        entry->name = tb_str_dup(&keymap->allocator, action->name);
        TB_ARRAY_PUSH(keymap->entries, tb_keymap_entry *, entry);
    }
    tb_str_free(&keymap->allocator, entry->description);
    entry->description =
        tb_str_dup(&keymap->allocator, action->description != NULL ? action->description : "");
    entry->action.name = entry->name;
    entry->action.description = entry->description;
    entry->action.function = action->function;
    entry->action.user = action->user;
    return TB_KEYMAP_OK;
}

bool tb_keymap_undefine(tb_keymap *keymap, const char *name)
{
    size_t position = 0;
    TB_ASSERT(keymap != NULL && name != NULL);
    tb_keymap_entry *entry = tb_keymap_entry_named(keymap, name, &position);
    if (entry == NULL)
    {
        return false;
    }
    size_t index = 0;
    while (index < tb_array_length(keymap->bindings))
    {
        if (TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index)->entry == entry)
        {
            tb_array_remove(keymap->bindings, index, NULL);
            continue;
        }
        index++;
    }
    tb_array_remove(keymap->entries, position, NULL);
    tb_keymap_free_entry(keymap, entry);
    return true;
}

const tb_keymap_action *tb_keymap_find(const tb_keymap *keymap, const char *name)
{
    TB_ASSERT(keymap != NULL && name != NULL);
    const tb_keymap_entry *entry = tb_keymap_entry_named(keymap, name, NULL);
    return entry != NULL ? &entry->action : NULL;
}

size_t tb_keymap_action_count(const tb_keymap *keymap)
{
    TB_ASSERT(keymap != NULL);
    return tb_array_length(keymap->entries);
}

const tb_keymap_action *tb_keymap_action_at(const tb_keymap *keymap, size_t index)
{
    TB_ASSERT(keymap != NULL && index < tb_array_length(keymap->entries));
    return &(*TB_ARRAY_AT(keymap->entries, tb_keymap_entry *, index))->action;
}

static void tb_keymap_fail(tb_keymap_error *error, tb_keymap_result result)
{
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_keymap_error) TB_ZERO;
        error->result = result;
    }
}

tb_keymap_result tb_keymap_bind(tb_keymap *keymap, const tb_keystroke *keys, size_t count,
                                const char *action, tb_keymap_error *error)
{
    TB_ASSERT(keymap != NULL && keys != NULL && action != NULL);
    if (count == 0 || count > TB_KEYMAP_SEQUENCE_MAX)
    {
        tb_keymap_fail(error, TB_KEYMAP_INVALID_KEYS);
        return TB_KEYMAP_INVALID_KEYS;
    }
    tb_keymap_entry *entry = tb_keymap_entry_named(keymap, action, NULL);
    if (entry == NULL)
    {
        tb_keymap_fail(error, TB_KEYMAP_UNKNOWN_ACTION);
        return TB_KEYMAP_UNKNOWN_ACTION;
    }
    for (size_t index = 0; index < tb_array_length(keymap->bindings); index++)
    {
        tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
        const size_t shorter = bound->count < count ? bound->count : count;
        if (!tb_keystroke_sequences_equal(bound->keys, keys, shorter))
        {
            continue;
        }
        if (bound->count == count)
        {
            bound->entry = entry;
            tb_keymap_fail(error, TB_KEYMAP_OK);
            return TB_KEYMAP_OK;
        }
        tb_keymap_fail(error, TB_KEYMAP_CONFLICT);
        if (error != NULL)
        {
            memcpy(error->conflict, bound->keys, bound->count * sizeof(tb_keystroke));
            error->conflict_count = bound->count;
        }
        return TB_KEYMAP_CONFLICT;
    }
    tb_keymap_bound bound = TB_ZERO;
    for (size_t index = 0; index < count; index++)
    {
        bound.keys[index] = tb_keystroke_normal(&keys[index]);
    }
    bound.count = count;
    bound.entry = entry;
    TB_ARRAY_PUSH(keymap->bindings, tb_keymap_bound, bound);
    tb_keymap_fail(error, TB_KEYMAP_OK);
    return TB_KEYMAP_OK;
}

tb_keymap_result tb_keymap_bind_text(tb_keymap *keymap, const char *keys, const char *action,
                                     tb_keymap_error *error)
{
    tb_keystroke parsed[TB_KEYMAP_SEQUENCE_MAX] = {TB_ZERO};
    size_t count = 0;
    size_t offset = 0;

    TB_ASSERT(keymap != NULL && keys != NULL && action != NULL);
    if (!tb_keystroke_parse(tb_text_from_cstr(keys), parsed, TB_KEYMAP_SEQUENCE_MAX, &count,
                            &offset))
    {
        tb_keymap_fail(error, TB_KEYMAP_INVALID_KEYS);
        if (error != NULL)
        {
            error->offset = offset;
        }
        return TB_KEYMAP_INVALID_KEYS;
    }
    return tb_keymap_bind(keymap, parsed, count, action, error);
}

bool tb_keymap_unbind(tb_keymap *keymap, const tb_keystroke *keys, size_t count)
{
    TB_ASSERT(keymap != NULL && keys != NULL);
    for (size_t index = 0; index < tb_array_length(keymap->bindings); index++)
    {
        const tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
        if (bound->count == count && tb_keystroke_sequences_equal(bound->keys, keys, count))
        {
            tb_array_remove(keymap->bindings, index, NULL);
            return true;
        }
    }
    return false;
}

size_t tb_keymap_binding_count(const tb_keymap *keymap)
{
    TB_ASSERT(keymap != NULL);
    return tb_array_length(keymap->bindings);
}

void tb_keymap_binding_at(const tb_keymap *keymap, size_t index, tb_keymap_binding *binding)
{
    TB_ASSERT(keymap != NULL && binding != NULL && index < tb_array_length(keymap->bindings));
    const tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
    *binding = TB_LITERAL(tb_keymap_binding) TB_ZERO;
    memcpy(binding->keys, bound->keys, bound->count * sizeof(tb_keystroke));
    binding->count = bound->count;
    binding->action = &bound->entry->action;
}

const tb_keymap_action *tb_keymap_lookup(const tb_keymap *keymap, const tb_keystroke *keys,
                                         size_t count)
{
    TB_ASSERT(keymap != NULL && (keys != NULL || count == 0));
    for (size_t index = 0; index < tb_array_length(keymap->bindings); index++)
    {
        const tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
        if (bound->count == count && tb_keystroke_sequences_equal(bound->keys, keys, count))
        {
            return &bound->entry->action;
        }
    }
    return NULL;
}

tb_keymap_outcome tb_keymap_feed(const tb_keymap *keymap, tb_keymap_state *state,
                                 const tb_keystroke *key, tb_keymap_match *match)
{
    TB_ASSERT(keymap != NULL && state != NULL && key != NULL && match != NULL);
    TB_ASSERT_MSG(state->count < TB_KEYMAP_SEQUENCE_MAX,
                  "a keymap's state holds a shorter sequence");
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX] = {TB_ZERO};
    memcpy(keys, state->keys, state->count * sizeof(tb_keystroke));
    keys[state->count] = tb_keystroke_normal(key);
    const size_t count = state->count + 1u;

    *match = TB_LITERAL(tb_keymap_match) TB_ZERO;
    bool longer = false;
    for (size_t index = 0; index < tb_array_length(keymap->bindings); index++)
    {
        const tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
        if (bound->count < count || !tb_keystroke_sequences_equal(bound->keys, keys, count))
        {
            continue;
        }
        if (bound->count == count)
        {
            match->outcome = TB_KEYMAP_BOUND;
            match->action = &bound->entry->action;
            memcpy(match->keys, keys, count * sizeof(tb_keystroke));
            match->count = count;
            *state = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
            return TB_KEYMAP_BOUND;
        }
        longer = true;
    }
    if (longer)
    {
        memcpy(state->keys, keys, count * sizeof(tb_keystroke));
        state->count = count;
        match->outcome = TB_KEYMAP_PENDING;
        return TB_KEYMAP_PENDING;
    }
    match->outcome = TB_KEYMAP_UNBOUND;
    memcpy(match->keys, keys, count * sizeof(tb_keystroke));
    match->count = count;
    *state = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
    return TB_KEYMAP_UNBOUND;
}

void tb_keymap_invoke(const tb_keymap_match *match, void *target)
{
    TB_ASSERT(match != NULL);
    TB_ASSERT_MSG(match->outcome == TB_KEYMAP_BOUND && match->action != NULL,
                  "a match invoked is one that found an action");
    match->action->function(target, match->keys, match->count, match->action->user);
}

/* Pad a line with spaces to a column, or one space past what it holds. */
static void tb_keymap_pad(tb_text_builder *output, size_t line_start, size_t column)
{
    const tb_text text = tb_text_builder_text(output);
    const size_t cells = tb_cells_of_text(text.bytes + line_start, text.length - line_start);
    size_t pad = cells < column ? column - cells : 1u;
    while (pad > 0)
    {
        tb_text_builder_append_byte(output, ' ');
        pad--;
    }
}

void tb_keymap_write_help(const tb_keymap *keymap, tb_text_builder *output)
{
    TB_ASSERT(keymap != NULL && output != NULL);
    for (size_t action = 0; action < tb_array_length(keymap->entries); action++)
    {
        const tb_keymap_entry *entry = *TB_ARRAY_AT(keymap->entries, tb_keymap_entry *, action);
        const size_t line_start = tb_text_builder_text(output).length;
        size_t written = 0;
        for (size_t index = 0; index < tb_array_length(keymap->bindings); index++)
        {
            const tb_keymap_bound *bound = TB_ARRAY_AT(keymap->bindings, tb_keymap_bound, index);
            if (bound->entry != entry)
            {
                continue;
            }
            if (written > 0)
            {
                tb_text_builder_append(output, TB_TEXT(", "));
            }
            tb_keystroke_format(bound->keys, bound->count, output);
            written++;
        }
        if (written == 0)
        {
            continue;
        }
        tb_keymap_pad(output, line_start, TB_KEYMAP_HELP_NAME_COLUMN);
        tb_text_builder_append(output, tb_text_from_cstr(entry->name));
        if (entry->description[0] != '\0')
        {
            tb_keymap_pad(output, line_start, TB_KEYMAP_HELP_DESCRIPTION_COLUMN);
            tb_text_builder_append(output, tb_text_from_cstr(entry->description));
        }
        tb_text_builder_append_byte(output, '\n');
    }
}

const char *tb_keymap_result_name(tb_keymap_result result)
{
    switch (result)
    {
    case TB_KEYMAP_OK:
        return "ok";
    case TB_KEYMAP_INVALID_NAME:
        return "invalid name";
    case TB_KEYMAP_UNKNOWN_ACTION:
        return "unknown action";
    case TB_KEYMAP_INVALID_KEYS:
        return "invalid keys";
    case TB_KEYMAP_CONFLICT:
        return "conflict";
    }
    return "unknown result";
}
