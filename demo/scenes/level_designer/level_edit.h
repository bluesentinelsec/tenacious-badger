/* Editing a level with a history: every change to a world that an editor
 * makes goes through here, and is a step that is taken back and made
 * again. It knows nothing of the GUI. */
#ifndef LEVEL_EDIT_H
#define LEVEL_EDIT_H

#include "level_world.h"

#include "badger/history.h"

typedef struct level_edit
{
    level_world *world;  /* borrowed: it outlives the edit */
    tb_history *history; /* owned; its steps are this level's */
    /* The heights as a stroke of the brush found them. */
    float stroke[LEVEL_VERTEX_COUNT];
    bool stroking;
} level_edit;

/* Begin editing a world, with nothing to take back. */
void level_edit_init(level_edit *edit, level_world *world);
void level_edit_free(level_edit *edit);
/* Forget every step, as when another level is opened: the level is as it
 * was saved. */
void level_edit_reset(level_edit *edit);

/* Add an actor: "Add Enemy". Returns its id; 0 when the world is full. A
 * second player or finish moves the first, as "Move Player". */
uint32_t level_edit_add(level_edit *edit, level_kind kind, float x, float z);
/* Remove actors, with every actor in them and their keys: "Delete Crate
 * 1", or "Delete 3 Actors". Returns how many of `ids` were there. */
size_t level_edit_delete(level_edit *edit, const uint32_t *ids, size_t count);
/* Copy actors, each with every actor in it: "Duplicate Crate 1". The ids
 * of the copies are written to `copies`, when it is given, one for each of
 * `ids`, 0 for one that could not be copied. Returns how many were. */
size_t level_edit_duplicate(level_edit *edit, const uint32_t *ids, size_t count,
                            uint32_t *copies);
/* Record that an actor's values went from `before` to those it has now:
 * `name` and the actor's name make the step's, "Move Crate 1". Nothing is
 * recorded when they are the same. Values are what an inspector shows: not
 * its id, its place in the hierarchy, or what play keeps. */
bool level_edit_changed(level_edit *edit, const char *name, const level_actor *before);
/* Rename an actor: "Rename Crate 1". False for an id not there, or the
 * name it has. */
bool level_edit_rename(level_edit *edit, uint32_t id, const char *name, size_t length);
/* An actor was moved from where `before` has it, by hand: where it has
 * keys, a key is set at the world's time, "Key Crate 1", so that the move
 * is kept; otherwise it is "Move Crate 1". */
bool level_edit_moved(level_edit *edit, const level_actor *before);
/* Move actors to another parent, 0 for the top, the first before the
 * `place`th of its children and the others after it, in order: "Move
 * Crate 1 into Group 2". Those that cannot go there stay. Returns how
 * many moved. */
size_t level_edit_reparent(level_edit *edit, const uint32_t *ids, size_t count, uint32_t parent,
                           size_t place);

/* A stroke of the brush, or any change to the terrain, is one step: begin
 * before the heights change, and end after, with the step's name. Ending
 * a stroke that changed nothing records nothing. */
void level_edit_stroke_begin(level_edit *edit);
bool level_edit_stroke_end(level_edit *edit, const char *name);

/* Set an actor's key at a time, replacing the one it has there: "Key Crate
 * 1". Returns the key's id; 0 when it could not be set. */
uint32_t level_edit_set_key(level_edit *edit, uint32_t actor, float time, float x, float z);
/* Record that a key went from `before` to what it is now: "Move Key". */
bool level_edit_key_changed(level_edit *edit, const level_key *before);
/* Remove keys: "Delete Key", or "Delete 3 Keys". */
size_t level_edit_delete_keys(level_edit *edit, const uint32_t *ids, size_t count);

/* Take back the last step, or make it again; false when there is none, or
 * the level is being played. */
bool level_edit_undo(level_edit *edit);
bool level_edit_redo(level_edit *edit);

#endif
