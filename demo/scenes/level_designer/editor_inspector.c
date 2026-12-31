/* The editor's inspector: the chosen actor's fields, through the GUI's
 * inspector. No widget is made here for a field: each kind of actor is a
 * table of fields, and the inspector makes the rows, folds the groups, and
 * records each edit in the level's history. */
#include "level_editor_internal.h"

#include <string.h>

/* Units the labels' column is wide. */
#define INSPECT_LABELS 72.0f

/* Which value of an actor a field is. */
typedef enum inspect_field
{
    INSPECT_NAME,
    INSPECT_HIDDEN,
    INSPECT_POSITION, /* across, above the ground, and along */
    INSPECT_ROTATION, /* degrees about the upright */
    INSPECT_SCALE,
    INSPECT_COLOR,
    INSPECT_SPEED,
    INSPECT_SIGHT,
    INSPECT_MOOD,
    INSPECT_VALUE,
    INSPECT_REACH,
    INSPECT_STACK
} inspect_field;

#define INSPECT_ID(field) ((void *)(uintptr_t)(field))
#define INSPECT_HALF ((double)LEVEL_SIZE * 0.5)

/* The fields every actor has. */
#define INSPECT_COMMON                                                                             \
    {.name = "Name",                                                                               \
     .kind = TB_DATA_KIND_STRING,                                                                  \
     .group = "Actor",                                                                             \
     .user = INSPECT_ID(INSPECT_NAME)},                                                            \
        {.name = "Hidden",                                                                         \
         .kind = TB_DATA_KIND_BOOL,                                                                \
         .group = "Actor",                                                                         \
         .doc = "Neither it nor what is in it is seen, or played.",                                \
         .user = INSPECT_ID(INSPECT_HIDDEN)},                                                      \
        {.name = "Position",                                                                       \
         .kind = TB_DATA_KIND_VEC3,                                                                \
         .group = "Transform",                                                                     \
         .minimum = -INSPECT_HALF,                                                                 \
         .maximum = INSPECT_HALF,                                                                  \
         .step = 0.5,                                                                              \
         .doc = "Meters across the terrain, above the ground, and along the terrain.",             \
         .user = INSPECT_ID(INSPECT_POSITION)},                                                    \
        {.name = "Rotation",                                                                       \
         .kind = TB_DATA_KIND_FLOAT,                                                               \
         .group = "Transform",                                                                     \
         .minimum = -360.0,                                                                        \
         .maximum = 360.0,                                                                         \
         .step = 5.0,                                                                              \
         .doc = "Degrees about the upright.",                                                      \
         .user = INSPECT_ID(INSPECT_ROTATION)},                                                    \
        {.name = "Scale",                                                                          \
         .kind = TB_DATA_KIND_FLOAT,                                                               \
         .group = "Transform",                                                                     \
         .minimum = 0.25,                                                                          \
         .maximum = 4.0,                                                                           \
         .step = 0.25,                                                                             \
         .user = INSPECT_ID(INSPECT_SCALE)},                                                       \
    {                                                                                              \
        .name = "Color", .kind = TB_DATA_KIND_COLOR, .group = "Appearance",                        \
        .doc = "Its material's color. Drag a material from the assets onto it.",                   \
        .user = INSPECT_ID(INSPECT_COLOR)                                                          \
    }

static const char *const inspect_moods[LEVEL_MOOD_COUNT] = {"Chases", "Guards", "Sleeps"};

static const tb_data_member inspect_player[] = {
    INSPECT_COMMON,
    {.name = "Speed",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Player",
     .minimum = 1.0,
     .maximum = 20.0,
     .step = 0.5,
     .doc = "Meters a second it moves while the level is played.",
     .user = INSPECT_ID(INSPECT_SPEED)}};
