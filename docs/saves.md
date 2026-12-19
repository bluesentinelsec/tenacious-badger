# Saved games

[`badger/save.h`](../include/badger/save.h) keeps a player's progress so
that a crash, a full disk or a damaged file never costs more than the last
save. It has two layers, and a program chooses between them call by call.

- **The primitive layer** is the **save store**: a place of named
  **slots**, each a file of the caller's bytes behind a header. It writes a
  slot in one step, keeps the save before it as a backup, checks every file
  it reads, and says exactly what was wrong. It decides nothing about what
  a save holds.
- **The productivity layer** is `tb_save_games`, written with the store and
  the [data model](data-model.md)'s public functions alone: a save is a
  document of a registered format, so an old save is migrated when it is
  loaded; an autosave rotates through a few slots; "continue" finds the
  newest slot; and a write runs on a worker while the game goes on.

Nothing else in the library opens a store, and a program that is not a game
needs none of it; a tool uses the store for anything it must not lose.

## A game's saves in three calls

```c
tb_save_games *saves = NULL;
tb_save_games_open(&(tb_save_games_options){.store = {.application = "meadow"},
                                            .registry = registry,
                                            .format = "meadow-save"}, &saves);        /* 1 */
tb_save_games_save(saves, "slot-1", document, &(tb_save_note){.description = "The mill"}); /* 2 */
tb_save_games_load(saves, "slot-1", &document, NULL, NULL);                           /* 3 */
```

| Task | Calls | Which |
| --- | --- | --- |
| Open a game's saves | 1 | `tb_save_games_open` |
| Save | 1 | `tb_save_games_save` |
| Load, migrated and checked | 1 | `tb_save_games_load` |
| Save a C structure | 1 | `tb_save_games_save_struct` |
| Load into a C structure | 1 | `tb_save_games_load_struct` |
| Autosave | 1 | `tb_save_games_autosave` |
| Find what "Continue" loads | 1 | `tb_save_games_continue` |
| Save without waiting for the disk | 2 | `tb_save_games_begin_save`, then `tb_save_games_poll` each frame |
| List the slots for a menu | 1 | `tb_save_list` on `tb_save_games_store` |

