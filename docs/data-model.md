# The data model

A game or an application made with the engine is data: a **project** of
**scenes**, each scene of **actors**, each actor carrying **components**.
Splash screens, title screens, levels, overlays and credits are all scenes;
a scene can be placed inside another, as a prefab is, and can extend a base
scene. Actors nest: a ship carries its guns, a gun its muzzle flash. The
engine makes games and applications alike, and a project's `kind` mostly
changes defaults.

Each is a JSON file with a `format` and a `version`, as the engine's other
files are ([layout files](gui.md#layout-files), [themes](gui.md#theme-files),
[input definitions](input.md), [sprite sheets](media.md)):

| File | Format | What |
| --- | --- | --- |
| `project.json` | `badger-project` | What the project is, how it starts, what it mounts, what an export needs |
| `<name>.scene.json` | `badger-scene` | A scene's world, its actors, and what it does |

`badger/data.h` is the data model's module, in `src/data/`. A **type
registry** describes every value a file can hold, and the same descriptions
load, check, write and migrate files and export their schemas, for an editor
to come and for checking files by hand. The engine registers its own types;
a game module and scripts register theirs, at run time, with the same calls.

```c
tb_data_registry *registry = tb_data_registry_create(NULL);
tb_data_register_engine(registry);

tb_data_diagnostics *diagnostics = tb_data_diagnostics_create();
tb_data_document *scene = NULL;
tb_data_load_options options = {.format = "badger-scene", .stage = TB_DATA_STAGE_RUN, .vfs = vfs};
if (tb_data_load_file(registry, vfs, "Game/Scenes/title.scene.json", &options, &scene,
                      diagnostics) != TB_DATA_OK)
{
    /* Game/Scenes/title.scene.json:12:20: error: $.actors.ship.components.sprite.sheet: missing required value */
}
const tb_data_node *fov = tb_data_find(tb_data_root(scene), "actors.camera.components.camera.fov");
```

This page is the reference of the files: how they are written, how they
are checked, and every key. What the engine does with a scene at run time
comes with the systems that read each component.

## Files

### Full files

**Every key is written**, defaults included. A file that leaves a key out
loads with its default, and is written back with the key and its default
value; the keys a type has are there to read in any file of it, and a
default that changes reaches the files written after, not those before.

**Writing is deterministic.** The same values are the same bytes:

- indented two spaces, a value to a line, ended by a line break;
- `format` and `version` first, then each type's fields in the order the
  type declares them, which is the order of this page's tables;
- maps in the order of their keys, by byte, except maps of actors, which are
  in the order of their `order` field and then of their keys, so that the
  order siblings are shown in is the order they are written in;
- components in the order of their keys;
- floats in the fewest digits that read back as the same double, always
  with a fraction (`1.0`, `0.35`), and integers exactly;
- what no field describes, a value of a field of kind `any` or a component
  whose type is not registered, exactly as it was read, its keys in their
  order and its numbers in their own text.

A file written so is read and written back byte for byte, which the tests
check. `badger-data format` writes a file in this form, and `badger-data
format --check` fails on a file that is not, for a CI that keeps a
project's files so.

**Why.** Files that hold every key are explicit about what is there to set,
and an editor, a diff, or a person reading one sees the whole of it. Writing
deterministically keeps diffs to what changed. Actors are kept in a map by a
stable ID rather than in an array, so that two people who add actors to one
scene change different lines, and git merges them.

### Values

| Kind | JSON | Example |
| --- | --- | --- |
| `bool` | `true` or `false` | `"enabled": true` |
| `int` | an integer, exactly, in 64 bits | `"order": 2` |
| `float` | a number, read as a double | `"intensity": 2.5` |
| `string` | UTF-8 text | `"name": "Ship"` |
| `enum` | one of the field's choices, by name | `"projection": "orthographic"` |
| `vec2`, `vec3`, `vec4` | an array of two, three or four numbers | `"position": [0.0, 1.5, 0.0]` |
| `color` | an array of four numbers, red, green, blue and alpha, linear, none below 0 | `"color": [1.0, 0.6, 0.2, 1.0]` |
| `resource` | a file, by its VFS path from `/`; `""` for none | `"sheet": "/Game/Sprites/ship.sprites.json"` |
| `scene` | a scene file, by its VFS path, ending `.scene.json`; `""` for none | `"instance": "/Game/Prefabs/gun.scene.json"` |
| `actor` | an actor of the same scene, by its path of IDs; `""` for none | `"camera": "ship/eye"` |
| `list` | an array of the element kind | `"tags": ["player"]` |
| `map` | an object of the element kind, by key | `"variables": {"lives": {...}}` |
| `struct` | an object of a struct type | `"fog": {"enabled": true, ...}` |
| `components` | an object of components, by type, or `type#name` for more than one of a type | `"light#rim": {...}` |
| `any` | any JSON value, kept as written | `"args": {"volume": 0.5}` |

**Resources** are named by their path in the [VFS](vfs.md), from `/`:
`/Game/Sprites/ship.png` is the VFS's `Game/Sprites/ship.png`, which the
project's mount of its `Content` directory at `Game` serves. Each component
of the path is one the VFS takes: not empty, not `.` or `..`, without `\`
or `:`. A resource keeps its own format header: a sprite sheet is a
`badger-sprites` file, a layout a `badger-gui` file. Loading with a VFS
(`tb_data_load_options::vfs`) checks that every resource and scene a file
names is a file there; without one, only their form is checked.

**IDs** of actors and scenes are 1 to 64 of `A-Z a-z 0-9 _ -`.
`tb_data_make_id()` makes a new one, eight random lower-case letters and
digits of Crockford's base 32, as an editor names a new actor; an author may
name one by hand (`ship`, `camera`), as long as its siblings have no other
of the name. An ID never changes once something refers to it: it is what
files, overrides, connections and code name an actor by, and `name` is what
people call it.

### Requirements and stages

Every field has a default, so every key can be written. A field whose value
must not be empty is **required**, and what it requires depends on the
**stage** a file is checked for:

| Requirement | `TB_DATA_STAGE_EDIT` | `TB_DATA_STAGE_RUN` | `TB_DATA_STAGE_EXPORT` |
| --- | --- | --- | --- |
| `TB_DATA_REQUIRED`: a sprite's `sheet`, a scene's `id` | warning | error | error |
| `TB_DATA_REQUIRED_TO_EXPORT`: a project's `icon` and `copyright` | warning | nothing | error |

An editor opens a file with values still to fill; the engine runs a game
only when it has what it needs; an export also needs what its platforms'
metadata does. Empty means `""` for a string, a resource, a scene or an
actor, and no members for a list, a map or the components. Numbers and
booleans always hold a value, so they are never required; a field that
cannot be 0 has a range instead (`timer.duration` is above 0, 1 by default).

### Diagnostics

A load reports every error and warning it finds, not the first, to a
`tb_data_diagnostics` list. Each says where and why, as a compiler does:

```
Game/Scenes/title.scene.json:4:9: error: $.id: missing required value
Game/Scenes/title.scene.json:9:28: error: $.actors.ship.components.sprite.tint: expected an array of 4 numbers
Game/Scenes/title.scene.json:10:27: error: $.actors.ship.components.light.type: not one of the choices "laser"
Game/Scenes/title.scene.json:10:49: error: $.actors.ship.components.light.intensity: a number below the minimum
Game/Scenes/title.scene.json:5:13: error: $.camera: no such actor in the scene "nobody"
Game/Scenes/title.scene.json:14:19: warning: $.actors.ship.components.wobble: a component type not registered; kept as written "wobble"
```

| Part | What |
| --- | --- |
| `file` | The file's name, as the load was given it |
| `line`, `column` | Where the value at fault begins, from 1, the column in bytes; for a value the file leaves out, where the object that lacks it begins |
| `severity` | `TB_DATA_ERROR`, which fails the load, or `TB_DATA_WARNING`, which does not |
| `path` | The JSON path of the value: `$.actors.ship.components["light#rim"].color[3]` |
| `reason` | A short phrase: `missing required value`, `unknown key`, `expected a number` |
| `detail` | What was named, such as the unknown key; `""` for none |
| `message` | All of it, for a log |

A list keeps the first 1,000 and then says the rest were left out; its
counts (`tb_data_diagnostics_errors`, `tb_data_diagnostics_warnings`) go on
counting. Text that is not JSON has one diagnostic, with the line and
column the [JSON reader](serialization.md#json) gives. An editor that wants
a file with errors open asks for it (`keep_on_error`), and gets the values
that failed kept as they were written.

**What is an error.** A value of the wrong shape, a number out of its range
or not finite, a name an enum does not have, a key a type does not have, a
map key that is not an ID where IDs are wanted, a component key that is
neither a type nor `type#name`, a reference of the wrong form or to a file
the VFS does not have, a missing required value, and each format's own
rules below. **What is a warning:** a component, or a script class, that is
not registered.

### Components not registered

A component whose type is not registered, a game's whose module is not
loaded or a script's whose script has an error, is **kept as written** and
written back unchanged, its keys in their order and its numbers in their
text, with a warning. Nothing in a file is dropped because the engine that
reads it lacks a type: the file comes back whole when the type returns.

### Migrations

A format has a version, the newest this engine reads and the one it
writes. A file of an older version is brought forward by **migrations**,
each from one version to the next, registered with
`tb_data_add_migration()`, and run in order before the file is checked as
one of the current version. A migration works on the file's nodes:
`tb_data_rename()` renames a key in place, `tb_data_move()` moves a value,
`tb_data_put()` and `tb_data_remove()` add and take away; what it cannot
migrate it reports with `tb_data_check_error()`, and the load fails. A gap in
the chain, and a file newer than the engine, are errors.
`tb_data_document_file_version()` says the version the file was written in,
so a tool can say it migrated; writing the document writes the current
version, and `badger-data format` rewrites a project's files so.

Scenes are at version 1. Projects are at version 4: the migration from 1
renames `kind` to `type`, makes a game or an application an `app` (an
application's own defaults written out), and takes the license and the
binary from what the platforms' exports named, or derives the binary from
the name ([projects](#projects)). The migration from 2 moves nothing: version
3 adds what packages need ([dependencies](dependencies.md)), each key new and
its default what a version 2 file meant. The migration from 3 writes
`"language": "ruby"`, the only language there was: a version 4 file that
names none is of a project in C (decision
[0056](decisions/0056-projects-in-c.md)).

## The type registry

A **type** is a struct, a record inside a file, or a component, which an
actor carries. Each has **fields**, in order, each of a kind, with a
default, a requirement, a range, choices, the struct type of a struct or of
the elements of a list or map, what a resource names, and a sentence of
documentation. A **format** names the struct type of a file's root and its
version.

```c
static const char *const easings[] = {"linear", "smooth", "cubic"};
tb_data_type *ship = NULL;
tb_data_define_type(registry, &(tb_data_type_info){.name = "game.ship",
    .role = TB_DATA_ROLE_COMPONENT, .doc = "A ship the player flies.", .origin = "game"}, &ship);
tb_data_add_field(ship, &(tb_data_field_info){.name = "speed", .kind = TB_DATA_KIND_FLOAT,
    .default_json = "12", .flags = TB_DATA_FIELD_MINIMUM, .minimum = 0,
    .doc = "Its top speed, in meters a second."});
tb_data_add_field(ship, &(tb_data_field_info){.name = "hull", .kind = TB_DATA_KIND_RESOURCE,
    .requirement = TB_DATA_REQUIRED, .resource = "mesh", .doc = "The mesh drawn."});
tb_data_add_field(ship, &(tb_data_field_info){.name = "easing", .kind = TB_DATA_KIND_ENUM,
    .choices = easings, .choice_count = 3});
```

- **Registered at run time, from strings.** Every name, default and choice
  is copied, so a script binding passes strings it does not keep. A default
  is JSON text (`"12"`, `"[0, 1, 0]"`, `"\"linear\""`), checked against its
  kind, range and choices when the field is added; none gives the kind's
  own: `false`, `0`, `""`, the first choice, zeros, opaque white, an empty
  list or map, or a struct of its fields' defaults.
- **Names.** A type's name is `A-Z a-z 0-9 _ . :` from a letter, so a game
  namespaces its types (`game.ship`) and a script's class names its own
  (`Enemy::Turret`). A field's is `a-z 0-9 _` from a letter, as files write
  keys.
- **Types refer to one another by name**, and may be registered in any
  order. A field of a type not registered is an error when a file is checked.
- **A type's own check** (`tb_data_type_info::check`) runs once its fields
  are checked and filled in, for what one field cannot say alone: a state
  machine's `initial` names one of its `states`. It reports with
  `tb_data_check_error()` and `tb_data_check_warning()`, and may change
  values whose defaults depend on others (`tb_data_node_defaulted()`).
- **Typed by another registration.** `tb_data_check_as()` checks an object
  against a type, as the `script` and `behavior` components check their
  `properties` against the struct type their class registered.
- **Removed and registered again.** `tb_data_remove_type()` removes a type,
  as a script that reloads removes its types before it registers them again;
  no document of the registry may be alive. `tb_data_remove_format()`
  removes a format with its migrations, as a [native module](modules.md)
  that is unloaded removes the formats it registered; its root type is
  another entry, and stays.
- **Described back.** `tb_data_type_count()`, `tb_data_type_at()` (in the
  order of names), `tb_data_type_describe()`, `tb_data_field_count()` and
  `tb_data_field_describe()` give what was registered, for an editor's
  inspector and for a script's reflection.

A registration that does not hold together is refused with
`TB_DATA_INVALID`, and the type keeps none of it: a malformed name, a
default that is not JSON of the kind or is out of the range, a requirement
on a number or a boolean, an enum without choices, a range on a kind without
numbers, a list or map of lists or maps, or text that is not UTF-8.

### Scripts and the game module

Scripts (mruby, #451) and a game module register their types with these
calls. A script class's properties are a struct type named by the class, of
origin `"script"`: an actor's `script` component names the class, and its
`properties` are checked against the type once the class is registered.
Until it is, they are kept as written, with a warning, so a scene loads while
a script has an error. A game module's C behaviors do the same through the
`behavior` component, and a game's own components are components of origin
`"game"`.

### Nodes

A document is a tree of **nodes**, one for each value, which the check
annotates with the field and type that describe it:

| Function | What |
| --- | --- |
| `tb_data_root()` | The root object, without `format` and `version` |
| `tb_data_get()`, `tb_data_find()` | A member by key; a node by a path of keys and indexes, `"flow.states.title.scene"` |
| `tb_data_at()`, `tb_data_key_at()`, `tb_data_count()` | Members and values by position |
| `tb_data_bool()`, `tb_data_int()`, `tb_data_float()`, `tb_data_string()`, `tb_data_floats()` | Values |
| `tb_data_node_field()`, `tb_data_node_type()`, `tb_data_node_defaulted()` | What describes a value, and whether the file left it out |
| `tb_data_node_path()` | Its JSON path, for messages |
| `tb_data_set_*()`, `tb_data_put()`, `tb_data_append()`, `tb_data_remove()`, `tb_data_rename()`, `tb_data_move()` | Edits, by an editor or a migration |

`tb_data_check_document()` checks a document again after edits, or for
another stage, filling in what an edit removed; `tb_data_document_create()`
makes a new document of a format with every default, as an editor makes a
new file.

### Threading

A registry is externally synchronized while types are added or removed.
Once registration is done, loads, checks, writes and schema exports only read
it, and run on any number of threads at once, each with documents and
diagnostics of its own. A document and a diagnostics list are externally
synchronized.

### Limits

Files of 64 MiB at most, JSON nesting 160 deep, enough for actors nested 32
deep with their components' values; deeper is `TB_DATA_TOO_LARGE`. The
check recurses as deep as the nesting, which the limit bounds; copies,
conversions and paths do not recurse.

## C structures

A program's own state is usually a C structure. One table says what each of
its members is, and everything that needs the structure's shape reads that
table: files, the type registry, and the GUI's inspector. A structure is
described once.

```c
typedef struct player
{
    char name[32];
    int32_t level;
    float health;
    float at[3];
    int32_t keys[4];
} player;

static const tb_data_member player_members[] = {
    {.name = "name", .kind = TB_DATA_KIND_STRING, .default_json = "\"Nameless\"",
     TB_DATA_MEMBER(player, name)},
    {.name = "level", .kind = TB_DATA_KIND_INT, .minimum = 1, .maximum = 99,
     .default_json = "1", TB_DATA_MEMBER(player, level)},
    {.name = "health", .kind = TB_DATA_KIND_FLOAT, .minimum = 0, .maximum = 1,
     .default_json = "1", TB_DATA_MEMBER(player, health)},
    {.name = "at", .kind = TB_DATA_KIND_VEC3, TB_DATA_MEMBER(player, at)},
    {.name = "keys", .kind = TB_DATA_KIND_INT, TB_DATA_MEMBER_ARRAY(player, keys)},
};
```

A row of the table, `tb_data_member`, holds:

| Field | What it says |
| --- | --- |
| `name` | What files call the member, and its label when it has none |
| `kind` | What it holds: a `tb_data_kind` |
| `offset`, `size` | Where it is and how large an element is: `TB_DATA_MEMBER(type, member)` |
| `count` | Elements, for an array: `TB_DATA_MEMBER_ARRAY(type, member)` |
| `minimum`, `maximum` | Its range; with both 0, any number. One bound alone is written with `HUGE_VAL` for the other |
| `default_json` | Its default, as JSON text; NULL for its kind's own |
| `choices`, `choice_count` | An enumeration's names |
| `doc` | A sentence for people: a tooltip, a schema's description |
| `members`, `member_count`, `type` | For a structure inside it: its own table, and its registered type's name |
| `label`, `group`, `step`, `read_only`, `user` | What an inspector shows of it |

| Kind | In the structure | In JSON |
| --- | --- | --- |
| `BOOL` | `bool` | `true` or `false` |
| `INT` | a signed integer of 1, 2, 4 or 8 bytes | a whole number |
| `FLOAT` | `float`, or `double` when its size is 8 | a number, a `float` in its fewest digits |
| `STRING`, `RESOURCE`, `SCENE`, `ACTOR` | `char[size]`, ended by a NUL | a string |
| `ENUM` | an `int32_t` index of its choices | the choice's name |
| `VEC2`, `VEC3`, `VEC4`, `COLOR` | 2, 3, 4 and 4 `float`s | an array of numbers |
| `STRUCT` | a structure, by its own table | an object |
| any, with a `count` | an array of that many | an array of at most that many |

Lists, maps and components have no place in a C structure and are refused.

### From primitives to the productivity layer

The task: keep a program's state in a file. Set its defaults, load the file
if there is one, and save it.

On the productivity layer, 3 calls:

```c
player hero = {0};
tb_data_struct_error error = {0};
tb_data_struct_defaults(player_members, 5, &hero, NULL);                    /* 1 */
if (tb_data_struct_load_file(path, player_members, 5, &hero, &error) != TB_DATA_OK &&
    error.result != TB_DATA_NOT_FOUND)                                      /* 2 */
{
    report(error.message); /* "player.json:3:12: level: above its maximum" */
}
...
tb_data_struct_save_file(path, player_members, 5, &hero, &error);           /* 3 */
```

On the primitives, the same file takes a call for each member and each step
of the file: 6 to save a structure of one member, and 2 more for each
member after it; loading is as many again.

```c
/* Saving: 6 calls and 2 for each member. */
tb_stream text = {0};
tb_stream_open_buffer(NULL, &text);                                         /* 1 */
tb_json_writer *writer = tb_json_writer_create(&text, TB_JSON_INDENTED, NULL); /* 2 */
tb_json_write_begin_object(writer);                                         /* 3 */
tb_json_write_key(writer, "level", 5);                                      /* +1 a member */
tb_json_write_int64(writer, hero.level);                                    /* +1 a member */
/* ... the same for every member, an array and a nested object by hand ... */
tb_json_write_end_object(writer);                                           /* 4 */
tb_json_writer_finish(writer);                                              /* 5 */
tb_fs_replace_file(path_view, bytes, length);                               /* 6 */
/* Loading: tb_fs_read_file(), tb_json_parse(), then for each member
 * tb_json_find(), tb_json_as_int64(), a check of its range, and the
 * assignment; and the line and column of a fault from tb_json_offset_of(). */
```

| | Primitives | Productivity |
| --- | --- | --- |
| Save a structure of 5 members | 16 | 1 |
| Load it, checked | about 25 | 1 |
| Its defaults | an assignment a member | 1 |
| Compare two | a comparison a member | 1 |
| A fault names the member and the line | by hand | always |

**The primitives stay in reach.** `tb_data_member_get()` and
`tb_data_member_set()` read and write one element as a `tb_data_value`, as
it is given; `tb_data_member_check()` says whether a value is within a
member's range, with a reason; `tb_data_member_keep()` brings a number
within it. `tb_data_struct_write_json()` and `tb_data_struct_read_json()`
write and read the structure as one value of a larger JSON document, so a
program that keeps its own file format puts a structure inside it.

**What a load does.** Each key is a member's name; a key no member has is
an error. A member the file does not name keeps what the structure holds,
which is why a program sets its defaults first. Every value is checked
against its member's kind, its range and its choices, and the structure is
changed only when the whole file is accepted. A fault is a
`tb_data_struct_error`: the member as a path (`pack[1].count`), a reason
(`above its maximum`), the line and the column, and a message of all of it.
The text may hold comments and trailing commas.

**What a save does.** The file is written in memory, then put in place in
one step by `tb_fs_replace_file()`: a reader finds the old file or the new
one, whole. A structure that cannot be written (a number that is not
finite, a choice its member has not, text that is not UTF-8) writes nothing
and names the member.

### A structure as a registered type

Such a file has no version. When a file must outlive the code that wrote
it, the table registers as a type, and the file becomes a document of a
format with migrations:

```c
tb_data_type *type = NULL;
tb_data_define_type(registry, &(tb_data_type_info){.name = "player"}, &type);
tb_data_add_members(type, player_members, 5);          /* a field for each member */
tb_data_define_format(registry, &(tb_data_format_info){
    .name = "meadow-save", .version = 2, .root_type = "player"});
tb_data_add_migration(registry, "meadow-save", 1, rename_rank_to_level, NULL);

tb_data_struct_to_node(player_members, 5, &hero, tb_data_root(document), NULL);   /* to save */
tb_data_struct_from_node(player_members, 5, &hero, tb_data_root(document), NULL); /* once loaded */
```

`tb_data_add_members()` adds the same names, kinds, ranges, choices,
defaults and documentation; an array becomes a list, and a structure a
field of its member's `type`. A document filled by
`tb_data_struct_to_node()` is saved by `tb_data_save()`, and one that
`tb_data_load()` read, migrated and checked fills the structure with
`tb_data_struct_from_node()`, which passes by fields the table does not
name. That is how a [saved game](saves.md) is a C structure.

## Schemas and `badger-data`

`tb_data_write_schema()` writes a format as [JSON Schema
2020-12](https://json-schema.org/draft/2020-12/schema): its root type's
fields, and every registered type under `$defs`, with each field's kind,
default, range, choices and documentation. What JSON Schema has no word for
is in keywords of the engine's own: `x-badger-kind`, `x-badger-required`
(`run` or `export`), `x-badger-resource`, `x-badger-role`,
`x-badger-origin`, `x-badger-order-field` and `x-badger-version`. An editor
builds its inspector from it; an editor of text that reads JSON Schema
completes and checks keys as they are typed.

`badger-data`, a developer tool built with the engine (`TB_BUILD_DATA_TOOL`)
and never shipped, knows the engine's types:

```
badger-data check level.scene.json project.json             # every error and warning
badger-data check --stage export --mount Game=Content project.json
badger-data format level.scene.json                        # rewrite in full, migrated
badger-data format --check Content/Scenes/*.scene.json     # fail on a file not in full form
badger-data schema --output schemas                        # badger-project.schema.json, badger-scene.schema.json
```

A game's own types are the game's to export, from its registry, with the
same function.

## Projects

A project is one `project.json`, at the root of the project's directory,
format `badger-project`, its manifest (decision 0010). It is what the project
is: its type (an app, a tool, a library or a plugin), its language, its names, version and
license, as its exports, its stores and its packages name it; what it is
granted and what it uses; how it starts; what it mounts; the defaults of its
settings; and what each platform's export needs. `badger new` writes one
([the badger command line](badger.md#badger-new)).

```json
{
  "format": "badger-project",
  "version": 4,
  "type": "app",
  "language": "ruby",
  "name": "Weather Report",
  "binary": "Weather-Report",
  "project_version": "0.1.0",
  "copyright": "Copyright 2026 bluesentinelsec",
  "license": "Apache-2.0",
  "id": "io.github.bluesentinelsec.weather-report",
  "icon": "/Game/Icons/weather-report.png",
  "startup": {"scene": "/Game/Scenes/title.scene.json"},
  ...
}
```

(Every key is written in a real file; this one is cut short.)

**The version.** `project_version` is the project's own semantic version,
which a tool or a package is known by. The engine's and badger's releases
take theirs from the root `VERSION` file, as every other version of a
release does (see [releasing](releasing.md)). The
player's own settings are the player's file's, layered over the project's
`settings`, as [settings](settings.md) layers them.

**The project's own checks.** `id` is a reverse-DNS name, two or more labels
of `a-z 0-9 -` separated by dots, as macOS bundles, Linux desktop entries
and AppStream want it. `binary`, `project_version`, `license` and `module`,
when they are given, follow the rules of `badger/naming.h`,
`badger/semver.h` and `badger/license.h`. Only an app or a plugin in Ruby must
name a scene it starts in; a tool or a library needs none, and a program in C
starts in its own `main()`. `homepage`, when there is one, begins `https://` or
`http://`. The project starts in `startup.scene`, or in the flow's
`initial` state: one of them is required of such a project, as a required field is. Every
state a flow's transitions and `initial` name is one of its states.

**Defaults of an application.** `kind` is `game` by default. An
application's `application.render_on_demand` and
`application.confirm_close` are `true` where its file leaves them out,
since a tool draws when something changes and asks before it loses work; a
game ignores the section. `remember_window` is `false` for both, so a
window opens where the platform puts it until a project asks otherwise.

**The flow.** A project's scenes as states, after a game's screens: a
splash, the title, play, the credits. Each state names its scene and the
transitions that leave it: on an event a scene sends, on `next`, or on
`timeout` after some seconds, each with its fade. With no states, the
project starts in `startup.scene` and its scenes move on their own.

**Persistent scenes** live from start to end, across scene changes, as
Unreal's GameInstance and Godot's autoloads do: music that plays on, a
score kept, an overlay of the developer's.

**Settings.** `settings.defaults` are the project's defaults of settings by
name (`"graphics.fov": 90`), under the player's own; `development` and
`release` are over them in builds of each kind. This is where an
application changes what the engine does by default.

**Content.** In development, `content.mounts` mount directories, relative to
the project file's, into the VFS: `Content` at `Game` by default, which is
what `/Game/...` names. A release mounts `content.packages`, cooked from
them.

**Publisher.** `publisher` is `bluesentinelsec` by default, as the engine's
own releases are published (see AGENTS.md); a project of someone else's
sets its own.

### Booting a project

`badger/project.h` is the boot path that reads a project file, in
`src/project/`:

```c
tb_project *project = NULL;
tb_project_options options = {.stage = TB_DATA_STAGE_RUN, .development = true};
if (tb_project_load(registry, "C:/Games/Weather-Report", &options, &project, diagnostics) != TB_PROJECT_OK)
{
    /* C:/Games/Weather-Report/project.json:1:1: error: $.name: missing required value */
}
tb_project_mount(project, vfs, package_key, diagnostics);   /* Content at Game, or the packages */
tb_project_apply_settings(project, settings, diagnostics); /* under the player's file */
const char *first = tb_project_start_scene(project);       /* "/Game/Scenes/title.scene.json" */
```

| Function | What |
| --- | --- |
| `tb_project_load()` | Reads `project.json` from the project's directory, an absolute path, and checks it for the stage. Its diagnostics name the file by its path |
| `tb_project_mount()` | Mounts `content.mounts` in development, each directory relative to the project's, and `content.packages` in a release, with their key |
| `tb_project_apply_settings()` | Sets `settings.defaults`, then `settings.development` or `settings.release`, in the settings' default file layer, under the player's file and the command line. A setting not there, and a value it refuses, are reported where they are written, and the rest are applied |
| `tb_project_start_scene()` | The flow's initial state's scene, or else `startup.scene` |
| `tb_project_feature_count()`, `tb_project_feature()` | The features `features` grants, by name, for badger/script.h's `features` |
| `tb_project_check()` | Checks the project and every scene it reaches, for a stage, with every file each names required to be in the VFS: the start-up scene, the flow's and the persistent scenes, and the scenes those place, spawn or extend, each once |

A value of `settings` is written as its setting takes it: `true` or
`false`, a number, or a choice or text as a string
(`"display.vsync": "off"`). A project's defaults sit where a game's default
file does; the player's choices and the command line stay over them.

**Exports.** `badger-data project --stage export DIRECTORY` loads a project,
mounts its content, and checks it and every scene it reaches for export.
`demo/project.json` is the studio's, for when it hosts data scenes.

### Keys of the project

Every type of a project file, from its root.

### `project`

A game or an application: its identity, start-up, content and exports.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `type` | enum: `app`, `tool`, `library`, `plugin` | `"app"` |  | What it is: an app (a game or a GUI application), a tool (a command-line program), a library of Ruby, or a plugin of the studio. |
| `language` | enum: `c`, `cpp`, `ruby` | `"c"` |  | What it is written in: c, cpp or ruby. |
| `name` | string | `""` | to run | Its name, as people see it: Weather Report. |
| `binary` | string | `""` |  | The program's file name, without .exe, and the project's directory: ASCII letters keeping their case, digits and single hyphens: Weather-Report. |
| `project_version` | string | `"0.1.0"` |  | Its version, a semantic version: MAJOR.MINOR.PATCH. |
| `description` | string | `""` |  | A sentence about it, for stores and desktop entries. |
| `publisher` | string | `"bluesentinelsec"` | to export | Who publishes it, in exports' metadata. |
| `copyright` | string | `""` | to export | Its copyright line, in exports' metadata. |
| `license` | string | `""` |  | Its license: an SPDX identifier or expression, such as MIT, or proprietary. |
| `id` | string | `""` | to run | A reverse-DNS name, unique to it: io.github.bluesentinelsec.weather-report. |
| `module` | string | `""` |  | Its module path, for sharing and fetching, all lowercase: github.com/bluesentinelsec/weather-report. |
| `homepage` | string | `""` |  | Its web page, beginning https://. |
| `icon` | resource | `""` | to export | Its icon, a square PNG of at least 512 pixels, from which every platform's are made. |
| `features` | list of string | `[]` |  | The runtime's features it is granted, by name, such as console (decision 0009). |
| `dependencies` | list of [`dependency`](#dependency) | `[]` |  | The packages it uses, each by module path and version. |
| `test_dependencies` | list of [`dependency`](#dependency) | `[]` |  | The packages its tests use, never shipped, and not followed in a package used by another. |
| `platform_dependencies` | [`platform_dependencies`](#platform_dependencies) | its fields' |  | The packages it uses on one platform only, fetched only there. |
| `libraries` | list of [`library`](#library) | `[]` |  | What a library package offers an importer: each a Ruby entry file or a native module. |
| `engine` | string | `""` |  | The engine it is built with: latest, a release such as 0.14.0, a commit, or a directory that begins with ./ or ../; none for latest. Of a package that another project uses, a release is the lowest that it works with. |
| `retract` | list of [`retraction`](#retraction) | `[]` |  | Versions of this package not to use, each with why. |
| `replace` | list of [`replacement`](#replacement) | `[]` |  | Packages taken from a local directory instead of fetched, while they are developed; only the project being built's count. |
| `packages` | list of [`repository_package`](#repository_package) | `[]` |  | At a repository's root: the packages it holds in directories, and how each releases. |
| `build` | [`project_build`](#project_build) | its fields' |  | How badger build ships it, where its flags do not say. |
| `startup` | [`project_startup`](#project_startup) | its fields' |  | How it starts. |
| `flow` | [`flow`](#flow) | its fields' |  | Its scenes as states, and what moves between them. |
| `persistent` | list of scene | `[]` |  | Scenes that live from start to end, across scene changes, as Godot's autoloads. |
| `content` | [`project_content`](#project_content) | its fields' |  | What it mounts. |
| `settings` | [`project_settings`](#project_settings) | its fields' |  | Its defaults of settings, under what the player chooses. |
| `input` | [`project_input`](#project_input) | its fields' |  | Its actions and mapping contexts. |
| `rendering` | [`project_rendering`](#project_rendering) | its fields' |  | How it draws. |
| `audio` | [`project_audio`](#project_audio) | its fields' |  | How it mixes. |
| `localization` | [`project_localization`](#project_localization) | its fields' |  | The languages it speaks. |
| `modules` | [`project_modules`](#project_modules) | its fields' |  | What it is built from. |
| `platforms` | [`project_platforms`](#project_platforms) | its fields' |  | What each platform's export needs beyond the rest. |
| `application` | [`project_application`](#project_application) | its fields' |  | What an application does that a game does not; a game ignores it. |

### `dependency`

A package a project uses ([dependencies](dependencies.md), decision
[0036](decisions/0036-packages.md)); `badger get` will fill the list (#499).

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `module` | string | `""` | to run | The package's module path: github.com/user/name, or github.com/user/kit/audio for a package in a directory of its repository. |
| `version` | string | `""` | to run | The lowest semantic version of it the project needs; the build takes the highest that anything asks for. |
| `link` | enum: `static`, `shared` | `"static"` |  | For a native package: static links it into the program, shared beside it. |
| `libraries` | list of string | `[]` |  | The libraries of it the project takes, by name; none for all. |

### `platform_dependencies`

The packages a project uses on one platform only.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `windows` | list of [`dependency`](#dependency) | `[]` |  | Packages it uses on Windows only. |
| `macos` | list of [`dependency`](#dependency) | `[]` |  | Packages it uses on macOS only. |
| `linux` | list of [`dependency`](#dependency) | `[]` |  | Packages it uses on Linux only. |

### `library`

A library a package offers.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `name` | string | `""` | to run | Its name, which an importer takes it by. |
| `kind` | enum: `ruby`, `native` | `"ruby"` |  | Ruby code, or a native module of C built by CMake. |
| `entry` | string | `""` |  | For Ruby: the file an importer requires, from the package's root: lib/audio.rb. |
| `target` | string | `""` |  | For a native module: its CMake target. |

### `retraction`

A version of a package not to use.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `version` | string | `""` | to run | A version of this package not to use. |
| `reason` | string | `""` |  | Why, for the message that skips it. |

### `replacement`

A package taken from a local directory.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `module` | string | `""` | to run | The module path of the package replaced. |
| `directory` | string | `""` | to run | The directory it is taken from, relative to this file's: ../kit/audio. |

### `repository_package`

A package a repository holds in a directory.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `directory` | string | `""` | to run | Its directory, relative to the repository's root: audio. |
| `release` | enum: `together`, `alone` | `"together"` |  | together: tagged with the repository, v1.2.0; alone: tagged with its directory, audio/v1.2.0. |

### `project_build`

How `badger build` ships a project ([decision 0022](decisions/0022-badger-build.md)); its flags override each key.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `data` | enum: `embed`, `archive` | `"embed"` |  | Where its data goes: embed compiles it into the program; archive writes <binary>.bpk beside it. |
| `obfuscate` | bool | `false` |  | Obfuscate its data with a key compiled into the program; this deters casual extraction and is not security. |

### `project_startup`

How a project starts.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `scene` | scene | `""` |  | The scene the project starts in; required unless a flow names its initial state. |

### `flow`

A project's scenes as states, and the transitions between them.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `initial` | string | `""` |  | The state the project starts in; none starts in startup.scene, with no flow. |
| `states` | map of [`flow_state`](#flow_state) | `{}` |  | The states, by name: splash, title, play, credits. |

### `flow_state`

A state of a project's flow: a scene, and the ways out of it.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `scene` | scene | `""` | to run | The scene shown in this state. |
| `transitions` | list of [`flow_transition`](#flow_transition) | `[]` |  | What leaves the state, and where to. |

### `flow_transition`

A way out of a flow's state.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `on` | string | `""` | to run | What takes it: an event a scene sends, "next", or "timeout". |
| `to` | string | `""` | to run | The state it goes to, by name. |
| `after` | float | `0` |  | For "timeout": seconds in the state before it is taken. (at least 0) |
| `fade` | [`fade`](#fade) | its fields' |  | The fade between the two scenes. |

### `fade`

A fade through a color between two scenes.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `duration` | float | `0.35` |  | Seconds the fade takes; 0 cuts. (at least 0) |
| `easing` | enum: `smooth`, `linear`, `cubic` | `"smooth"` |  | How it moves: smoothstep, at a constant rate, or cubic. |
| `color` | color | `[0, 0, 0, 1]` |  | The color it fades through. |

### `project_content`

What a project mounts.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `mounts` | list of [`mount`](#mount) | `[{"point": "Game", "directory": "Content", "priority": 0}]` |  | Directories mounted in development. |
| `packages` | list of [`package`](#package) | `[]` |  | Packages mounted in a release, cooked from the mounts. |

### `mount`

A directory mounted in the VFS.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `point` | string | `"Game"` |  | Where it is mounted in the VFS: Game is what /Game/... names. |
| `directory` | string | `"Content"` |  | The directory mounted, relative to the project file's. |
| `priority` | int | `0` |  | Of two mounts with a file, the higher wins. |

### `package`

A package mounted in the VFS.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `path` | string | `""` | to run | The package file, relative to the project file's directory. |
| `point` | string | `"Game"` |  | Where it is mounted in the VFS. |
| `priority` | int | `0` |  | Of two mounts with a file, the higher wins. |

### `project_settings`

A project's defaults of settings, by build.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `defaults` | map of any | `{}` |  | Settings' defaults in every build, by name, under the player's own: "graphics.fov": 90. |
| `development` | map of any | `{}` |  | Defaults of development builds, over those. |
| `release` | map of any | `{}` |  | Defaults of release builds, over those. |

### `project_input`

A project's actions and mapping contexts.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `definitions` | list of resource | `[]` |  | Files of actions and mapping contexts; the engine's ui context is always there. |
| `contexts` | list of string | `[]` |  | Contexts pushed at start-up, by name, beneath any a scene pushes. |

### `project_rendering`

How a project draws.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `backends` | list of enum | `[]` |  | The backends the project allows, in order of preference; none for every backend its platform builds. |
| `lighting` | enum: `raster`, `hybrid`, `path_tracing` | `"raster"` |  | The lighting mode it starts in; graphics.lighting's default. |
| `design_resolution` | vec2 | `[1920, 1080]` |  | The size its screens are designed at, in units, placed on any window by the display policy. (each above 0) |
| `minimum_tier` | enum: `low`, `medium`, `high`, `ultra` | `"low"` |  | The lowest quality tier it supports. |

### `project_audio`

How a project mixes.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `buses` | list of [`audio_bus`](#audio_bus) | `[{"name": "music"}, {"name": "effects"}, {"name": "voice"}]` |  | The buses sounds play on, beneath the master bus. |

### `audio_bus`

A bus of the mixer.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `name` | string | `""` | to run | Its name, which sounds play on. |
| `parent` | string | `"master"` |  | The bus it mixes into. |
| `volume` | float | `1` |  | Its loudness, before the player's volume. (at least 0, at most 1) |

### `project_localization`

The languages a project speaks.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `default_language` | string | `"en"` |  | The language shown when the player's is not supported, by BCP 47 tag. |
| `languages` | list of string | `["en"]` |  | The languages supported. |
| `string_tables` | list of resource | `[]` |  | Files of strings by key, for each language. |

### `project_modules`

What a project is built from.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `engine` | list of string | `[]` |  | The engine's modules it uses; none for all. |
| `plugins` | list of string | `[]` |  | Plugins it loads, by name: dlss, fsr. |
| `game` | string | `""` |  | Its game module, whose types and behaviors it registers; none for none. |

### `project_platforms`

What each platform's export needs.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `windows` | [`platform_windows`](#platform_windows) | its fields' |  | What a Windows export needs. |
| `macos` | [`platform_macos`](#platform_macos) | its fields' |  | What a macOS export needs. |
| `linux` | [`platform_linux`](#platform_linux) | its fields' |  | What a Linux export needs. |

### `platform_windows`

What a Windows export needs.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `executable` | string | `""` |  | The executable's name, without .exe; none for the project's. |
| `icon` | resource | `""` |  | An icon of the sizes Windows uses; none to make one from the project's icon. |

### `platform_macos`

What a macOS export needs.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `bundle_id` | string | `""` |  | CFBundleIdentifier; none for the project's id. |
| `minimum_os` | string | `"11.0"` |  | LSMinimumSystemVersion. |
| `category` | string | `"public.app-category.games"` |  | LSApplicationCategoryType. |
| `info_plist` | map of any | `{}` |  | More keys of Info.plist, written as they are. |

### `platform_linux`

What a Linux export needs.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `categories` | list of string | `["Game"]` |  | The desktop entry's Categories. |
| `summary` | string | `""` |  | AppStream's summary; none for the project's description. |
| `metadata_license` | string | `"CC0-1.0"` |  | AppStream's metadata_license. |
| `project_license` | string | `"Apache-2.0"` |  | AppStream's project_license, by SPDX name. |

### `project_application`

What an application does that a game does not.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `single_instance` | bool | `false` |  | Open files in the running instance rather than start another. |
| `file_types` | list of [`file_type`](#file_type) | `[]` |  | Kinds of file it opens, registered with the system on export. |
| `render_on_demand` | bool | `false` |  | Draw only when something changed, rather than every frame; an application's default. |
| `remember_window` | bool | `false` |  | Open its window where and as large as it last was. |
| `confirm_close` | bool | `false` |  | Ask before closing with work not saved; an application's default. |

### `file_type`

A kind of file an application opens.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `extension` | string | `""` | to run | Its extension, without the dot. |
| `description` | string | `""` |  | What the system calls it. |
| `icon` | resource | `""` |  | Its icon; none for the project's. |

## Scenes

A scene is a `<name>.scene.json` file, format `badger-scene`: its world's
settings, its actors, and what it does. Splash screens, menus, levels,
overlays, loading screens, credits and tools' screens are all scenes, and
`role` says which, so that each picks the defaults that suit it: an overlay
pauses what is under it.

```json
{
  "format": "badger-scene",
  "version": 1,
  "id": "t1tle5cn",
  "name": "Title",
  "role": "menu",
  "camera": "camera",
  "actors": {
    "camera": {"name": "Camera", "order": 0, "components": {"camera": {...}, "transform2d": {...}}, ...},
    "menu": {"name": "Menu", "order": 1, "components": {"gui": {"layout": "/Game/UI/title.json", ...}}, ...},
    "ship": {"name": "Ship", "order": 2, "children": {"exhaust": {...}}, ...}
  },
  ...
}
```

`tests/data/model/title.scene.json` is a whole one.

- **`id`** is the scene's, made when the scene is made and never changed, so
  that a scene renamed or moved is still the same scene to what refers to it.
- **`extends`** names a base scene this one is made from and changes.
- **`camera`** names the actor the scene is seen through, which must have a
  `camera` component. None takes the scene's first camera, or the engine's.
- **`input.contexts`** are pushed when the scene is entered, each with its
  priority, and popped when it is left.
- **`transitions`** are the fades into and out of it, after the demo host's
  (`duration`, `easing` of `smooth`, `linear` or `cubic`, and `color`).
- **`variables`** are typed values the scene's actors and events share: a
  type and a first value, `null` for the type's zero. A value of another
  type is an error.
- **`events`** are what the scene does on entering (`on_enter`), on leaving
  (`on_exit`), and on the events its actors send: actions in order.
- **`world.physics`** is kept as written until the engine has a physics
  module, which open questions in AGENTS.md leave to decide.

**Every actor reference names an actor of the scene**, by its path of IDs
from the scene's `actors`: `ship/gun` is `gun` among the children of `ship`.
A path that goes on into an actor that places a scene (`instance`) is
resolved by that scene, and is not checked here.

### Keys of a scene

### `scene`

A scene: its world, its actors, and what it does.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `id` | string | `""` | to run | Its ID, made when it is made and never changed. |
| `name` | string | `""` |  | What people call it. |
| `extends` | scene | `""` |  | A scene it is made from and changes; none for none. |
| `role` | enum: `level`, `menu`, `splash`, `overlay`, `loading`, `credits`, `tool` | `"level"` |  | What it is for, which picks defaults: an overlay pauses what is under it. |
| `world` | [`scene_world`](#scene_world) | its fields' |  | Its simulation. |
| `environment` | [`scene_environment`](#scene_environment) | its fields' |  | Its sky, light and fog. |
| `camera` | actor | `""` |  | The actor it is seen through; none for its first camera, or the engine's. |
| `systems` | list of [`scene_system`](#scene_system) | `[]` |  | Systems it runs beyond the engine's. |
| `input` | [`scene_input`](#scene_input) | its fields' |  | Its input. |
| `audio` | [`scene_audio`](#scene_audio) | its fields' |  | Its music and ambience. |
| `transitions` | [`scene_transitions`](#scene_transitions) | its fields' |  | Its fades in and out. |
| `variables` | map of [`variable`](#variable) | `{}` |  | Values its actors and events share, by name. |
| `events` | list of [`event_handler`](#event_handler) | `[]` |  | What it does on entering, on leaving, and on events. |
| `preload` | list of resource | `[]` |  | Files loaded before it is entered, beyond those its actors name. |
| `actors` | map of [`actor`](#actor) | `{}` |  | Its actors, by ID. |

### `scene_world`

A scene's simulation.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `clock` | [`world_clock`](#world_clock) | its fields' |  | Its simulation's clock. |
| `gravity` | vec3 | `[0, -9.81, 0]` |  | Gravity, in meters a second a second. |
| `physics` | map of any | `{}` |  | Settings of a physics module, kept as written until the engine has one. |

### `world_clock`

A scene's simulation clock.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `tick_rate` | int | `0` |  | Simulation ticks a second; 0 for the engine's engine.tick_rate. (at least 0, at most 1000) |
| `time_scale` | float | `1` |  | How fast its time runs, as a multiple: 0 stops it, 0.5 is slow motion. (at least 0) |

### `scene_environment`

A scene's sky, light and fog.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `background` | color | `[0, 0, 0, 1]` |  | The color behind everything, where there is no sky. |
| `sky` | enum: `none`, `procedural` | `"none"` |  | None, or the engine's procedural sky lit by the scene's directional light. |
| `ambient` | color | `[0.03, 0.03, 0.03, 1]` |  | Light that comes from everywhere, linear. |
| `exposure` | float | `0` |  | Exposure, in stops above or below the camera's. |
| `fog` | [`fog`](#fog) | its fields' |  | Its fog. |

### `fog`

Fog.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `enabled` | bool | `false` |  | Whether there is fog. |
| `color` | color | `[0.5, 0.55, 0.6, 1]` |  | Its color, linear. |
| `density` | float | `0.02` |  | How thick it is: the fraction of light lost each meter. (at least 0) |

### `scene_system`

A system a scene runs.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `name` | string | `""` | to run | The system, by its registered name. |
| `phase` | enum: `tick`, `update`, `draw` | `"tick"` |  | When it runs: each tick, each frame before drawing, or while drawing. |
| `enabled` | bool | `true` |  | Whether it runs. |

### `scene_input`

A scene's input.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `contexts` | list of [`input_context`](#input_context) | `[]` |  | Contexts pushed when the scene is entered, and popped when it is left. |

### `input_context`

A mapping context a scene pushes.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `context` | string | `""` | to run | A mapping context, by name, from the project's input definitions. |
| `priority` | int | `0` |  | Higher takes input first. |

### `scene_audio`

A scene's music and ambience.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `music` | resource | `""` |  | Music looped while it plays; none for silence. |
| `ambience` | resource | `""` |  | An ambient loop under it; none for none. |
| `fade` | float | `1` |  | Seconds its music and ambience fade in and out. (at least 0) |

### `scene_transitions`

A scene's fades in and out.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `in` | [`fade`](#fade) | its fields' |  | The fade into it. |
| `out` | [`fade`](#fade) | its fields' |  | The fade out of it. |

### `variable`

A typed value a scene's actors share.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `type` | enum: `float`, `int`, `bool`, `string`, `vec2`, `vec3`, `color` | `"float"` |  | What it holds. |
| `value` | any | `null` |  | What it holds first; null for the type's zero. |

### `event_handler`

What a scene does on an event.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `on` | string | `""` | to run | The event: on_enter, on_exit, or one an actor sends. |
| `actions` | list of [`action`](#action) | `[]` |  | What is done, in order. |

### `action`

Something done: an action of the engine's or a target's, with arguments.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `action` | string | `""` | to run | What is done, by name: scene.replace, audio.play, actor.enable. |
| `target` | actor | `""` |  | The actor it is done to; none for the scene. |
| `args` | map of any | `{}` |  | The action's arguments, by name. |

## Actors

An actor is a member of a scene's `actors`, or of an actor's `children`,
keyed by its ID. It has a `name` for people, an `order` among its siblings,
whether it is `enabled`, `tags` to find it by, its `components`, the
`connections` of its events, and its `children`, which move with it.

**Components** are keyed by their type: `"sprite"`, `"light"`. An actor
with more than one of a type names each: `"light#rim"`, `"light#fill"`, the
part after `#` an ID. A component whose type is not registered is kept as
written, with a warning.

**Instances.** An actor whose `instance` names a scene places that scene
there, as a prefab: its actors become the actor's. `overrides` change the
instance's values for this placement alone, each keyed by the path of the
instance's actor, the component and the field:
`"barrel/mesh.visible": false`. The scene and its overrides are kept as
written now, and resolved with the run-time scene graph.

**Connections** are an actor's events, and what each calls, as Godot's
signals are: on `event`, the `target` actor (this actor when there is none)
does `action` with `args`.

**The actor's own check:** a `body` needs a `collider` on the same actor.

### Keys of an actor

### `actor`

Something in a scene: components, and actors inside it.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `name` | string | `""` |  | What people call it; its key is what files and code do. |
| `order` | int | `0` |  | Its place among its siblings: lower first, then by ID. |
| `enabled` | bool | `true` |  | Whether it and its children run and are drawn. |
| `tags` | list of string | `[]` |  | Names to find it and its kind by. |
| `instance` | scene | `""` |  | A scene placed here as a prefab; none for none. |
| `overrides` | map of any | `{}` |  | Values of the instance's that differ here, by "<actor path>/<component>.<field>". |
| `components` | components | `{}` |  | Its components, by type, or type#name for more than one. |
| `connections` | list of [`connection`](#connection) | `[]` |  | Its events, and what they call. |
| `children` | map of [`actor`](#actor) | `{}` |  | Actors inside it, by ID, moving with it. |

### `connection`

An actor's event and what it calls, as Godot's signals.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `event` | string | `""` | to run | The event of this actor's that it answers. |
| `target` | actor | `""` |  | The actor it calls; none for this actor. |
| `action` | string | `""` | to run | What the target does, by name. |
| `args` | map of any | `{}` |  | The action's arguments, by name. |

## Components

The engine's components, which its systems read. What each does at run time
comes with the systems that bind it; the files hold them from now on.

| Component | What | Required |
| --- | --- | --- |
| [`transform`](#transform), [`transform2d`](#transform2d) | Where it is, in 3D or 2D, relative to its parent | |
| [`camera`](#camera) | A view the scene is drawn from | |
| [`mesh`](#mesh) | A mesh drawn at the actor | `mesh` |
| [`sprite`](#sprite) | A frame of a sprite sheet | `sheet` |
| [`light`](#light) | A point, spot or directional light | |
| [`audio_source`](#audio_source), [`audio_listener`](#audio_listener) | A sound played from the actor; where sound is heard from | `sound` |
| [`gui`](#gui) | Widgets of a layout file over the scene | `layout` |
| [`text`](#text) | A line or paragraph of text | `text` |
| [`collider`](#collider), [`body`](#body) | A shape for collision; a body the simulation moves | |
| [`trigger`](#trigger) | A volume that sends events as actors enter and leave it | |
| [`animator`](#animator) | A skeleton's animation | `skeleton` |
| [`input_actions`](#input_actions) | A mapping context pushed while the actor is enabled | `context` |
| [`state_machine`](#state_machine) | States and the events that move between them | `states`, `initial` |
| [`timer`](#timer) | A countdown that sends an event | |
| [`spawner`](#spawner) | Places a scene as a prefab | `scene` |
| [`script`](#script) | A script class attached to the actor | `class` |
| [`behavior`](#behavior) | A C behavior of the game module's | `type` |

**Decisions.**

- **A shape is never required.** `collider.shape` and `trigger.shape` are
  enums, which always hold a value: a box by default. A collider's other
  keys say the size of whichever shape it is.
- **A timer's duration is above 0**, 1 second by default, rather than
  required: numbers always hold a value, and 0 is the one that makes no
  sense.
- **`collider` and `body` are placeholders** of a physics module to come:
  their keys are the ones every physics engine has, and the open question
  of the physics scope may add more.
- **`script` and `behavior` hold their properties as a map**, typed by the
  struct type their class or behavior registers, so that a scene loads
  whether or not its script has registered (see [scripts and the game
  module](#scripts-and-the-game-module)).
- **A state machine's states are keyed by name**, and its `initial` state
  and every transition's `to` must be one of them.

### Keys of the components

### `transform`

Where an actor is in 3D, relative to its parent.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `position` | vec3 | `[0, 0, 0]` |  | Where it is, in its parent's space, in meters. |
| `rotation` | vec3 | `[0, 0, 0]` |  | Its turn about x, y and z, in degrees: yaw about y, then pitch about x, then roll about z. |
| `scale` | vec3 | `[1, 1, 1]` |  | Its size along x, y and z, as a multiple. |

### `transform2d`

Where an actor is in 2D, relative to its parent.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `position` | vec2 | `[0, 0]` |  | Where it is, in its parent's space, in units. |
| `rotation` | float | `0` |  | Its turn, in degrees, counterclockwise. |
| `scale` | vec2 | `[1, 1]` |  | Its size along x and y, as a multiple. |
| `layer` | int | `0` |  | What it is drawn over: higher layers are drawn later. |

### `camera`

A view the scene can be drawn from.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `projection` | enum: `perspective`, `orthographic` | `"perspective"` |  | Perspective for 3D, orthographic for 2D and isometric views. |
| `fov` | float | `70` |  | The vertical field of view of a perspective camera, in degrees; the player's graphics.fov wins where a game lets it. (at least 1, at most 179) |
| `size` | float | `10` |  | The height an orthographic camera sees, in units. (above 0) |
| `near` | float | `0.1` |  | The nearest distance drawn, in meters. (above 0) |
| `far` | float | `1000` |  | The farthest distance drawn, in meters. (above 0) |

### `mesh`

A mesh drawn at the actor.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `mesh` | resource | `""` | to run | The mesh drawn. |
| `material` | resource | `""` |  | The material it is drawn with; none for the mesh's own, or the engine's graybox grid. |
| `visible` | bool | `true` |  | Whether it is drawn. |
| `cast_shadows` | bool | `true` |  | Whether it casts shadows. |

### `sprite`

A frame of a sprite sheet drawn at the actor.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `sheet` | resource | `""` | to run | The sprite sheet its frames come from. |
| `frame` | string | `""` |  | The frame shown, by name; none for the sheet's first. |
| `animation` | string | `""` |  | The animation played, by name; none for a still frame. |
| `tint` | color | `[1, 1, 1, 1]` |  | A color its texels are multiplied by. |
| `pivot` | vec2 | `[0.5, 0.5]` |  | The point of the frame at its position, from its top left corner, as a fraction of its size. (each at least 0, each at most 1) |
| `flip_x` | bool | `false` |  | Mirror it left to right. |
| `flip_y` | bool | `false` |  | Mirror it top to bottom. |

### `light`

A light at the actor.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `type` | enum: `point`, `spot`, `directional` | `"point"` |  | A point, a spot, or a directional light such as the sun. |
| `color` | color | `[1, 1, 1, 1]` |  | Its color, linear. |
| `intensity` | float | `1` |  | How bright it is, as a multiple of its color. (at least 0) |
| `range` | float | `10` |  | How far a point or spot light reaches, in meters. (above 0) |
| `inner_angle` | float | `30` |  | A spot light's cone at full strength, in degrees from its axis. (at least 0, at most 90) |
| `outer_angle` | float | `45` |  | A spot light's cone where it fades to nothing, in degrees from its axis. (at least 0, at most 90) |
| `cast_shadows` | bool | `false` |  | Whether it casts shadows. |

### `audio_source`

A sound played from the actor.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `sound` | resource | `""` | to run | The sound played. |
| `bus` | string | `"effects"` |  | The audio bus it plays on, by name, from the project's audio.buses. |
| `volume` | float | `1` |  | Its loudness, as a multiple. (at least 0) |
| `pitch` | float | `1` |  | Its speed, as a multiple: 2 is an octave up. (above 0) |
| `loop` | bool | `false` |  | Play it again from the start when it ends. |
| `play_on_enter` | bool | `false` |  | Start it when the scene is entered. |
| `spatial` | bool | `true` |  | Place it in the world, heard from the listener, rather than in the player's ears. |
| `range` | float | `20` |  | How far a spatial sound is heard, in meters. (above 0) |

### `audio_listener`

Where the scene's sound is heard from.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `volume` | float | `1` |  | How loud it hears, as a multiple. (at least 0) |

### `gui`

Widgets of a layout file, drawn over the scene.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `layout` | resource | `""` | to run | The layout file the widgets are built from. |
| `theme` | resource | `""` |  | The theme they are drawn with; none for the game's. |
| `layer` | int | `0` |  | What it is drawn over: higher layers are drawn later, and take input first. |
| `focus` | bool | `true` |  | Take the keyboard and gamepad's focus when the scene is entered. |

### `text`

A line or paragraph of text.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `text` | string | `""` | to run | What it says; a key of a string table, or the text itself. |
| `role` | enum: `body`, `ui`, `heading`, `monospace`, `pixel` | `"body"` |  | The font role it is set in. |
| `size` | float | `18` |  | Its size, in units of the design resolution. (above 0) |
| `color` | color | `[1, 1, 1, 1]` |  | Its color. |
| `align` | enum: `left`, `center`, `right` | `"left"` |  | How its lines are aligned. |
| `wrap_width` | float | `0` |  | The width its lines wrap at, in units; 0 for no wrapping. (at least 0) |

### `collider`

A shape for collision queries; physics is to come.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `shape` | enum: `box`, `sphere`, `capsule`, `mesh` | `"box"` |  | Its shape: a box, a sphere, a capsule, or a mesh. |
| `size` | vec3 | `[1, 1, 1]` |  | A box's size along x, y and z, in meters. (each at least 0) |
| `radius` | float | `0.5` |  | A sphere's or a capsule's radius, in meters. (above 0) |
| `height` | float | `2` |  | A capsule's height, end to end, in meters. (above 0) |
| `mesh` | resource | `""` |  | A mesh shape's mesh. |

### `body`

A body the simulation moves; it needs a collider on the actor.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `type` | enum: `static`, `dynamic`, `kinematic` | `"static"` |  | Static, never moved; dynamic, moved by the simulation; or kinematic, moved by the game. |
| `mass` | float | `1` |  | A dynamic body's mass, in kilograms. (above 0) |
| `gravity_scale` | float | `1` |  | How much the world's gravity pulls it, as a multiple. |

### `trigger`

A volume that sends events as actors enter and leave it.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `shape` | enum: `box`, `sphere` | `"box"` |  | Its shape: a box or a sphere. |
| `size` | vec3 | `[1, 1, 1]` |  | A box's size along x, y and z, in meters. (each at least 0) |
| `radius` | float | `0.5` |  | A sphere's radius, in meters. (above 0) |
| `tags` | list of string | `[]` |  | The tags of the actors it notices; none for every actor. |
| `on_enter` | string | `"entered"` |  | The event it sends when an actor comes in. |
| `on_exit` | string | `"exited"` |  | The event it sends when an actor leaves. |

### `animator`

A skeleton's animation.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `skeleton` | resource | `""` | to run | The skeleton it animates. |
| `animation` | string | `""` |  | The animation played, by name; none for the bind pose. |
| `speed` | float | `1` |  | How fast it plays, as a multiple. (at least 0) |
| `loop` | bool | `true` |  | Play it again from the start when it ends. |
| `play_on_enter` | bool | `true` |  | Start it when the scene is entered. |

### `input_actions`

A mapping context pushed while the actor is enabled.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `context` | string | `""` | to run | The input mapping context its actions come from, by name, from the project's input definitions. |
| `priority` | int | `0` |  | The context's priority while the actor is enabled: higher takes input first. |

### `state_machine`

States, the events that move between them, and what each does.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `states` | map of [`state`](#state) | `{}` | to run | Its states, by name. |
| `initial` | string | `""` | to run | The state it starts in. |

### `state`

A state of a state machine.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `on_enter` | list of [`action`](#action) | `[]` |  | What is done when the state is entered. |
| `on_exit` | list of [`action`](#action) | `[]` |  | What is done when the state is left. |
| `transitions` | list of [`state_transition`](#state_transition) | `[]` |  | The events that leave it, and the states they go to. |

### `state_transition`

An event that leaves a state for another.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `on` | string | `""` | to run | The event that takes it. |
| `to` | string | `""` | to run | The state it goes to, by name. |

### `timer`

A countdown that sends an event when it ends.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `duration` | float | `1` |  | How long it runs, in seconds of the scene's clock. (above 0) |
| `repeat` | bool | `false` |  | Start again each time it ends. |
| `autostart` | bool | `true` |  | Start it when the scene is entered. |
| `event` | string | `"timeout"` |  | The event it sends when it ends. |

### `spawner`

Places a scene as a prefab, on entering or on an event.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `scene` | scene | `""` | to run | The scene each spawn places, as a prefab. |
| `count` | int | `1` |  | How many it places each time; 0 for none. (at least 0) |
| `interval` | float | `1` |  | Seconds between spawns; 0 spawns once. (at least 0) |
| `max_alive` | int | `0` |  | How many of its spawns may live at once; 0 for no limit. (at least 0) |
| `spawn_on_enter` | bool | `false` |  | Spawn when the scene is entered, rather than on an event. |

### `script`

A script class attached to the actor, with its properties.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `class` | string | `""` | to run | The script's class, by the name it registers. |
| `properties` | map of any | `{}` |  | Values of the class's properties, typed by what the class registers. |

### `behavior`

A behavior of the game module's, written in C, with its properties.

| Key | Kind | Default | Required | What |
| --- | --- | --- | --- | --- |
| `type` | string | `""` | to run | The behavior, by the name the game module registers it by. |
| `properties` | map of any | `{}` |  | Values of the behavior's properties, typed by what it registers. |

## Scenes at run time

`badger/scene.h`, in `src/scene/`, makes a scene file into what runs:

```c
tb_scene *title = NULL;
if (tb_scene_load(registry, vfs, tb_project_start_scene(project), NULL, &title, diagnostics) ==
    TB_SCENE_OK)
{
    if (tb_scene_stack_replace(stack, title) != TB_SCENE_OK)
    {
        tb_scene_destroy(title); /* no room for the stack's behaviors: TOO_LARGE */
    }
}
tb_actor gun = tb_scene_find(title, "ship/gun/barrel");
const tb_data_node *mesh = tb_actor_component(title, gun, "mesh");
```

**One tree of actors.** A loaded scene holds every actor at every depth:
its own, those of the scenes it places, and those of the scene it extends.
Each actor's children are in the order of their `order` and then their ID,
which `tb_scene_first_child()` and `tb_scene_next_sibling()` walk;
`tb_scene_find()` finds one by its path of IDs, through instances too. A
component is the document's node of it, described by its type, so a system
reads its fields with the data model's accessors.

**Instances.** An actor whose `instance` names a scene gets that scene's
actors as its children, before its own children, which are merged into
them by ID. Each of its `overrides` then sets one value of what was placed:
`"barrel/mesh.visible": false` is the `visible` field of the `mesh`
component of the placed actor `barrel`; a field's path may go into it,
`"barrel/light.color.1"`. An override that names no actor, component or
field is an error, at the override.

**Bases.** A scene that `extends` another has the base's actors, with its
own merged into them by ID: an actor of the same ID takes its `name`,
`order`, `enabled`, tags, instance, overrides and connections, keeps the
base's components it does not name and takes those it does, and merges its
children the same way. The scene's other keys, its world and environment,
are its own: its file holds them all.

**Cycles.** A scene that places or extends itself, through any number of
others, is `TB_SCENE_TOO_DEEP`, and so are scenes nested more than 16 deep.

**Handles.** An actor is a `tb_actor`, an index and a generation, as an
entity of an ECS is: `tb_scene_remove()` removes an actor and every actor
under it, and their handles go stale (`tb_scene_alive()`). The scene is the
representation an ECS of archetypes can be built from; it is not one yet.

**The stack.** `tb_scene_stack` holds the scenes that run, bottom to top,
and owns them: `push` puts one over the others, `pop` takes the top off,
`replace` puts one in place of all of them, as a flow moves on. A scene of
role `overlay` pauses every scene under it (`tb_scene_stack_paused()`), as
a pause menu pauses the level.

### What runs on a scene

A scene runs **behaviors**: a `tb_scene_behavior` serves every component of
one type, `"script"` for one, which takes in `"script#name"` too, and gets
the calls of each actor's lifecycle, after Godot's:

| Call | When | Order |
| --- | --- | --- |
| `attach`, then `enter` | The actor enters: the scene starts, or the actor is spawned | Top down: a parent before its children, siblings in order |
| `ready` | The actor and every actor under it have entered | Children first: an actor after those under it |
| `fixed_update`, `update`, `late_update` | `tb_scene_fixed_update()` each tick; `tb_scene_update()`, then `tb_scene_late_update()`, each frame | The order they entered; actors not enabled are skipped |
| `input` | `tb_scene_input()` with a `tb_scene_input_event` | The order they entered, until one sets the event's `consumed` |
| `enabled`, `disabled` | `tb_actor_set_enabled()` changes whether the actor is enabled | `enabled` top down; `disabled` children first |
| `paused`, `resumed` | `tb_scene_set_paused()`; the stack's overlays | The order they entered |
| `leave`, then `detach` | The actor is removed, or the scene stops or is destroyed | The reverse of the order they entered |

```c
tb_scene_behavior scripts = {0};
tb_script_scene_behavior(script, &scripts); /* badger/script.h: script components */
tb_scene_stack_add_behavior(stack, &scripts); /* for the scenes put on from now on */
result = tb_scene_stack_replace(stack, title); /* starts it; TOO_LARGE leaves it yours */
tb_scene_stack_input(stack, &event);        /* each input event, top down */
tb_scene_stack_fixed_update(stack, tick);   /* each tick */
tb_scene_stack_update(stack, frame);        /* each frame */
tb_scene_stack_late_update(stack, frame);   /* and after it */
```

`attach` gives back the component's state, which every other call is
given and `tb_actor_behavior_state()` finds by the component's key; one it
refuses gets no calls. A scene runs at most 16 behaviors. The stack adds
its behaviors to each scene it is given and starts it; it pauses the scenes
an overlay covers, and resumes them when it goes; it updates the scenes that
are not paused, gives an input event to them from the top down until one
consumes it, and stops a scene it takes off. The script lifecycle's whole
contract, a frame's order included, is in [scripting](scripting.md#the-lifecycle).

**Changes while it runs.** `tb_scene_remove()` on a scene that runs calls
`leave` and detaches what runs on the actors removed, the actors under it
first.
`tb_scene_spawn()` places a scene under an actor as an instance does, a new
actor of the ID it is given with the placed scene's actors as its children,
and starts it. A hook may do either: what it does waits until the walk that
called it ends, so a walk never reaches an actor spawned during it, and an
actor removed during it is updated to its end.

**In the studio.** `badger`'s *Data Orrery* (`demo/scenes/data_orrery`)
is a scene of data: its planets are nested actors, its moons a scene placed
three times as a prefab, two with overrides of their orbits, and the orbit
a behavior the demo registers as a type of its own (`demo.orbit`), as a game
module registers its behaviors. It loads the scene with `tb_scene_load()`
from its files and draws the tree of actors with the canvas. Its
*Scripted Fireflies* (`demo/scenes/scripted_fireflies`) runs a scene whose
actors are Ruby: each firefly's `script` component names the class
`Firefly`, whose properties the scene sets; the scene runs the script
behavior, which moves each firefly in its `fixed_update`; and the demo reads
back where each is with `tb_script_instance_floats()`, draws it, and hears
its `:flashed` signal from C.

**The flow.** `tb_flow_create()` makes a project's flow, in its initial
state. `tb_flow_send()` takes the first of the state's transitions on an
event a scene sends (`"play"`, `"next"`); `tb_flow_update()` counts the
seconds in the state and takes a transition on `"timeout"` once its `after`
has passed. Either gives a `tb_flow_change`: the new state, its scene, and
the fade between them, for the host to load the scene and replace the
stack with it, under the fade.

## Memory

A registry takes an allocator when it is made,
`tb_data_registry_create(&allocator)`
([memory](memory.md#choosing-the-allocator-of-one-object)); NULL is the
engine's heap, and costs what it did before a registry could take one. What
is made with a registry takes its allocator and keeps it: a document
(`tb_data_load()`, `tb_data_document_create()`) and a scene
(`tb_scene_load()`).

| From the registry's allocator | From the heap |
| --- | --- |
| The registry, its types, their lists of fields, its formats and migrations | **Every arena**: a document's nodes and their text, a type's default values and the names of its fields, the JSON a file is parsed into |
| Each document and each scene: the object, a scene's path, its actors' slots, and what running it keeps | A diagnostics list (`tb_data_diagnostics_create()`), which is the caller's |
| What loading, checking, saving and a schema's export allocate while they work, the text of a file read through a VFS among it | A scene stack and a flow, which are made with no registry |
| | The functions on a structure's members (`tb_data_struct_load()` and its kin), which have no registry |

**Most of what a document holds is in its arena, and so on the heap.** An
arena takes no allocator ([memory](memory.md#arenas)); until it does, a
registry's allocator holds the data model's objects and their arrays, and
not the nodes of its documents. `data_allocator` tests a registry, documents
and a scene on an allocator that counts, and checks that the heap gives more
than the allocator's own blocks, so that the case changes when arenas do.
The scenes' tests run on such an allocator too, which their fixtures check
when a case ends.

It is called on the thread that makes the call. A registry that is only
read may be used from several threads, each with documents of its own; its
allocator is then called from each of them and must be thread-safe. A block
of the data model's own is asked for at an alignment of 16 bytes, 16 bytes
larger than what it holds, for the block's size; what another module
allocates for it (a stream, a JSON writer) is asked for as that module asks.

## Tests

| Suite | What it checks |
| --- | --- |
| `data_registry` | Types registered at run time from strings that change afterwards, described back; malformed types and fields refused, each way; types in the order of names, removed and registered again; formats and migrations registered once; the engine's components; IDs |
| `data_document` | A file written in full and in order, against its exact text; the full form read and written back byte for byte, the engine's formats too; every error of a file at once, each with its line, column, path and detail; a file with errors kept when asked; requirements by stage; headers that cannot be read; diagnostics past a thousand; references checked in a VFS |
| `data_migration` | A chain of migrations from each version; a gap in the chain; a migration that fails, and where |
| `data_node` | Reading by key, path and position; paths; edits checked and written; values JSON cannot hold refused; numbers |
| `data_engine_formats` | Actor references, a scene's camera, bodies and colliders, state machines, script properties typed by their class, variables, a project's start and flow, its id and homepage, and an application's defaults |
| `data_fuzz` | Damaged scenes, mutated and cut 1,500 ways under AddressSanitizer, loaded safely, and whatever loads written to a form that loads again to the same text; nesting deeper than the limit |
| `data_schema` | Schemas parse as JSON, are the same each time, and describe every type |
| `project_boot` | A project read from its directory; its flow's start; one that cannot be read, and why; its content mounted, and a package not there; its settings under the player's, by build; settings it cannot set; an export's check of every scene it reaches |
| `scene_graph` | A scene's actors in order, by path, with tags, components and `enabled`; an instance placed with its overrides; overrides of nothing; a base extended; cycles and missing scenes; actors removed and their handles stale; the stack and its overlays; a flow on events and timeouts |
| `scene_run` | Behaviors attached and entered top down, ready children first, updated and late-updated in order and only while enabled, left and detached in reverse; actors enabled and disabled, scenes paused and resumed; input events stopping where they are consumed, top scene first; refused components; removals and spawns from hooks that wait for the walk; spawning prefabs, and the IDs and scenes refused; the stack starting its scenes and pausing what an overlay covers |
| `script_scene` | A scene's script components run as instances of their classes, with their checked properties, in the lifecycle's order; an instance that cannot be made and a hook that raises logged with their actor, and the rest run on |
| `data_tool.*` | `badger-data` checks a scene, finds the tree's example in its full form, reports every error of a damaged one and where, refuses a relative project directory, and writes the schemas |

## Not done yet

- **Booting from the project file**: the demo host has its project file,
  and the boot path reads it, but the host still starts as before; it moves
  onto `tb_project_load()` with its data scenes.
- **A game's own schemas**: `badger-data` knows the engine's types; a game
  exports its own registry's with `tb_data_write_schema()`, and a
  `--export-schema` option of its executable is to come.
- **An ECS behind the scene**: actors and components in archetypes, built
  from the scene's tree.
- **Components bound** to the renderer, audio and the GUI; events, state
  machines and timers run.
- **Cooked binary** of the same keys, for release builds that read packages.
- **Migrations of a component's own fields**, for a game's or a script's
  type that renames a field: versions are a format's now.
- **Vectors on one line**: the JSON writer writes a value to a line, so a
  `vec3` takes five; a compact form of short arrays would shorten files.