static const tb_data_member inspect_enemy[] = {
    INSPECT_COMMON,
    {.name = "Speed",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Enemy",
     .minimum = 0.0,
     .maximum = 20.0,
     .step = 0.2,
     .doc = "Meters a second it gives chase at.",
     .user = INSPECT_ID(INSPECT_SPEED)},
    {.name = "Sight",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Enemy",
     .minimum = 0.0,
     .maximum = 40.0,
     .step = 1.0,
     .doc = "How near the player it gives chase, in meters.",
     .user = INSPECT_ID(INSPECT_SIGHT)},
    {.name = "Mood",
     .kind = TB_DATA_KIND_ENUM,
     .group = "Enemy",
     .choices = inspect_moods,
     .choice_count = LEVEL_MOOD_COUNT,
     .doc = "What it does about the player.",
     .user = INSPECT_ID(INSPECT_MOOD)}};
static const tb_data_member inspect_pickup[] = {INSPECT_COMMON,
                                                {.name = "Value",
                                                 .kind = TB_DATA_KIND_INT,
                                                 .group = "Pickup",
                                                 .minimum = 0.0,
                                                 .maximum = 1000.0,
                                                 .step = 5.0,
                                                 .doc = "What collecting it is worth.",
                                                 .user = INSPECT_ID(INSPECT_VALUE)}};
static const tb_data_member inspect_finish[] = {
    INSPECT_COMMON,
    {.name = "Reach",
     .kind = TB_DATA_KIND_FLOAT,
     .group = "Finish",
     .minimum = 0.5,
     .maximum = 8.0,
     .step = 0.1,
     .doc = "How near the player ends the level, in meters.",
     .user = INSPECT_ID(INSPECT_REACH)}};
static const tb_data_member inspect_crate[] = {INSPECT_COMMON,
                                               {.name = "Stack",
                                                .kind = TB_DATA_KIND_INT,
                                                .group = "Crate",
                                                .minimum = 1.0,
                                                .maximum = 5.0,
                                                .doc = "How many stand on one another.",
                                                .user = INSPECT_ID(INSPECT_STACK)}};
static const tb_data_member inspect_group[] = {INSPECT_COMMON};

/* The actor a subject is of; NULL when it is no longer in the level. */
static level_actor *inspect_actor(void *object)
{
    const editor_subject *const subject = (const editor_subject *)object;

    return level_find_actor(&subject->editor->world, subject->id);
}

static bool inspect_get(void *object, const tb_data_member *field, tb_data_value *value)
{
    const level_actor *const actor = inspect_actor(object);

    if (actor == NULL)
    {
        return false;
    }
    switch ((inspect_field)(uintptr_t)field->user)
    {
    case INSPECT_NAME:
        (void)tb_fmt_buffer(value->text, sizeof(value->text), "%s", actor->name);
        break;
    case INSPECT_HIDDEN:
        value->boolean = actor->hidden;
        break;
    case INSPECT_POSITION:
        value->vector[0] = actor->x;
        value->vector[1] = actor->lift;
        value->vector[2] = actor->z;
        break;
    case INSPECT_ROTATION:
        value->number = (double)tb_degrees(actor->yaw);
        break;
    case INSPECT_SCALE:
        value->number = (double)actor->size;
        break;
    case INSPECT_COLOR:
        value->vector[0] = actor->color.x;
        value->vector[1] = actor->color.y;
        value->vector[2] = actor->color.z;
        value->vector[3] = actor->color.w;
        break;
    case INSPECT_SPEED:
        value->number = (double)actor->speed;
        break;
    case INSPECT_SIGHT:
        value->number = (double)actor->sight;
        break;
    case INSPECT_MOOD:
        value->choice = actor->mood;
        break;
    case INSPECT_VALUE:
        value->integer = actor->value;
        break;
    case INSPECT_REACH:
        value->number = (double)actor->reach;
        break;
    case INSPECT_STACK:
        value->integer = actor->stack;
        break;
    }
    return true;
}

