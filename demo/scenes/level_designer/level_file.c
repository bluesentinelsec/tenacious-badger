#include "level_file.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <string.h>

/* The most bytes a level's file is read at. */
#define LEVEL_FILE_BYTES ((size_t)64 * 1024 * 1024)

static const char *const level_kind_keys[LEVEL_KIND_COUNT] = {"player", "enemy", "pickup",
                                                              "finish", "crate", "group"};
static const char *const level_mood_keys[LEVEL_MOOD_COUNT] = {"chases", "guards", "sleeps"};

static void level_fail(level_file_error *error, const char *reason, const char *detail)
{
    if (error != NULL)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s%s%s", reason,
                            detail != NULL ? ": " : "", detail != NULL ? detail : "");
    }
}

/* ---------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

static void level_write_key(tb_json_writer *writer, const char *key)
{
    (void)tb_json_write_key(writer, key, tb_str_length(key));
}

static void level_write_number(tb_json_writer *writer, const char *key, double value)
{
    level_write_key(writer, key);
    (void)tb_json_write_double(writer, value);
}

static void level_write_integer(tb_json_writer *writer, const char *key, int64_t value)
{
    level_write_key(writer, key);
    (void)tb_json_write_int64(writer, value);
}

static void level_write_text(tb_json_writer *writer, const char *key, const char *text)
{
    level_write_key(writer, key);
    (void)tb_json_write_string(writer, text, tb_str_length(text));
}

static void level_write_actor(tb_json_writer *writer, const level_actor *actor)
{
    (void)tb_json_write_begin_object(writer);
    level_write_integer(writer, "id", actor->id);
    level_write_integer(writer, "parent", actor->parent);
    level_write_text(writer, "kind", level_kind_keys[actor->kind]);
    level_write_text(writer, "name", actor->name);
    level_write_number(writer, "x", (double)actor->x);
    level_write_number(writer, "z", (double)actor->z);
    level_write_number(writer, "lift", (double)actor->lift);
    level_write_number(writer, "yaw", (double)actor->yaw);
    level_write_number(writer, "size", (double)actor->size);
    level_write_key(writer, "hidden");
    (void)tb_json_write_bool(writer, actor->hidden);
    level_write_key(writer, "color");
    (void)tb_json_write_begin_array(writer);
    (void)tb_json_write_double(writer, (double)actor->color.x);
    (void)tb_json_write_double(writer, (double)actor->color.y);
    (void)tb_json_write_double(writer, (double)actor->color.z);
    (void)tb_json_write_double(writer, (double)actor->color.w);
    (void)tb_json_write_end_array(writer);
    /* Each kind writes what it uses. */
    if (actor->kind == LEVEL_PLAYER || actor->kind == LEVEL_ENEMY)
    {
        level_write_number(writer, "speed", (double)actor->speed);
    }
    if (actor->kind == LEVEL_ENEMY)
    {
        level_write_number(writer, "sight", (double)actor->sight);
        level_write_text(writer, "mood",
                         level_mood_keys[(size_t)actor->mood < LEVEL_MOOD_COUNT ? actor->mood : 0]);
    }
    if (actor->kind == LEVEL_PICKUP)
    {
        level_write_integer(writer, "value", actor->value);
    }
    if (actor->kind == LEVEL_FINISH)
    {
        level_write_number(writer, "reach", (double)actor->reach);
    }
    if (actor->kind == LEVEL_CRATE)
    {
        level_write_integer(writer, "stack", actor->stack);
    }
    (void)tb_json_write_end_object(writer);
}