**A save is a document.** The game registers a format for its saves, with
its type and its migrations ([the type registry](data-model.md#the-type-registry)).
`tb_save_games_save` writes a document of that format into a slot, and
`tb_save_games_load` reads it back through `tb_data_load`: the text is
parsed, migrated from the version it was written in to the format's, and
checked. A save from version 1 of a game loads in version 3, by the
migrations the format registered.

**A game's state is usually a C structure.** Described once by a table of
its members, registered as the format's type
([a structure as a registered type](data-model.md#a-structure-as-a-registered-type)),
it is saved by `tb_save_games_save_struct` and loaded by
`tb_save_games_load_struct`, each in one call: the game holds no document
and writes no code that walks its own state.

**An autosave never writes over a newer save.** `tb_save_games_autosave`
writes to the slot of `autosave-1` to `autosave-N` that is empty or holds
the oldest save, so the N newest autosaves are kept (`autosave_count`, 3
unless the options say otherwise).

**Continue is the newest save that can be read**, whichever slot it is in,
a hand-made save or an autosave. A slot that is damaged, or was written by
a newer version of the game, is passed over.

**A write does not stop the game.** `tb_save_games_begin_save` turns the
document to text at once, on the calling thread, and writes the file on a
worker of the [job system](jobs.md) the options gave. The game is free to
change the document the moment the call returns. Writes land in the order
they were begun. `tb_save_games_poll` says whether one has finished and
what it came to, and never waits; `tb_save_games_close` finishes what is
under way. With no scheduler the same calls work, and the write is done
when it is begun.

**Every opinion is a field.**

| What the productivity layer does unasked | How it is changed |
| --- | --- |
| Keeps saves in `saves` under the application's name in the user's data directory | `store.directory`, or `store.storage` for anything else |
| Keeps the save before as a backup | `store.no_backup` |
| Allows a body of 256 MiB | `store.maximum_bytes` |
| Rotates autosaves through 3 slots | `autosave_count` |
| Writes on the caller's thread | `jobs` |
| A save is a document of one format | the store beneath takes any bytes |

**The store stays in reach.** `tb_save_games_store` hands out the store
beneath, for the primitive layer's functions: a menu lists the slots with
`tb_save_list`, deletes one with `tb_save_delete`, and copies one with
`tb_save_copy`.

## The save store

```c
tb_save_store *store = NULL;
tb_save_store_open(&(tb_save_store_options){.directory = "saves", .version = 3}, &store);
tb_save_write(store, "slot-1", &(tb_save_record){.description = "Chapter 3",
                                                 .thumbnail = png, .thumbnail_bytes = png_bytes,
                                                 .body = bytes, .body_bytes = length}, NULL);
tb_save_data data = {0};
if (tb_save_read(store, "slot-1", &data) == TB_SAVE_OK)
{
    use(data.body, data.info.body_bytes);
    tb_save_data_free(&data);
}
tb_save_store_close(store);
```

A slot's name is 1 to 64 of `A-Z a-z 0-9 _ -`. In a directory, a slot
`slot-1` is the file `slot-1.save`, and its backup `slot-1.save.bak`.

| Function | What it does |
| --- | --- |
| `tb_save_write` | Write a slot in one step, the save before becoming its backup |
| `tb_save_read` | Read a slot: its newest file, or its backup when the newest is damaged or gone |
| `tb_save_read_backup` | Read the save before the newest, for a player who asks for it |
| `tb_save_query` | A slot's header, without its body |
| `tb_save_list` | Every slot's header, the newest first |
| `tb_save_delete` | Remove a slot and its backup |
| `tb_save_copy` | Copy a slot to another |

### What a file holds

Every number is little-endian.

| Bytes | What |
| --- | --- |
| 0 to 7 | `TBSAVE`, then the bytes 1A and 0A |
| 8 to 11 | The layout's version: 1 |
| 12 to 15 | The CRC-32 of every other byte of the file |
| 16 to 19 | The save format version: the caller's |
| 20 to 23 | The description's length |
| 24 to 31 | The sequence: the save's place among the store's saves |
| 32 to 39 | When it was written: UTC seconds since 1970, signed |
| 40 to 43 | The thumbnail's length |
| 44 to 47 | Zero |
| 48 to 55 | The body's length |
| 56 on | The description, the thumbnail, the body |

- **The description** is the caller's short text for a menu, at most 255
  bytes of UTF-8. **The thumbnail** is a picture's bytes in a format of the
  caller's, at most 16 MiB. A listing gives both lengths and the
  description without keeping a body.
- **The sequence orders the saves.** Each write takes the next number, so
  "newest" does not depend on a clock that a player can set back. The time
  is for people to read.
- **The bytes are untrusted.** Every length is checked against the bytes
  there are, and the checksum against all of them: a file cut anywhere, or
  with one bit changed, is damaged, never a read past its end.

### What cannot be lost

A write does two things, in this order:

1. If the slot's newest file is a whole save, it is written as the slot's
   backup. A damaged file never takes a good backup's place.
2. The new file is put in place of the newest in one step
   (`tb_fs_replace_file`): a reader finds the old save or the new one,
   never a part of either.

Whatever fails, and wherever the program stops, the slot holds a save that
can be read. A read that finds the newest file damaged or gone gives the
backup, and its header's `from_backup` says so, so a game can tell the
player that the last save was lost.

### What went wrong

| Result | Meaning | What a game does |
| --- | --- | --- |
| `TB_SAVE_NOT_FOUND` | The slot has no save | Shows it empty |
| `TB_SAVE_DAMAGED` | The file is not a save, is cut short or fails its checksum, and so does its backup | Says so; offers to delete it |
| `TB_SAVE_NEWER` | The save was written by a newer version of the program | Asks the player to update |
| `TB_SAVE_NO_SPACE` | The disk is full; the save before is intact | Asks the player to free space |
| `TB_SAVE_TOO_LARGE` | A description, a thumbnail or a body is over its limit | A fault of the game's |
| `TB_SAVE_ACCESS` | The system refused: a permission, a file another program holds | Says so; tries again |
| `TB_SAVE_OS_ERROR` | The system failed in a way no other result names | Says so |
| `TB_SAVE_INVALID` | A slot's name is not one, or an argument is malformed | A fault of the game's |
| `TB_SAVE_REFUSED` | The file is whole and the data model refuses its values; the diagnostics say which | Of `tb_save_games` only |

A store opened with a `version` refuses a save of a later one as
`TB_SAVE_NEWER`, with its header, and leaves its bytes alone.

### Where the files are kept

By default a store is a directory: the one its options name, or `saves`
under the application's name in the user's data directory
(`TB_FS_USER_DATA`), made when it is missing. A program on a platform with
save data of its own, a cloud, or a test gives a `tb_save_storage`
instead: a table of four functions that load a whole named file, store one
in one step, erase one, and list them. The store's own tests keep their
files in memory that way, which is how they damage a file and fill a disk.

## From primitives to the productivity layer

The task: a game of version 2 saves its state, and loads a save that may
have been written by version 1.

On the primitives, 9 calls, and the game writes what ties them together:

```c
/* Save. */
tb_stream text = {0};
tb_stream_open_buffer(NULL, &text);                                        /* 1 */
tb_data_save(document, &text);                                             /* 2 */
const unsigned char *bytes = tb_stream_buffer_bytes(&text, &length);       /* 3 */
tb_save_write(store, "slot-1", &(tb_save_record){.description = "The mill", .version = 2,
                                                 .body = bytes, .body_bytes = length}, NULL); /* 4 */
tb_stream_close(&text);                                                    /* 5 */
/* Load. */
tb_save_data data = {0};
tb_save_read(store, "slot-1", &data);                                      /* 6 */
tb_data_load(registry, data.body, data.info.body_bytes,
             &(tb_data_load_options){.file_name = "slot-1", .format = "meadow-save"},
             &document, diagnostics);                                      /* 7 */
tb_save_data_free(&data);                                                  /* 8 */
/* ... and tb_save_store_open() before any of it. */                       /* 9 */
```

On the productivity layer, 3:

```c
tb_save_games_open(&options, &saves);                                      /* 1 */
tb_save_games_save(saves, "slot-1", document, &(tb_save_note){.description = "The mill"}); /* 2 */
tb_save_games_load(saves, "slot-1", &document, NULL, diagnostics);         /* 3 */
```

| | Primitives | Productivity |
| --- | --- | --- |
| Open | 1 | 1 |
| Save a document | 5 | 1 |
| Load it, migrated | 3 | 1 |
| Autosave rotation | the game's own | 1 |
| Continue | a list, and a loop | 1 |
| A write on a worker | a job, a lock, a copy of the text, a result to poll | 2 |

Both write the same file: a save made on one layer is read on the other.