/* A number kept within a field's range. */
static float inspect_within(const tb_data_member *field, double value)
{
    if (field->minimum == 0.0 && field->maximum == 0.0)
    {
        return (float)value;
    }
    if (value < field->minimum)
    {
        return (float)field->minimum;
    }
    return (float)(value > field->maximum ? field->maximum : value);
}

/* Put an actor where the inspector says. One with keys is given a key at
 * the time shown, so that the place is kept when the time moves. */
static void inspect_place(level_world *world, level_actor *actor, const float *position)
{
    size_t first = 0;

    level_move_actor(world, actor, position[0], position[2]);
    actor->lift = position[1] < 0.0f ? 0.0f : position[1];
    if (level_keys_of(world, actor->id, &first) > 0)
    {
        const level_key *const had = level_key_at(world, actor->id, world->time);
        const level_key key = {.id = had != NULL ? had->id : 0,
                               .actor = actor->id,
                               .time = world->time,
                               .x = actor->x,
                               .z = actor->z};
        (void)level_put_key(world, &key);
    }
}

static bool inspect_set(void *object, const tb_data_member *field, const tb_data_value *value)
{
    const editor_subject *const subject = (const editor_subject *)object;
    level_world *const world = &subject->editor->world;
    level_actor *const actor = inspect_actor(object);

    /* Nothing is edited while the level is played. */
    if (actor == NULL || world->playing)
    {
        return false;
    }
    switch ((inspect_field)(uintptr_t)field->user)
    {
    case INSPECT_NAME:
        if (value->text[0] == '\0')
        {
            return false;
        }
        level_rename_actor(world, actor, value->text, tb_str_length(value->text));
        break;
    case INSPECT_HIDDEN:
        actor->hidden = value->boolean;
        world->actors_version++;
        break;
    case INSPECT_POSITION:
        inspect_place(world, actor, value->vector);
        break;
    case INSPECT_ROTATION:
        actor->yaw = tb_radians(inspect_within(field, value->number));
        break;
    case INSPECT_SCALE:
        actor->size = inspect_within(field, value->number);
        break;
    case INSPECT_COLOR:
        actor->color = TB_LITERAL(tb_vec4){value->vector[0], value->vector[1], value->vector[2],
                                           value->vector[3]};
        break;
    case INSPECT_SPEED:
        actor->speed = inspect_within(field, value->number);
        break;
    case INSPECT_SIGHT:
        actor->sight = inspect_within(field, value->number);
        break;
    case INSPECT_MOOD:
        if (value->choice < 0 || value->choice >= LEVEL_MOOD_COUNT)
        {
            return false;
        }
        actor->mood = value->choice;
        break;
    case INSPECT_VALUE:
        actor->value = (int32_t)inspect_within(field, (double)value->integer);
        break;
    case INSPECT_REACH:
        actor->reach = inspect_within(field, value->number);
        break;
    case INSPECT_STACK:
        actor->stack = (int32_t)inspect_within(field, (double)value->integer);
        break;
    }
    return true;
}

/* The subject of an actor: one for each actor ever shown, kept for the
 * editor's life, because the history's edits point at it. */
static editor_subject *inspect_subject(level_editor *editor, uint32_t id)
{
    for (size_t index = 0; index < editor->subject_count; index++)
    {
        if (editor->subjects[index]->id == id)
        {
            return editor->subjects[index];
        }
    }
    if (editor->subject_count == editor->subject_capacity)
    {
        editor->subject_capacity =
            editor->subject_capacity == 0 ? 16u : editor->subject_capacity * 2;
        editor->subjects = (editor_subject **)tb_realloc_array(
            editor->subjects, editor->subject_capacity, sizeof(*editor->subjects));
    }
    editor_subject *const subject = (editor_subject *)tb_calloc(1, sizeof(*subject));
    subject->editor = editor;
    subject->id = id;
    editor->subjects[editor->subject_count] = subject;
    editor->subject_count++;
    return subject;
}