bool level_save(const level_world *world, tb_stream *sink)
{
    tb_json_writer *const writer = tb_json_writer_create(sink, TB_JSON_INDENTED, NULL);

    TB_ASSERT(world != NULL && sink != NULL);
    (void)tb_json_write_begin_object(writer);
    level_write_integer(writer, "badger_level", LEVEL_FILE_VERSION);
    level_write_number(writer, "length", (double)world->length);
    level_write_key(writer, "terrain");
    (void)tb_json_write_begin_object(writer);
    level_write_integer(writer, "grid", LEVEL_GRID);
    level_write_key(writer, "heights");
    (void)tb_json_write_begin_array(writer);
    for (size_t index = 0; index < LEVEL_VERTEX_COUNT; index++)
    {
        (void)tb_json_write_double(writer, (double)world->heights[index]);
    }
    (void)tb_json_write_end_array(writer);
    (void)tb_json_write_end_object(writer);
    level_write_key(writer, "actors");
    (void)tb_json_write_begin_array(writer);
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_write_actor(writer, &world->actors[index]);
    }
    (void)tb_json_write_end_array(writer);
    level_write_key(writer, "keys");
    (void)tb_json_write_begin_array(writer);
    for (size_t index = 0; index < world->key_count; index++)
    {
        const level_key *const key = &world->keys[index];
        (void)tb_json_write_begin_object(writer);
        level_write_integer(writer, "actor", key->actor);
        level_write_number(writer, "time", (double)key->time);
        level_write_number(writer, "x", (double)key->x);
        level_write_number(writer, "z", (double)key->z);
        (void)tb_json_write_end_object(writer);
    }
    (void)tb_json_write_end_array(writer);
    (void)tb_json_write_end_object(writer);
    const bool written = tb_json_writer_finish(writer) == TB_JSON_OK;
    tb_json_writer_destroy(writer);
    return written;
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* Whether a value is there, and of a type. */
static bool level_is(const tb_json_value *value, tb_json_type type)
{
    return value != NULL && tb_json_type_of(value) == type;
}

/* A member of an object; NULL when it has none, or is no object. */
static const tb_json_value *level_member(const tb_json_value *object, const char *key)
{
    return level_is(object, TB_JSON_OBJECT) ? tb_json_find(object, key, tb_str_length(key)) : NULL;
}

/* A number of an object, or what it is without one. */
static float level_read_number(const tb_json_value *object, const char *key, float otherwise)
{
    const tb_json_value *const member = level_member(object, key);
    double value = 0.0;

    return member != NULL && tb_json_as_double(member, &value) ? (float)value : otherwise;
}

static int32_t level_read_integer(const tb_json_value *object, const char *key, int32_t otherwise)
{
    const tb_json_value *const member = level_member(object, key);
    int64_t value = 0;

    if (member == NULL || !tb_json_as_int64(member, &value) || value < INT32_MIN ||
        value > INT32_MAX)
    {
        return otherwise;
    }
    return (int32_t)value;
}

/* A text member; NULL when it has none. */
static const char *level_read_text(const tb_json_value *object, const char *key, size_t *length)
{
    const tb_json_value *const member = level_member(object, key);

    *length = 0;
    return level_is(member, TB_JSON_STRING) ? tb_json_as_text(member, length) : NULL;
}

/* Which of some names a text member is; `count` when it is none of them. */
static size_t level_read_choice(const tb_json_value *object, const char *key,
                                const char *const *names, size_t count)
{
    size_t length = 0;
    const char *const text = level_read_text(object, key, &length);

    for (size_t index = 0; text != NULL && index < count; index++)
    {
        if (tb_str_length(names[index]) == length && memcmp(names[index], text, length) == 0)
        {
            return index;
        }
    }
    return count;
}

/* Read an actor into a world. NULL when it was read; why not otherwise. */
static const char *level_read_actor(level_world *world, const tb_json_value *object)
{
    const size_t kind = level_read_choice(object, "kind", level_kind_keys, LEVEL_KIND_COUNT);
    const size_t mood = level_read_choice(object, "mood", level_mood_keys, LEVEL_MOOD_COUNT);
    const tb_json_value *const color = level_member(object, "color");
    const tb_json_value *const hidden = level_member(object, "hidden");
    const int32_t id = level_read_integer(object, "id", 0);
    const int32_t parent = level_read_integer(object, "parent", 0);
    size_t name_length = 0;
    const char *const name = level_read_text(object, "name", &name_length);

    if (!level_is(object, TB_JSON_OBJECT))
    {
        return "an actor is not an object";
    }
    if (kind == LEVEL_KIND_COUNT)
    {
        return "an actor is of no kind the editor knows";
    }
    if (id <= 0 || parent < 0)
    {
        return "an actor has no id";
    }
    if (world->actor_count == LEVEL_MOST_ACTORS)
    {
        return "the level has more actors than a level holds";
    }
    /* What its kind begins with, then what the file says. */
    level_actor actor = level_actor_of((level_kind)kind);
    actor.id = (uint32_t)id;
    actor.parent = (uint32_t)parent;
    if (name != NULL)
    {
        const size_t kept =
            name_length < LEVEL_NAME_CAPACITY - 1u ? name_length : LEVEL_NAME_CAPACITY - 1u;
        memcpy(actor.name, name, kept);
        actor.name[kept] = '\0';
    }
    actor.x = level_read_number(object, "x", 0.0f);
    actor.z = level_read_number(object, "z", 0.0f);
    level_move_actor(world, &actor, actor.x, actor.z);
    actor.lift = level_read_number(object, "lift", 0.0f);
    actor.yaw = level_read_number(object, "yaw", 0.0f);
    actor.size = level_read_number(object, "size", 1.0f);
    if (hidden != NULL)
    {
        (void)tb_json_as_bool(hidden, &actor.hidden);
    }
    if (level_is(color, TB_JSON_ARRAY) && tb_json_count(color) == 4)
    {
        double parts[4] = {0};
        for (size_t index = 0; index < 4; index++)
        {
            (void)tb_json_as_double(tb_json_at(color, index), &parts[index]);
        }
        actor.color =
            TB_LITERAL(tb_vec4){(float)parts[0], (float)parts[1], (float)parts[2], (float)parts[3]};
    }
    actor.speed = level_read_number(object, "speed", actor.speed);
    actor.sight = level_read_number(object, "sight", actor.sight);
    actor.mood = mood < LEVEL_MOOD_COUNT ? (int32_t)mood : actor.mood;
    actor.value = level_read_integer(object, "value", actor.value);
    actor.reach = level_read_number(object, "reach", actor.reach);
    actor.stack = level_read_integer(object, "stack", actor.stack);
    if (level_insert_actor(world, world->actor_count, &actor) == NULL)
    {
        return "two actors have one id";
    }
    return NULL;
}

/* Read a document into a world that is empty. NULL when it was read. */
static const char *level_read(level_world *world, const tb_json_value *root)
{
    const tb_json_value *const terrain = level_member(root, "terrain");
    const tb_json_value *const heights = level_member(terrain, "heights");
    const tb_json_value *const actors = level_member(root, "actors");
    const tb_json_value *const keys = level_member(root, "keys");

    if (!level_is(root, TB_JSON_OBJECT) ||
        level_read_integer(root, "badger_level", 0) != LEVEL_FILE_VERSION)
    {
        return "it is not a level of this version";
    }
    if (!level_is(heights, TB_JSON_ARRAY) || tb_json_count(heights) != LEVEL_VERTEX_COUNT ||
        level_read_integer(terrain, "grid", 0) != (int32_t)LEVEL_GRID)
    {
        return "its terrain is not this editor's grid";
    }
    for (size_t index = 0; index < LEVEL_VERTEX_COUNT; index++)
    {
        double height = 0.0;
        if (!tb_json_as_double(tb_json_at(heights, index), &height))
        {
            return "a height is not a number";
        }
        const float kept = (float)height;
        world->heights[index] =
            kept < LEVEL_LOWEST ? LEVEL_LOWEST : (kept > LEVEL_HIGHEST ? LEVEL_HIGHEST : kept);
    }
    world->terrain_version++;
    if (!level_is(actors, TB_JSON_ARRAY))
    {
        return "it has no actors";
    }
    for (size_t index = 0; index < tb_json_count(actors); index++)
    {
        const char *const reason = level_read_actor(world, tb_json_at(actors, index));
        if (reason != NULL)
        {
            return reason;
        }
    }
    /* An actor in one that is not there, or in itself, is at the top. */
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        if (actor->parent != 0 && (level_index_of(world, actor->parent) == SIZE_MAX ||
                                   level_is_inside(world, actor->parent, actor->id)))
        {
            actor->parent = 0;
        }
    }
    world->length = level_read_number(root, "length", world->length);
    world->length = world->length < 0.0f ? 0.0f : world->length;
    world->length = world->length > LEVEL_LONGEST ? LEVEL_LONGEST : world->length;
    for (size_t index = 0; level_is(keys, TB_JSON_ARRAY) && index < tb_json_count(keys); index++)
    {
        const tb_json_value *const object = tb_json_at(keys, index);
        const level_key key = {.actor = (uint32_t)level_read_integer(object, "actor", 0),
                               .time = level_read_number(object, "time", 0.0f),
                               .x = level_read_number(object, "x", 0.0f),
                               .z = level_read_number(object, "z", 0.0f)};
        if (level_put_key(world, &key) == 0)
        {
            return "a key is of an actor that is not there";
        }
    }
    return NULL;
}