/* Show an actor by its kind's fields, or nothing. */
static void inspect_show(level_editor *editor, const level_actor *actor)
{
    const tb_data_member *fields = inspect_group;
    size_t count = EDITOR_COUNT_OF(inspect_group);

    if (actor == NULL)
    {
        (void)tb_inspector_show(editor->widgets.inspector, NULL);
        return;
    }
    switch (actor->kind)
    {
    case LEVEL_PLAYER:
        fields = inspect_player;
        count = EDITOR_COUNT_OF(inspect_player);
        break;
    case LEVEL_ENEMY:
        fields = inspect_enemy;
        count = EDITOR_COUNT_OF(inspect_enemy);
        break;
    case LEVEL_PICKUP:
        fields = inspect_pickup;
        count = EDITOR_COUNT_OF(inspect_pickup);
        break;
    case LEVEL_FINISH:
        fields = inspect_finish;
        count = EDITOR_COUNT_OF(inspect_finish);
        break;
    case LEVEL_CRATE:
        fields = inspect_crate;
        count = EDITOR_COUNT_OF(inspect_crate);
        break;
    case LEVEL_GROUP:
    case LEVEL_KIND_COUNT:
        break;
    }
    (void)tb_inspector_show(editor->widgets.inspector,
                            TB_TEMPORARY(tb_inspector_source, .fields = fields, .count = count,
                                         .get = inspect_get, .set = inspect_set,
                                         .object = inspect_subject(editor, actor->id)));
}

void editor_inspector_tick(level_editor *editor)
{
    const uint32_t primary = level_editor_primary(editor);
    const level_actor *const actor = level_find_actor(&editor->world, primary);
    char title[EDITOR_TEXT] = {0};

    if (primary != editor->inspected)
    {
        editor->inspected = primary;
        inspect_show(editor, actor);
    }
    if (actor == NULL)
    {
        (void)tb_fmt_buffer(title, sizeof(title), "Nothing selected");
    }
    else if (editor->selected_count > 1)
    {
        (void)tb_fmt_buffer(title, sizeof(title), "%s, and %u more", level_kind_name(actor->kind),
                            (unsigned)editor->selected_count - 1u);
    }
    else
    {
        (void)tb_fmt_buffer(title, sizeof(title), "%s", level_kind_name(actor->kind));
    }
    if (!tb_text_equal(tb_widget_text(editor->widgets.inspector_title), tb_text_from_cstr(title)))
    {
        (void)tb_widget_set_text(editor->widgets.inspector_title, title);
    }
    /* What the level changed, play or an undo, is read again. */
    tb_inspector_refresh(editor->widgets.inspector);
}

void editor_inspector_free(level_editor *editor)
{
    for (size_t index = 0; index < editor->subject_count; index++)
    {
        tb_free(editor->subjects[index]);
    }
    tb_free(editor->subjects);
}

tb_widget editor_build_inspector(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget title = tb_label(page, TB_TEMPORARY(tb_label_desc, .text = "Nothing selected"));
    const tb_widget scroll =
        tb_scrollframe(page, TB_TEMPORARY(tb_scrollframe_desc, .no_xscroll = true));
    const tb_widget inspector =
        tb_inspector(scroll, TB_TEMPORARY(tb_inspector_desc, .history = editor->edit.history,
                                          .label_width = INSPECT_LABELS));

    editor->widgets.inspector = inspector;
    editor->widgets.inspector_title = title;
    tb_widget_set_style(title, "Title.Label");
    (void)tb_grid(title,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W,
                               .padx = {EDITOR_PAD, EDITOR_PAD}, .pady = {EDITOR_PAD, EDITOR_GAP}));
    (void)tb_grid(scroll, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid(inspector,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW,
                               .padx = {EDITOR_PAD, EDITOR_PAD}, .pady = {0.0f, EDITOR_PAD}));
    (void)tb_grid_column_configure(scroll, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(page, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return page;
}