bool level_load(level_world *world, const char *text, size_t length, level_file_error *error)
{
    const char *reason = NULL;
    tb_arena *const arena = tb_arena_create(0);
    const tb_json_value *root = NULL;
    tb_json_error json_error = TB_ZERO;
    level_world read = TB_ZERO;
    char where[64] = {0};
    bool loaded = false;

    TB_ASSERT(world != NULL);
    TB_ASSERT(text != NULL || length == 0);
    level_fail(error, "", NULL);
    if (tb_json_parse(text, length, NULL, arena, &root, &json_error) != TB_JSON_OK)
    {
        (void)tb_fmt_buffer(where, sizeof(where), "line %u, column %u", (unsigned)json_error.line,
                            (unsigned)json_error.column);
        level_fail(error, json_error.reason != NULL ? json_error.reason : "it is not JSON", where);
        goto cleanup;
    }
    level_world_init_empty(&read);
    reason = level_read(&read, root);
    if (reason != NULL)
    {
        level_fail(error, "The level could not be read", reason);
        level_world_free(&read);
        goto cleanup;
    }
    /* The world read takes the place of the one there was, whose versions
     * it goes on from: what shows the world sees that it changed. */
    read.terrain_version += world->terrain_version;
    read.actors_version += world->actors_version + 1u;
    read.keys_version += world->keys_version + 1u;
    level_world_free(world);
    *world = read;
    loaded = true;
cleanup:
    tb_arena_destroy(arena);
    return loaded;
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

static tb_path_view level_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

bool level_save_file(const level_world *world, const char *path, level_file_error *error)
{
    const tb_path_style style = tb_fs_native_style();
    tb_path_result parented = TB_PATH_OK;
    tb_stream sink = {0};
    size_t length = 0;
    bool saved = false;

    TB_ASSERT(world != NULL && path != NULL);
    level_fail(error, "", NULL);
    char *const directory = tb_path_parent_new(NULL, style, level_view(path), &parented);
    if (directory != NULL && directory[0] != '\0')
    {
        (void)tb_fs_make_directories(level_view(directory));
    }
    tb_str_free(NULL, directory);
    tb_stream_open_buffer(NULL, &sink);
    if (level_save(world, &sink))
    {
        const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
        saved = bytes != NULL && tb_fs_replace_file(level_view(path), bytes, length) == TB_FS_OK;
    }
    (void)tb_stream_close(&sink);
    if (!saved)
    {
        level_fail(error, "The level could not be written", path);
    }
    return saved;
}

bool level_load_file(level_world *world, const char *path, level_file_error *error)
{
    tb_fs_buffer buffer = {0};

    TB_ASSERT(world != NULL && path != NULL);
    level_fail(error, "", NULL);
    if (tb_fs_read_file(level_view(path), NULL, LEVEL_FILE_BYTES, &buffer) != TB_FS_OK)
    {
        level_fail(error, "The level could not be opened", path);
        return false;
    }
    const bool loaded = level_load(world, (const char *)buffer.data, buffer.length, error);
    tb_fs_buffer_free(&buffer);
    return loaded;
}

bool level_file_path(const char *application, const char *name, char *path, size_t capacity)
{
    const tb_path_style style = tb_fs_native_style();
    tb_path_result joined = TB_PATH_OK;
    char file[96] = {0};
    size_t required = 0;
    bool found = false;

    TB_ASSERT(application != NULL && name != NULL);
    TB_ASSERT(path != NULL && capacity > 0);
    path[0] = '\0';
    tb_fs_result result = tb_fs_get_location(TB_FS_USER_DATA, NULL, 0, &required);
    if (result != TB_FS_OK && result != TB_FS_BUFFER_TOO_SMALL)
    {
        return false;
    }
    char *const base = (char *)tb_malloc(required + 1u);
    result = tb_fs_get_location(TB_FS_USER_DATA, base, required, &required);
    (void)tb_fmt_buffer(file, sizeof(file), "%s.json", name);
    char *const program = result == TB_FS_OK ? tb_path_join_new(NULL, style, level_view(base),
                                                                level_view(application), &joined)
                                             : NULL;
    char *const levels = program != NULL ? tb_path_join_new(NULL, style, level_view(program),
                                                            level_view("levels"), &joined)
                                         : NULL;
    char *const whole = levels != NULL ? tb_path_join_new(NULL, style, level_view(levels),
                                                          level_view(file), &joined)
                                       : NULL;
    if (whole != NULL && tb_str_length(whole) < capacity)
    {
        memcpy(path, whole, tb_str_length(whole) + 1u);
        found = true;
    }
    tb_str_free(NULL, whole);
    tb_str_free(NULL, levels);
    tb_str_free(NULL, program);
    tb_free(base);
    return found;
}
